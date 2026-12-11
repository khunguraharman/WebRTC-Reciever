#include <roverreceiver/maxine/MaxineDenoiser.hpp>
#ifdef _WIN32
#include <windows.h>
#include <set>
#else
#include <dlfcn.h>
#include <denoiser.h>
#endif
#include <nvAudioEffects.h>
#include <stdexcept>
#include <string>

namespace roverreceiver {
namespace {
void Check(NvAFX_Status code, const char* step) {
    if (code != NVAFX_STATUS_SUCCESS)
        throw std::runtime_error(std::string("Maxine ") + step + " failed, status " + std::to_string(code));
}
#ifdef _WIN32
using LibraryHandle = HMODULE;
#else
using LibraryHandle = void*;
#endif
template<class T> T Symbol(LibraryHandle dll, const char* name) {
#ifdef _WIN32
    auto symbol = GetProcAddress(dll, name);
#else
    auto symbol = dlsym(dll, name);
#endif
    if (!symbol) throw std::runtime_error(std::string("Maxine runtime is missing ") + name);
    return reinterpret_cast<T>(symbol);
}
}
struct MaxineDenoiser::Impl {
    LibraryHandle dll = nullptr;
    NvAFX_Handle effect = nullptr;
    decltype(&NvAFX_DestroyEffect) destroy = nullptr;
    decltype(&NvAFX_Run) run = nullptr;
    decltype(&NvAFX_Reset) reset = nullptr;
    unsigned frameSamples = 0;
#ifdef _WIN32
    std::vector<DLL_DIRECTORY_COOKIE> directories;
#else
    LibraryHandle denoiser = nullptr;
#endif
    ~Impl() {
        if (effect && destroy) destroy(effect);
#ifdef _WIN32
        if (dll) FreeLibrary(dll);
        for (auto cookie : directories) RemoveDllDirectory(cookie);
#else
        if (denoiser) dlclose(denoiser);
        if (dll) dlclose(dll);
#endif
    }
};
MaxineDenoiser::MaxineDenoiser(const std::filesystem::path& dll, const std::filesystem::path& model,
                             const std::filesystem::path& sdkRoot)
    : impl_(std::make_unique<Impl>()) {
    if (!std::filesystem::is_regular_file(dll) || !std::filesystem::is_regular_file(model))
        throw std::runtime_error("Maxine runtime/model missing. Configure maxine_root, maxine_dll and maxine_model in the runtime INI, or use --no-audio.");
    const auto runtimeRoot = sdkRoot.empty() ? std::filesystem::absolute(dll).parent_path()
                                            : std::filesystem::absolute(sdkRoot);
#ifdef _WIN32
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS))
        throw std::runtime_error("Cannot enable secure Maxine dependency search paths");
    auto registerDirectory = [&](const std::filesystem::path& dir) {
        auto native = dir; native.make_preferred();
        auto cookie = AddDllDirectory(native.c_str());
        if (!cookie) throw std::runtime_error("Cannot register Maxine DLL directory: " + dir.string() + ", Windows error " + std::to_string(GetLastError()));
        impl_->directories.push_back(cookie);
    };
    registerDirectory(runtimeRoot);
    std::set<std::filesystem::path> dependencyDirectories;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(runtimeRoot)) {
        if (entry.is_regular_file() && _wcsicmp(entry.path().extension().c_str(), L".dll") == 0 && entry.path().parent_path() != runtimeRoot)
            dependencyDirectories.insert(entry.path().parent_path());
    }
    for (const auto& dir : dependencyDirectories) registerDirectory(dir);
    impl_->dll = LoadLibraryExW(std::filesystem::absolute(dll).c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!impl_->dll) throw std::runtime_error("Cannot load Maxine DLL or its dependencies: Windows error " + std::to_string(GetLastError()));
#else
    impl_->dll = dlopen(std::filesystem::absolute(dll).c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!impl_->dll)
        throw std::runtime_error(std::string("Cannot load Maxine runtime: ") + dlerror());
    const auto feature = runtimeRoot / "features/denoiser/lib/libnv_audiofx_denoiser.so";
    impl_->denoiser = dlopen(feature.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!impl_->denoiser)
        throw std::runtime_error(std::string("Cannot load Maxine denoiser feature: ") + dlerror());
