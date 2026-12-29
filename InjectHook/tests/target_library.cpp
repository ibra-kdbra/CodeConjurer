// A library with a function that the tests hook.
#if defined(_WIN32)
#define EXPORT extern "C" __declspec(dllexport)
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

EXPORT int target_add(int a, int b) {
    volatile int sum = a;
    sum = sum + b;
    return sum;
}
