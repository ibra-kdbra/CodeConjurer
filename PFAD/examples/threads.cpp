// Three threads and one child process.
#include <cstdio>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

long squares(int from, int to) {
    long sum = 0;
    for (int n = from; n < to; ++n) sum += long{n} * n;
    return sum;
}

int inChild(const char* what) { return what[0]; }

int main() {
    std::vector<long> results(3);
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) threads.emplace_back([i, &results] { results[i] = squares(i * 100, (i + 1) * 100); });
    for (std::thread& thread : threads) thread.join();
    std::printf("%ld\n", results[0] + results[1] + results[2]);
    std::fflush(stdout);

    const pid_t child = fork();
    if (child == 0) _exit(inChild("A"));
    int status = 0;
    waitpid(child, &status, 0);
    std::printf("the child ended with %d\n", WEXITSTATUS(status));
}