#endif
    auto create = Symbol<decltype(&NvAFX_CreateEffect)>(impl_->dll, "NvAFX_CreateEffect");
    impl_->destroy = Symbol<decltype(&NvAFX_DestroyEffect)>(impl_->dll, "NvAFX_DestroyEffect");
    auto setString = Symbol<decltype(&NvAFX_SetString)>(impl_->dll, "NvAFX_SetString");
    auto setU32 = Symbol<decltype(&NvAFX_SetU32)>(impl_->dll, "NvAFX_SetU32");
    auto getU32 = Symbol<decltype(&NvAFX_GetU32)>(impl_->dll, "NvAFX_GetU32");
    auto load = Symbol<decltype(&NvAFX_Load)>(impl_->dll, "NvAFX_Load");
    impl_->run = Symbol<decltype(&NvAFX_Run)>(impl_->dll, "NvAFX_Run");
    impl_->reset = Symbol<decltype(&NvAFX_Reset)>(impl_->dll, "NvAFX_Reset");
    Check(create(NVAFX_EFFECT_DENOISER, &impl_->effect), "create denoiser");
    Check(setString(impl_->effect, NVAFX_PARAM_MODEL_PATH, std::filesystem::absolute(model).string().c_str()), "set model");
    const auto rateStatus = setU32(impl_->effect, NVAFX_PARAM_INPUT_SAMPLE_RATE, 48000);
    // Some Windows SDK releases derive this immutable value from the model.
    if (rateStatus != NVAFX_STATUS_IMMUTABLE_PARAM && rateStatus != NVAFX_STATUS_INVALID_PARAM)
        Check(rateStatus, "set 48-kHz input");
    Check(load(impl_->effect), "load model");
    unsigned inputRate = 0, outputRate = 0, channels = 0, outputChannels = 0, outputSamples = 0;
    Check(getU32(impl_->effect, NVAFX_PARAM_INPUT_SAMPLE_RATE, &inputRate), "query input rate");
    Check(getU32(impl_->effect, NVAFX_PARAM_OUTPUT_SAMPLE_RATE, &outputRate), "query output rate");
    Check(getU32(impl_->effect, NVAFX_PARAM_NUM_INPUT_CHANNELS, &channels), "query input channels");
    Check(getU32(impl_->effect, NVAFX_PARAM_NUM_OUTPUT_CHANNELS, &outputChannels), "query output channels");
#ifdef _WIN32
    const auto inputFrame = NVAFX_PARAM_NUM_INPUT_SAMPLES_PER_FRAME;
    const auto outputFrame = NVAFX_PARAM_NUM_OUTPUT_SAMPLES_PER_FRAME;
#else
    const auto inputFrame = NVAFX_PARAM_NUM_SAMPLES_PER_INPUT_FRAME;
    const auto outputFrame = NVAFX_PARAM_NUM_SAMPLES_PER_OUTPUT_FRAME;
#endif
    Check(getU32(impl_->effect, inputFrame, &impl_->frameSamples), "query input frame size");
    Check(getU32(impl_->effect, outputFrame, &outputSamples), "query output frame size");
    if (inputRate != 48000 || outputRate != 48000 || channels != 1 || outputChannels != 1 ||
        !impl_->frameSamples || impl_->frameSamples > 4800 || outputSamples != impl_->frameSamples)
        throw std::runtime_error("Select a 48-kHz mono denoiser with matching input/output frame sizes (at most 100 ms).");
}
MaxineDenoiser::~MaxineDenoiser() = default;
size_t MaxineDenoiser::FrameSamples() const { return impl_->frameSamples; }
void MaxineDenoiser::Run(std::span<const float> in, std::span<float> out) {
    if (in.size() != FrameSamples() || out.size() != FrameSamples()) throw std::runtime_error("Incorrect Maxine frame size");
    const float* inputs[] = {in.data()}; float* outputs[] = {out.data()};
    Check(impl_->run(impl_->effect, inputs, outputs, impl_->frameSamples, 1), "denoise");
}
void MaxineDenoiser::Reset() {
#ifdef _WIN32
    Check(impl_->reset(impl_->effect), "reset");
#else
    NvAFX_Bool resetStream = NVAFX_TRUE;
    Check(impl_->reset(impl_->effect, &resetStream, 1), "reset");
#endif
}
}
