#include <cudnn.h>
#include <iostream>

int main() {
    // This reports the CUDA runtime cuDNN was built against; no GPU is needed.
    std::cout << cudnnGetCudartVersion() / 1000;
}
