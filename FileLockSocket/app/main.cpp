#include "commands.hpp"
#include "console.hpp"
#include "options.hpp"
#include "signals.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <openssl/crypto.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

namespace {

using namespace filelock;
using namespace filelock::app;

/// If the caller closed one of the standard descriptors, the next file we open would get its number, and messages
/// would end up in the user's data. The substitute is opened the wrong way round, so that using it is still an error:
/// a closed standard input is not an empty file, and output that goes nowhere is not a success.
void occupyStandardDescriptors()
{
    for (const int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO})
        if (::fcntl(fd, F_GETFD) < 0 && ::open("/dev/null", fd == STDIN_FILENO ? O_WRONLY : O_RDONLY) != fd)
            std::abort();
}

bool isReadable(int fd)
{
    const int flags = ::fcntl(fd, F_GETFL);
    return flags >= 0 && (flags & O_ACCMODE) != O_WRONLY;
}

void protectMemory()
{
    // No core dump may contain keys. The second call covers systems that pipe dumps to a program, for which the size
    // limit does not count, and keeps debuggers of the same user out.
    const rlimit none{0, 0};
    ::setrlimit(RLIMIT_CORE, &none);
    ::prctl(PR_SET_DUMPABLE, 0);
    // Passwords and keys get memory that is locked if the system allows it; without this they use the normal heap.
    CRYPTO_secure_malloc_init(65536, 16);
}

int printText(const std::string& text)
{
    if (std::fputs(text.c_str(), stdout) < 0 || std::fflush(stdout) != 0) {
        std::fputs("filelock: cannot write to standard output\n", stderr);
        return 1;
    }
    return 0;
}

int run(const std::vector<std::string>& arguments)
{
    Console console;
    try {
        const Options options = parseOptions(arguments);
        if (options.command == Command::Help)
            return printText(helpText());
        if (options.command == Command::Version)
            return printText(versionText());
        console.setQuiet(options.quiet);
        // Checked before we open anything ourselves: afterwards the number could belong to one of our own files.
        if (options.passwordFd && !isReadable(*options.passwordFd))
            throw Failure(Reason::Usage, "the descriptor given with --password-fd is not open for reading");

        SignalGate gate;
        try {
            runCommand(options, gate, console);
            return 0;
        } catch (const Failure& failure) {
            if (failure.reason() != Reason::Interrupted)
                throw;
            console.error(failure.what());
        }
        gate.deliver();
        return 1;
    } catch (const Failure& failure) {
        console.error(failure.what());
        if (failure.reason() == Reason::Usage)
            std::fputs("Try \"filelock --help\".\n", stderr);
        return exitCodeFor(failure.reason());
    } catch (const std::bad_alloc&) {
        console.error("not enough memory");
        return 1;
    } catch (const std::exception& error) {
        console.error(std::string("internal error: ") + error.what());
        return 1;
    }
}

} // namespace

int main(int argc, char** argv)
{
    occupyStandardDescriptors();
    protectMemory();
    // Writing to a closed connection or beyond a file size limit is reported by the call itself.
    ::signal(SIGPIPE, SIG_IGN);
    ::signal(SIGXFSZ, SIG_IGN);
    return run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
}
