#include "trace/tracer.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cpuid.h>
#include <cstring>
#include <cxxabi.h>
#include <dirent.h>
#include <elf.h>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <linux/kcmp.h>
#include <sys/personality.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

#if !defined(__x86_64__) || !defined(__linux__)
#error "This part exists only for Linux on x86-64. See the end of the README."
#endif

namespace calltrace {

namespace {

constexpr std::uint8_t breakpointCode = 0xcc;
constexpr int statusOfToolError = 125;
constexpr int statusNotExecutable = 126;
constexpr int statusNotFound = 127;
constexpr std::uint64_t pageSize = 4096;

constexpr long traceOptions = PTRACE_O_TRACECLONE | PTRACE_O_TRACEFORK | PTRACE_O_TRACEVFORK | PTRACE_O_TRACEVFORKDONE |
                              PTRACE_O_TRACEEXEC | PTRACE_O_TRACESYSGOOD;

long trace(__ptrace_request request, pid_t tid, std::uint64_t address = 0, const void* data = nullptr) {
    return ptrace(request, tid, reinterpret_cast<void*>(address), data);
}

const void* number(long value) { return reinterpret_cast<const void*>(value); }

// What a failed child reports before it ends.
struct ChildMessage {
    enum Kind : int { NoFixedAddresses, NotStarted } kind;
    int error;
};

std::optional<std::uint64_t> auxiliaryValue(pid_t pid, std::uint64_t wanted) {
    std::ifstream file("/proc/" + std::to_string(pid) + "/auxv", std::ios::binary);
    std::uint64_t entry[2];
    while (file.read(reinterpret_cast<char*>(entry), sizeof entry))
        if (entry[0] == wanted) return entry[1];
    return std::nullopt;
}

// A line of /proc/PID/status.
std::string statusField(pid_t tid, const std::string& name) {
    std::ifstream file("/proc/" + std::to_string(tid) + "/status");
    std::string line;
    while (std::getline(file, line))
        if (line.compare(0, name.size() + 1, name + ":") == 0) {
            const std::size_t start = line.find_first_not_of(" \t", name.size() + 1);
            return start == std::string::npos ? std::string() : line.substr(start);
        }
    return {};
}

pid_t processOf(pid_t tid) { return static_cast<pid_t>(std::atoi(statusField(tid, "Tgid").c_str())); }

bool isZombie(pid_t tid) {
    const std::string state = statusField(tid, "State");
    return state.empty() || state.front() == 'Z' || state.front() == 'X';
}

std::vector<pid_t> tasksOf(pid_t pid) {
    std::vector<pid_t> out;
    if (DIR* directory = opendir(("/proc/" + std::to_string(pid) + "/task").c_str())) {
        while (const dirent* entry = readdir(directory))
            if (const int tid = std::atoi(entry->d_name); tid > 0) out.push_back(tid);
        closedir(directory);
    }
    return out;
}

constexpr std::uint64_t signalBit(int signal) { return std::uint64_t{1} << (signal - 1); }

bool sameGeneralRegisters(const user_regs_struct& a, const user_regs_struct& b) {
    return a.rip == b.rip && a.rsp == b.rsp && a.rbp == b.rbp && a.rax == b.rax && a.rbx == b.rbx && a.rcx == b.rcx &&
           a.rdx == b.rdx && a.rsi == b.rsi && a.rdi == b.rdi && a.r8 == b.r8 && a.r9 == b.r9 && a.r10 == b.r10 &&
           a.r11 == b.r11 && a.r12 == b.r12 && a.r13 == b.r13 && a.r14 == b.r14 && a.r15 == b.r15;
}

std::string permissionHint(int error) {
    std::string text = std::string("tracing is not permitted (ptrace: ") + strerror(error) + ")";
    std::ifstream file("/proc/sys/kernel/yama/ptrace_scope");
    int scope = 0;
    if (file >> scope && scope > 0) return text + "; the system restricts it (kernel.yama.ptrace_scope = " +
                                           std::to_string(scope) + ")";
    return text + "; in a container it needs --cap-add=SYS_PTRACE";
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Going up the stack

class Tracer::StackWalker : public CallStack::Walker {
public:
    StackWalker(Tracer& tracer, Thread& thread, const user_regs_struct& registers, std::uint64_t returnAddress)
        : tracer_(tracer), space_(*thread.process->space), pid_(thread.tid), memory_(thread.tid, space_.memory) {
        // At the first instruction of a function the registers still have the values of the caller.
        state_.set(Registers::rbx, registers.rbx);
        state_.set(Registers::rbp, registers.rbp);
        state_.set(Registers::r12, registers.r12);
        state_.set(Registers::r13, registers.r13);
        state_.set(Registers::r14, registers.r14);
        state_.set(Registers::r15, registers.r15);
        state_.set(Registers::rsp, registers.rsp + 8);
        state_.set(Registers::rip, returnAddress);
    }

    std::optional<CallerStep> next() override {
        const std::uint64_t pc = state_.pc() - (afterCall_ ? 1 : 0);
        const LoadedModule* loaded = tracer_.moduleAt(space_, pid_, pc);
        if (!loaded) return std::nullopt;
        bool isOutermost = false;
        const auto frame = loaded->module->frames().caller(state_, afterCall_, loaded->bias, memory_, isOutermost);
        if (!frame) {
            if (isOutermost) end_ = CallStack::WalkEnd::Outermost;
            return std::nullopt;
        }
        const CallerStep step{frame->frameAddress - 8, pc};
        state_ = frame->state;
        afterCall_ = !frame->wasInterrupted;
        return step;
    }

    CallStack::WalkEnd end() const override { return end_; }

private:
    Tracer& tracer_;
    AddressSpace& space_;
    pid_t pid_;
    ProcessMemory memory_;
    FrameState state_;
    bool afterCall_ = true;
    CallStack::WalkEnd end_ = CallStack::WalkEnd::Unknown;
};

// ---------------------------------------------------------------------------------------------------------------------
// Start and end

Tracer::Tracer(TraceSettings settings, std::shared_ptr<Module> module, FileIdentity identity, FunctionFilter filter,
               CallInspector& inspector, Report& report, WarningHandler warn)
    : settings_(std::move(settings)),
      module_(std::move(module)),
      identity_(identity),
      filter_(std::move(filter)),
      inspector_(inspector),
      report_(report),
      warn_(std::move(warn)) {}

Tracer::~Tracer() {
    try {
        // Only an error leads here with threads. Those that have just reached a breakpoint need one more stop.
        if (!threads_.empty()) letGo();
        const auto isLeaving = [](const auto& entry) { return entry.second->isLeaving; };
        while (std::any_of(threads_.begin(), threads_.end(), isLeaving) && handleNext()) {}
    } catch (...) {
        // The system lets the program go when this process ends.
    }
    restoreSignals();
}

void Tracer::blockSignals() {
    struct sigaction action {};
    action.sa_handler = SIG_DFL;
    sigaction(SIGCHLD, &action, &originalChildAction_);
    action.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &action, &originalPipeAction_);
    sigemptyset(&requests_);
    for (const int signal : {SIGCHLD, SIGINT, SIGTERM, SIGHUP, SIGQUIT}) sigaddset(&requests_, signal);
    sigprocmask(SIG_BLOCK, &requests_, &originalMask_);
    signalsBlocked_ = true;
}

void Tracer::restoreSignals() const {
    if (!signalsBlocked_) return;
    sigaction(SIGCHLD, &originalChildAction_, nullptr);
    sigaction(SIGPIPE, &originalPipeAction_, nullptr);
    sigprocmask(SIG_SETMASK, &originalMask_, nullptr);
}

int Tracer::launch(const std::string& path, const std::vector<std::string>& arguments) {
    std::vector<char*> argumentPointers;
    for (const std::string& argument : arguments) argumentPointers.push_back(const_cast<char*>(argument.c_str()));
    argumentPointers.push_back(nullptr);

    int permission[2];
    int messages[2];
    if (pipe2(permission, O_CLOEXEC) != 0) throw StartError(strerror(errno), statusOfToolError);
    if (pipe2(messages, O_CLOEXEC) != 0) {
        const int error = errno;
        close(permission[0]);
        close(permission[1]);
        throw StartError(strerror(error), statusOfToolError);
    }
    blockSignals();
    const pid_t child = fork();
    if (child == 0) {
        // Only functions that are allowed after fork.
        restoreSignals();
        close(permission[1]);
        close(messages[0]);
        if (!settings_.keepRandomAddresses) {
            const int current = personality(0xffffffff);
            if (current < 0 || personality(static_cast<unsigned long>(current) | ADDR_NO_RANDOMIZE) < 0) {
                const ChildMessage message{ChildMessage::NoFixedAddresses, errno};
                if (write(messages[1], &message, sizeof message) < 0) _exit(statusOfToolError);
            }
        }
        char allowed = 0;
        ssize_t count = 0;
        do {
            count = read(permission[0], &allowed, 1);
        } while (count < 0 && errno == EINTR);
        if (count != 1) _exit(statusOfToolError);
        execv(path.c_str(), argumentPointers.data());
        const ChildMessage message{ChildMessage::NotStarted, errno};
        if (write(messages[1], &message, sizeof message) < 0) _exit(statusOfToolError);
        _exit(statusNotFound);
    }
    const int forkError = errno;
    close(permission[0]);
    close(messages[1]);
    if (child < 0) {
        close(permission[1]);
        close(messages[0]);
        throw StartError(strerror(forkError), statusOfToolError);
    }

    const bool traced = trace(PTRACE_SEIZE, child, 0, number(traceOptions | PTRACE_O_EXITKILL)) == 0;
    const int traceError = errno;
    if (traced) {
        const char allowed = 1;
        while (write(permission[1], &allowed, 1) < 0 && errno == EINTR) {}
    }
    close(permission[1]);

    // Waits until the program has replaced the copy of this one, or the copy has ended.
    int status = 0;
    bool started = false;
    while (!started) {
        const pid_t result = waitpid(child, &status, __WALL);
        if (result < 0 && errno == EINTR) continue;
        if (result < 0 || !WIFSTOPPED(status)) break;
        if (status >> 16 == PTRACE_EVENT_EXEC) {
            started = true;
        } else {
            const bool isSignal = status >> 16 == 0;
            trace(PTRACE_CONT, child, 0, number(isSignal ? WSTOPSIG(status) : 0));
        }
    }
    std::optional<int> startError;
    ChildMessage message{};
    while (read(messages[0], &message, sizeof message) == static_cast<ssize_t>(sizeof message)) {
        if (message.kind == ChildMessage::NotStarted) {
            startError = message.error;
        } else {
            warn_(std::string("the addresses are different in each run, because the system does not allow to switch "
                              "this off (") +
                  strerror(message.error) + ")");
        }
    }
    close(messages[0]);
    if (!traced) throw StartError(permissionHint(traceError), statusOfToolError);
    if (!started) {
        const int error = startError.value_or(0);
        const int exitStatus = error == ENOENT ? statusNotFound : statusNotExecutable;
        throw StartError(path + ": " + (error ? strerror(error) : "the program ended before it was started"),
                         exitStatus);
    }

    child_ = child;
    auto process = std::make_unique<Process>();
    process->pid = child;
    process->space = std::make_shared<AddressSpace>(child);
    Process& stored = *processes_.emplace(child, std::move(process)).first->second;
    Thread& thread = addThread(child, stored);
    thread.isStopped = true;
    if (!(identityOf("/proc/" + std::to_string(child) + "/exe") == identity_)) {
        kill(child, SIGKILL);
        while (waitpid(child, &status, __WALL) < 0 && errno == EINTR) {}
        threads_.clear();
        processes_.clear();
        throw StartError(path + ": the file was replaced while it was read", statusOfToolError);
    }
    struct sigaction inherited {};
    sigaction(SIGTRAP, nullptr, &inherited);
    if (inherited.sa_handler == SIG_IGN) stored.trapAction.handler = reinterpret_cast<std::uint64_t>(SIG_IGN);
    thread.blocksTrap = sigismember(&originalMask_, SIGTRAP) == 1;
    prepareSpace(stored, child, false);
    resume(thread);
    return run();
}

int Tracer::attach(pid_t pid) {
    if (pid == getpid()) throw StartError("a program cannot trace itself", statusOfToolError);
    blockSignals();
    // New threads can appear while the known ones are joined.
    std::set<pid_t> joined;
    for (bool found = true; found;) {
        found = false;
        for (const pid_t tid : tasksOf(pid)) {
            if (joined.count(tid)) continue;
            if (trace(PTRACE_SEIZE, tid, 0, number(traceOptions)) == 0) {
                joined.insert(tid);
                found = true;
                continue;
            }
            const int error = errno;
            if (error == ESRCH || !joined.empty()) continue;  // ended in the meantime, or joined through its creator
            const std::string tracer = statusField(pid, "TracerPid");
            if (error == EPERM && !tracer.empty() && tracer != "0")
                throw StartError("process " + std::to_string(pid) + " is already traced by process " + tracer,
                                 statusOfToolError);
            throw StartError("process " + std::to_string(pid) + ": " + permissionHint(error), statusOfToolError);
        }
    }
    if (joined.empty()) throw StartError("there is no process " + std::to_string(pid), statusOfToolError);

    auto process = std::make_unique<Process>();
    process->pid = pid;
    process->space = std::make_shared<AddressSpace>(pid);
    Process& stored = *processes_.emplace(pid, std::move(process)).first->second;
    for (const pid_t tid : joined) addThread(tid, stored);
    const auto stopped = stopThreads([](const Thread&) { return true; });
    const auto any = std::find_if(threads_.begin(), threads_.end(),
                                  [](const auto& entry) { return entry.second->isStopped; });
    if (any == threads_.end()) return run();
    prepareSpace(stored, any->first, true);
    if (settings_.libraries) updateLibraries(stored, any->first);
    for (Thread* thread : stopped) {
        std::uint64_t mask = 0;
        ptrace(PTRACE_GETSIGMASK, thread->tid, sizeof mask, &mask);
        thread->blocksTrap = (mask & signalBit(SIGTRAP)) != 0;
    }
    const auto uses = [&](const char* list) {
        return (std::strtoull(statusField(pid, list).c_str(), nullptr, 16) & signalBit(SIGTRAP)) != 0;
    };
    if (!stopped.empty() && (uses("SigIgn") || uses("SigCgt")))
        if (const auto action = trapActionOf(*stopped.front())) stored.trapAction = *action;
    for (Thread* thread : stopped) resume(*thread);
    return run();
}

// ---------------------------------------------------------------------------------------------------------------------
// Breakpoints at the start of functions

void Tracer::prepareSpace(Process& process, pid_t stopped, bool isRunning) {
    AddressSpace& space = *process.space;
    const auto entry = auxiliaryValue(process.pid, AT_ENTRY);
    if (!entry) {
        warn_("process " + std::to_string(process.pid) + ": its start address is unknown, its calls are not shown");
        return;
    }
    space.bias = *entry - module_->elf().entry();
    auto& entries = entriesByBias_[space.bias];
    if (!entries) {
        auto points = std::make_shared<EntryPoints>();
        addEntries(space, *module_, space.bias, *points);
        entries = points;
    }
    space.entries = entries;
    space.entriesInserted = true;

    space.copyPlace = *entry;
    for (const auto& [address, point] : *space.entries)
        if (address + 16 > *entry && address < *entry + 16) space.copyPlace = 0;
    if (space.memory.read(*entry, space.copyOriginal.data(), space.copyOriginal.size()) != space.copyOriginal.size())
        space.copyPlace = 0;

    writeEntries(space, *space.entries, stopped, true);
    if (isRunning && hasPassedStart(space, process.pid, *entry)) {
        space.start = Start::Done;
        addSignalHooks(space, process.pid, stopped);
    } else {
        addHook(space, stopped, *entry, Purpose::ProgramStart);
    }
    if (const auto base = auxiliaryValue(process.pid, AT_BASE); base && *base != 0)
        addLoaderHook(space, process.pid, *base);
}

CodeBytes Tracer::readCode(const AddressSpace& space, std::uint64_t address) const {
    CodeBytes code{};
    space.memory.read(address, code.data(), code.size());
    return code;
}

void Tracer::addEntries(const AddressSpace& space, Module& module, std::uint64_t bias, EntryPoints& out) const {
    // The code is read in large pieces, because there can be tens of thousands of functions.
    std::vector<std::uint8_t> piece;
    std::uint64_t start = 0;
    for (const auto& [entry, functions] : module.selected()) {
        const std::uint64_t address = entry + bias;
        if (address < start || address + sizeof(CodeBytes) > start + piece.size()) {
            start = address & ~(pageSize - 1);
            piece.resize(64 * pageSize);
            piece.resize(space.memory.read(start, piece.data(), piece.size()));
        }
        if (address >= start + piece.size()) continue;  // not loaded
        EntryPoint point;
        const std::size_t offset = static_cast<std::size_t>(address - start);
        std::copy_n(piece.begin() + static_cast<std::ptrdiff_t>(offset),
                    std::min(point.code.size(), piece.size() - offset), point.code.begin());
        point.original = point.code[0];
        point.functions = &functions;
        point.program = module.program();
        point.bias = bias;
        out.emplace(address, point);
    }
}

void Tracer::writeEntries(AddressSpace& space, const EntryPoints& entries, pid_t stopped, bool insert) {
    std::vector<std::pair<std::uint64_t, std::uint8_t>> changes;
    changes.reserve(entries.size());
    for (const auto& [address, point] : entries)
        changes.emplace_back(address, insert ? breakpointCode : point.original);
    std::sort(changes.begin(), changes.end());
    std::vector<std::uint8_t> piece;
    std::size_t failures = 0;
    for (std::size_t i = 0; i < changes.size();) {
        const std::uint64_t start = changes[i].first;
        std::size_t next = i;
        while (next < changes.size() && changes[next].first < start + 16 * pageSize) ++next;
        piece.resize(static_cast<std::size_t>(changes[next - 1].first - start) + 1);
        bool done = false;
        if (next - i > 1 && space.memory.read(start, piece.data(), piece.size()) == piece.size()) {
            for (std::size_t k = i; k < next; ++k) piece[changes[k].first - start] = changes[k].second;
            done = ProcessMemory::writeCode(space.memory, stopped, start, piece.data(), piece.size());
        }
        if (!done)
            for (std::size_t k = i; k < next; ++k)
                if (!ProcessMemory::writeCode(space.memory, stopped, changes[k].first, &changes[k].second, 1))
                    ++failures;
        i = next;
    }
    if (failures > 0 && insert)
        warn_(std::to_string(failures) + " functions cannot be observed, because their code cannot be changed");
}

void Tracer::addLoaderHook(AddressSpace& space, pid_t pid, std::uint64_t loaderBase) {
    const LoadedModule* loader = nullptr;
    space.modules = loadedModules(space, pid);
    for (const LoadedModule& loaded : space.modules)
        if (loaded.bias == loaderBase) loader = &loaded;
    const auto hook = loader ? loader->module->elf().symbolAddress("_dl_debug_state") : std::nullopt;
    if (!hook) {
        if (settings_.libraries) warn_("the program loader is unknown; functions of shared libraries are not shown");
        return;
    }
    addHook(space, pid, *hook + loader->bias, Purpose::Libraries);
}

// A library can be removed and another one loaded at the same addresses. Then the breakpoint is gone, and what is known
// about the code belongs to the old library.
void Tracer::refresh(AddressSpace& space, std::uint64_t address, ExtraPoint& point) const {
    const CodeBytes now = readCode(space, address);
    if (point.inserted && now[0] == breakpointCode) return;
    if (point.inserted) forgetModules(space);
    point.inserted = false;
    point.code = now;
    point.original = now[0];
}

void Tracer::forgetModules(AddressSpace& space) {
    space.modules.clear();
    space.unknownPages.clear();
}

void Tracer::addHook(AddressSpace& space, pid_t stopped, std::uint64_t address, Purpose purpose) {
    const auto [found, isNew] = space.extra.try_emplace(address);
    ExtraPoint& point = found->second;
    point.purpose = purpose;
    if (!isNew) return;
    const auto entry = space.entries->find(address);
    const bool isEntry = entry != space.entries->end();
    point.code = isEntry ? entry->second.code : readCode(space, address);
    point.original = point.code[0];
    if (isEntry || point.original == breakpointCode) return;
    setByte(space, stopped, address, breakpointCode);
    point.inserted = true;
}

bool Tracer::hasPassedStart(const AddressSpace& space, pid_t pid, std::uint64_t entry) const {
    // The first call of the program has left its return address near the beginning of the stack.
    std::ifstream file("/proc/" + std::to_string(pid) + "/stat");
    std::string line;
    std::getline(file, line);
    std::istringstream fields(line.substr(std::min(line.rfind(')'), line.size())));
    std::string field;
    std::uint64_t top = 0;
    constexpr int positionOfStart = 28;  // counted as in the manual, where the name is the second field
    for (int i = 2; i < positionOfStart && fields >> field; ++i) {}
    if (!(fields >> top)) return false;
    std::uint64_t words[9] = {};
    const std::uint64_t place = (top & ~std::uint64_t{15}) - 56;
    if (space.memory.read(place, words, sizeof words) != sizeof words) return false;
    return std::any_of(std::begin(words), std::end(words),
                       [&](std::uint64_t word) { return word > entry && word < entry + 128; });
}

void Tracer::atProgramStart(Thread& thread) {
    AddressSpace& space = *thread.process->space;
    space.start = Start::Reached;
    // Now the loader has finished, and the libraries the program was linked with are there.
    addSignalHooks(space, thread.process->pid, thread.tid);
}

void Tracer::addSignalHooks(AddressSpace& space, pid_t pid, pid_t stopped) {
    space.modules = loadedModules(space, pid);
    for (const LoadedModule& loaded : space.modules) {
        const std::string& path = loaded.module->elf().path();
        const std::string name = path.substr(path.rfind('/') + 1);
        // A program without libraries contains the functions itself.
        const bool isLibrary = name.compare(0, 4, "libc") == 0 || name.compare(0, 8, "ld-musl-") == 0;
        if (!isLibrary && loaded.module != module_) continue;
        for (const std::uint64_t address : loaded.module->signalFunctions())
            addHook(space, stopped, address + loaded.bias, Purpose::Signals);
    }
}

void Tracer::updateLibraries(Process& process, pid_t stopped) {
    AddressSpace& space = *process.space;
    space.modules = loadedModules(space, process.pid);
    space.unknownPages.clear();
    auto updated = std::make_shared<EntryPoints>();
    addEntries(space, *module_, space.bias, *updated);
    for (LoadedModule& loaded : space.modules) {
        Module& module = *loaded.module;
        if (&module == module_.get()) continue;
        if (examinedLibraries_.insert(&module).second && module.elf().path() != "[vdso]") {
            const std::string name = module.elf().path();
            const auto warn = [this](const std::string& text) { warn_(text); };
            try {
                auto program = std::make_unique<Program>(loaded.module->elfPointer(), settings_.debugDirectory, warn);
                if (!program->functions().empty()) module.setProgram(std::move(program), filter_);
            } catch (const FormatError& problem) {
                warn_(name + ": " + problem.what());
            }
        }
        if (module.program()) addEntries(space, module, loaded.bias, *updated);
    }
    EntryPoints added;
    for (auto& [address, point] : *updated) {
        // What was read from memory can already contain a breakpoint.
        const auto known = space.entries->find(address);
        if (known != space.entries->end() && known->second.functions == point.functions) {
            point = known->second;
        } else {
            const auto extra = space.extra.find(address);
            if (extra != space.extra.end()) {
                refresh(space, address, extra->second);
                point.code = extra->second.code;
                point.original = extra->second.original;
                extra->second.inserted = false;  // the same byte now belongs to the entry
            }
            added.emplace(address, point);
        }
    }
    space.entries = updated;
    writeEntries(space, added, stopped, true);
}

void Tracer::setByte(const AddressSpace& space, pid_t stopped, std::uint64_t address, std::uint8_t value) {
    ProcessMemory::writeCode(space.memory, stopped, address, &value, 1);
}

void Tracer::removeBreakpoints(AddressSpace& space, pid_t stopped) {
    if (space.entriesInserted) writeEntries(space, *space.entries, stopped, false);
    space.entriesInserted = false;
    for (auto& [address, point] : space.extra) {
        if (point.inserted) refresh(space, address, point);
        if (point.inserted) setByte(space, stopped, address, point.original);
        point.inserted = false;
    }
    if (space.copyUsed)
        ProcessMemory::writeCode(space.memory, stopped, space.copyPlace, space.copyOriginal.data(),
                                 space.copyOriginal.size());
    space.copyUsed = false;
    space.copyContent.reset();
}

std::shared_ptr<Tracer::AddressSpace> Tracer::copySpace(const AddressSpace& from, pid_t child) const {
    auto space = std::make_shared<AddressSpace>(child);
    space->entries = from.entries;
    space->entriesInserted = from.entriesInserted;
    space->extra = from.extra;
    space->bias = from.bias;
    space->modules = from.modules;
    space->copyPlace = from.copyPlace;
    space->copyOriginal = from.copyOriginal;
    space->copyUsed = from.copyUsed;
    space->copyContent = from.copyContent;
    space->start = from.start;
    // Other threads can have changed the breakpoints since the memory was copied.
    for (auto& [address, point] : space->extra) {
        std::uint8_t now = 0;
        const bool isEntry = space->entries && space->entries->count(address);
        point.users = 0;
        point.inserted = !isEntry && point.original != breakpointCode &&
                         space->memory.read(address, &now, 1) == 1 && now == breakpointCode;
    }
    return space;
}

// ---------------------------------------------------------------------------------------------------------------------
// Threads and processes

Tracer::Thread& Tracer::addThread(pid_t tid, Process& process) {
    auto thread = std::make_unique<Thread>();
    thread->tid = tid;
    thread->process = &process;
    Thread& stored = *threads_.emplace(tid, std::move(thread)).first->second;
    if (!process.isSilent && ++threadsSeen_ == 2) report_.severalThreads();
    return stored;
}

void Tracer::removeThread(pid_t tid) {
    const auto found = threads_.find(tid);
    if (found == threads_.end()) return;
    Thread& thread = *found->second;
    Process* process = thread.process;
    thread.stack.forEach([&](const ActiveCall& call) {
        if (call.hasReturnPoint) dropReturnPoint(*process->space, call.returnAddress);
    });
    threads_.erase(found);
    const bool isUsed = std::any_of(threads_.begin(), threads_.end(),
                                    [&](const auto& entry) { return entry.second->process == process; });
    if (!isUsed) processes_.erase(process->pid);
}

void Tracer::removeOtherThreads(Process& process, pid_t survivor) {
    std::vector<pid_t> others;
    for (const auto& [tid, thread] : threads_)
        if (thread->process == &process && tid != survivor) others.push_back(tid);
    for (const pid_t tid : others) removeThread(tid);
}

void Tracer::restoreTrap(Thread& thread) {
    if (thread.wasTrapped) repairTreatmentOfTrap(thread);
    if (thread.hasWaitingTrap) syscall(SYS_tgkill, thread.process->pid, thread.tid, SIGTRAP);
    thread.hasWaitingTrap = false;
}

void Tracer::resume(Thread& thread, int signal) {
    restoreTrap(thread);
    if (thread.stopsOnceMore && signal == 0) trace(PTRACE_INTERRUPT, thread.tid);
    thread.stopsOnceMore = false;
    // An error means that the thread was killed; waitpid will tell.
    trace(thread.signalCallSlot ? PTRACE_SYSCALL : PTRACE_CONT, thread.tid, 0, number(signal));
    thread.isStopped = false;
}

// A request to stop comes before the signal of a breakpoint that the thread has just reached.
bool Tracer::isTrapOnItsWay(const Thread& thread) const {
    const AddressSpace& space = *thread.process->space;
    user_regs_struct registers{};
    if (!space.entries || !readRegisters(thread, registers)) return false;
    const std::uint64_t address = registers.rip - 1;
    if (space.entries->count(address) == 0 && space.extra.count(address) == 0) return false;
    // The system never leaves the signal of a breakpoint blocked. One that is blocked was sent by somebody.
    std::uint64_t mask = 0;
    if (ptrace(PTRACE_GETSIGMASK, thread.tid, sizeof mask, &mask) != 0 || (mask & signalBit(SIGTRAP)) != 0) return false;
    return (std::strtoull(statusField(thread.tid, "SigPnd").c_str(), nullptr, 16) & signalBit(SIGTRAP)) != 0;
}

void Tracer::detach(Thread& thread, int signal) {
    // Without this tool that signal would end the program, so the thread is let go when it has arrived.
    if (isTrapOnItsWay(thread)) {
        thread.isLeaving = true;
        return resume(thread, signal);
    }
    restoreTrap(thread);
    trace(PTRACE_DETACH, thread.tid, 0, number(signal));
    removeThread(thread.tid);
}

void Tracer::goOn(Thread& thread, int signal) {
    if (isReleasing_) {
        detach(thread, signal);
    } else {
        resume(thread, signal);
    }
}

// Stops the chosen threads and waits until they stand still. Those that stopped for a reason of their own get an entry
// in `pending_`; the others are returned.
std::vector<Tracer::Thread*> Tracer::stopThreads(const std::function<bool(const Thread&)>& which) {
    std::set<pid_t> asked;
    std::vector<Thread*> out;
    sigset_t childEvents;
    sigemptyset(&childEvents);
    sigaddset(&childEvents, SIGCHLD);
    for (int idle = 0;;) {
        std::vector<pid_t> waiting;
        for (const auto& [tid, thread] : threads_) {
            if (thread->isStopped || thread->waitsForChild || thread->isZombie || !which(*thread)) continue;
            waiting.push_back(tid);
            if (asked.insert(tid).second) trace(PTRACE_INTERRUPT, tid);
        }
        if (waiting.empty()) return out;
        bool progress = false;
        for (const pid_t tid : waiting) {
            int status = 0;
            const pid_t result = waitpid(tid, &status, __WALL | WNOHANG);
            if (result == 0) continue;
            progress = true;
            const auto found = threads_.find(tid);
            if (found == threads_.end()) continue;
            Thread& thread = *found->second;
            if (result < 0) {
                removeThread(tid);
                continue;
            }
            thread.isStopped = true;
            if (WIFEXITED(status) || WIFSIGNALED(status)) {
                pending_.emplace_back(tid, status);
                continue;
            }
            const int event = status >> 16;
            if (thread.detachAtOnce) {
                pending_.emplace_back(tid, status);
            } else if (event == PTRACE_EVENT_CLONE || event == PTRACE_EVENT_FORK || event == PTRACE_EVENT_VFORK) {
                // The new task has to be known now, because it shares or has copied the memory.
                handleNewTask(thread, event);
                out.push_back(&thread);
            } else if (event == PTRACE_EVENT_VFORK_DONE || (event == PTRACE_EVENT_STOP && WSTOPSIG(status) == SIGTRAP)) {
                thread.waitsForChild = false;
                out.push_back(&thread);
            } else {
                pending_.emplace_back(tid, status);
            }
        }
        if (progress) {
            idle = 0;
            continue;
        }
        const timespec pause{0, 5'000'000};
        sigtimedwait(&childEvents, nullptr, &pause);
        if (++idle % 4 == 0)
            for (const pid_t tid : waiting)
                if (isZombie(tid)) threads_.at(tid)->isZombie = true;
    }
}

void Tracer::letGo() {
    isReleasing_ = true;
    stopThreads([](const Thread&) { return true; });
    std::set<AddressSpace*> done;
    for (const auto& [tid, thread] : threads_) {
        AddressSpace* space = thread->process->space.get();
        if (thread->isStopped && done.insert(space).second) removeBreakpoints(*space, tid);
    }
    std::vector<Thread*> free;
    for (const auto& [tid, thread] : threads_) {
        const bool isPending = std::any_of(pending_.begin(), pending_.end(),
                                           [tid = tid](const auto& entry) { return entry.first == tid; });
        if (thread->isStopped && !isPending) free.push_back(thread.get());
    }
    for (Thread* thread : free) detach(*thread);
    // Whatever stopped for a reason of its own is let go when that is handled.
    while (!pending_.empty()) {
        const auto [tid, status] = pending_.front();
        pending_.pop_front();
        handle(tid, status);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Events

bool Tracer::isDone() const { return threads_.empty() && pending_.empty() && (child_ == 0 || childStatus_); }

int Tracer::run() {
    for (unsigned round = 0; !isDone(); ++round) {
        if (round % 64 == 0) takeRequests();
        if (!handleNext()) break;
    }
    report_.finish();
    return childStatus_.value_or(0);
}

bool Tracer::handleNext() {
    if (!pending_.empty()) {
        const auto [tid, status] = pending_.front();
        pending_.pop_front();
        handle(tid, status);
        return true;
    }
    int status = 0;
    const pid_t tid = waitpid(-1, &status, __WALL | WNOHANG);
    if (tid > 0) {
        handle(tid, status);
    } else if (tid < 0) {
        if (errno == ECHILD) return false;
    } else {
        siginfo_t info{};
        if (sigwaitinfo(&requests_, &info) > 0 && info.si_signo != SIGCHLD) handleRequest(info);
    }
    return true;
}

void Tracer::takeRequests() {
    sigset_t others = requests_;
    sigdelset(&others, SIGCHLD);
    const timespec none{0, 0};
    siginfo_t info{};
    while (!isDone() && sigtimedwait(&others, &info, &none) > 0) handleRequest(info);
}

void Tracer::handleRequest(const siginfo_t& info) {
    // Without a program that decides, the user wants this tool to end.
    if (child_ == 0 || childStatus_) {
        if (!isReleasing_) letGo();
        return;
    }
    // A key on the terminal reaches the program without help.
    if (info.si_code == SI_KERNEL) return;
    kill(child_, info.si_signo);
}

void Tracer::handle(pid_t tid, int status) {
    if (WIFEXITED(status) || WIFSIGNALED(status)) return handleEnd(tid, status);
    const auto found = threads_.find(tid);
    if (found == threads_.end()) {
        unclaimed_[tid] = status;
        return;
    }
    Thread& thread = *found->second;
    thread.isStopped = true;
    if (thread.detachAtOnce) return detach(thread);

    const int signal = WSTOPSIG(status);
    const int event = status >> 16;
    switch (event) {
        case 0:
            if (signal == SIGTRAP) return handleTrap(thread);
            if (signal == (SIGTRAP | 0x80)) return handleSystemCall(thread);
            return handleSignal(thread, signal);
        case PTRACE_EVENT_CLONE:
        case PTRACE_EVENT_FORK:
        case PTRACE_EVENT_VFORK: handleNewTask(thread, event); return goOn(thread);
        case PTRACE_EVENT_VFORK_DONE: thread.waitsForChild = false; return goOn(thread);
        case PTRACE_EVENT_EXEC: return handleExec(thread);
        case PTRACE_EVENT_STOP:
            if (isReleasing_ || signal == SIGTRAP) return goOn(thread);
            // The program is stopped like by a shell. It stays so until somebody continues it.
            trace(PTRACE_LISTEN, tid);
            thread.isStopped = false;
            return;
        default: return goOn(thread);
    }
}

void Tracer::handleEnd(pid_t tid, int status) {
    unclaimed_.erase(tid);
    std::optional<Origin> origin;
    std::optional<std::pair<int, std::uint64_t>> fault;
    const auto found = threads_.find(tid);
    if (found != threads_.end()) {
        const Process& process = *found->second->process;
        if (process.pid == tid && !process.isSilent && !found->second->detachAtOnce) origin = Origin{tid, tid};
        fault = process.fault;
        removeThread(tid);
    } else if (tid == child_) {
        origin = Origin{tid, tid};
    }
    if (tid == child_) childStatus_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (!origin) return;
    if (WIFEXITED(status)) {
        report_.exit({*origin, WEXITSTATUS(status)});
        return;
    }
    SignalEvent event;
    event.origin = *origin;
    event.number = WTERMSIG(status);
    event.dumpedCore = WCOREDUMP(status);
    if (fault && fault->first == event.number) event.address = fault->second;
    report_.signal(event);
}

void Tracer::handleNewTask(Thread& creator, int event) {
    unsigned long message = 0;
    if (trace(PTRACE_GETEVENTMSG, creator.tid, 0, &message) != 0) return;
    const auto tid = static_cast<pid_t>(message);
    if (threads_.count(tid)) return;
    if (event == PTRACE_EVENT_VFORK) creator.waitsForChild = true;

    Process& parent = *creator.process;
    Thread* thread = nullptr;
    if (processOf(tid) == parent.pid) {
        thread = &addThread(tid, parent);
    } else {
        auto process = std::make_unique<Process>();
        process->pid = tid;
        const long difference = syscall(SYS_kcmp, creator.tid, tid, KCMP_VM, 0, 0);
        const bool shared = difference < 0 ? event == PTRACE_EVENT_VFORK : difference == 0;
        const bool followed = settings_.followChildren && !isReleasing_ && !parent.isSilent;
        process->isSilent = !followed;
        process->space = shared ? parent.space : copySpace(*parent.space, tid);
        process->trapAction = parent.trapAction;
        Process& stored = *processes_.insert_or_assign(tid, std::move(process)).first->second;
        thread = &addThread(tid, stored);
        if (!followed && !shared) {
            removeBreakpoints(*stored.space, tid);
            thread->detachAtOnce = true;
        }
        if (followed) {
            thread->stack = creator.stack;
            thread->active = creator.active;
            thread->stack.forEach([&](const ActiveCall& call) {
                if (call.hasReturnPoint) ++stored.space->extra[call.returnAddress].users;
            });
        }
    }
    thread->blocksTrap = creator.blocksTrap;
    // The new task can have stopped before its creator told about it.
    const auto waiting = unclaimed_.find(tid);
    if (waiting != unclaimed_.end()) {
        thread->isStopped = true;
        pending_.emplace_back(tid, waiting->second);
        unclaimed_.erase(waiting);
    }
}

void Tracer::handleExec(Thread& thread) {
    Process& process = *thread.process;
    removeOtherThreads(process, thread.tid);
    thread.stack.forEach([&](const ActiveCall& call) {
        if (call.hasReturnPoint) dropReturnPoint(*process.space, call.returnAddress);
    });
    thread.stack.clear();
    thread.active.clear();
    thread.interrupted.reset();
    thread.resumed.reset();
    thread.signalCallSlot.reset();
    thread.waitsForChild = false;
    thread.isZombie = false;  // the first thread is back if another one has started the new program
    process.fault.reset();
    process.space = std::make_shared<AddressSpace>(process.pid);
    const bool isSame = identityOf("/proc/" + std::to_string(process.pid) + "/exe") == identity_;
    if (isReleasing_ || process.isSilent || !isSame) return detach(thread);
    // Only an ignored signal stays as it is.
    if (process.trapAction.handler != reinterpret_cast<std::uint64_t>(SIG_IGN)) process.trapAction = {};
    prepareSpace(process, thread.tid, false);
    resume(thread);
}

void Tracer::handleSignal(Thread& thread, int signal) {
    if (signal == SIGSEGV || signal == SIGBUS || signal == SIGILL || signal == SIGFPE) {
        siginfo_t info{};
        thread.process->fault.reset();
        // Only a memory error found by the processor has an address.
        if (trace(PTRACE_GETSIGINFO, thread.tid, 0, &info) == 0 && info.si_code > 0 && info.si_code != SI_KERNEL)
            thread.process->fault = {signal, reinterpret_cast<std::uint64_t>(info.si_addr)};
    }
    goOn(thread, signal);
}

void Tracer::handleTrap(Thread& thread) {
    siginfo_t info{};
    user_regs_struct registers{};
    // Errors mean that the thread was killed in the meantime.
    if (trace(PTRACE_GETSIGINFO, thread.tid, 0, &info) != 0 || !readRegisters(thread, registers)) return;
    if (thread.postponedTrap) return deliverTrap(thread, info);
    AddressSpace& space = *thread.process->space;
    const std::uint64_t address = registers.rip - 1;
    const EntryPoint* entry = nullptr;
    const ExtraPoint* extra = nullptr;
    if (space.entries) {
        const auto foundEntry = space.entries->find(address);
        if (foundEntry != space.entries->end()) entry = &foundEntry->second;
        const auto foundExtra = space.extra.find(address);
        if (foundExtra != space.extra.end()) extra = &foundExtra->second;
    }
    if (info.si_code != SI_KERNEL && (entry || extra)) {
        // A signal from somebody. If the program had it blocked, it can have hidden the one of a breakpoint.
        const bool nothingExecuted = thread.resumed && sameGeneralRegisters(*thread.resumed, registers);
        if (nothingExecuted || !thread.blocksTrap) {
            entry = nullptr;
            extra = nullptr;
        } else {
            thread.hasWaitingTrap = true;
        }
    }
    // The program itself has sent this signal or contains this instruction.
    if (!entry && !extra) return deliverTrap(thread, info);

    if (space.start == Start::Reached && hasPassedStart(space, thread.process->pid, module_->elf().entry() + space.bias))
        space.start = Start::Done;
    thread.wasTrapped = true;
    const CodeBytes code = entry ? entry->code : extra->code;
    registers.rip = address;
    const bool isRepeated = thread.interrupted && sameGeneralRegisters(*thread.interrupted, registers);
    if (isRepeated) thread.interrupted.reset();
    if (!isReleasing_ && !isRepeated) {
        if (extra) {
            switch (extra->purpose) {
                case Purpose::Return: atReturn(thread, address, registers); break;
                case Purpose::ProgramStart: atProgramStart(thread); break;
                case Purpose::Libraries:
                    forgetModules(*thread.process->space);
                    if (settings_.libraries) updateLibraries(*thread.process, thread.tid);
                    break;
                case Purpose::Signals:
                    // The outermost one counts if they call each other.
                    if (!thread.signalCallSlot || *thread.signalCallSlot < registers.rsp)
                        thread.signalCallSlot = registers.rsp;
                    break;
            }
        }
        if (entry && !thread.process->isSilent) atEntry(thread, *entry, address, registers);
    }
    if (isReleasing_) {
        writeRegisters(thread, registers);
        detach(thread);
    } else if (isEnough_) {
        writeRegisters(thread, registers);
        letGo();
    } else {
        continueFrom(thread, address, code, registers);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The treatment of SIGTRAP
//
// If a program ignores or blocks SIGTRAP, the system cannot stop it at a breakpoint without changing that: afterwards
// the signal has its default effect, which is to end the program. So the tracer has to know what the program wanted, and
// to repair it. It learns this by observing the few library functions for it.

std::optional<std::int64_t> Tracer::callSystem(Thread& thread, std::uint64_t number,
                                               std::array<std::uint64_t, 4> arguments) {
    AddressSpace& space = *thread.process->space;
    if (space.copyPlace == 0 || space.start != Start::Done) return std::nullopt;
    user_regs_struct before{};
    if (!readRegisters(thread, before)) return std::nullopt;
    if (!writeCopy(space, thread.tid, {0x0f, 0x05})) return std::nullopt;

    std::uint64_t mask = 0;
    const std::uint64_t everything = ~std::uint64_t{0};
    ptrace(PTRACE_GETSIGMASK, thread.tid, sizeof mask, &mask);
    ptrace(PTRACE_SETSIGMASK, thread.tid, sizeof everything, &everything);
    user_regs_struct registers = before;
    registers.rip = space.copyPlace;
    registers.orig_rax = everything;  // not in a system call
    registers.rax = number;
    registers.rdi = arguments[0];
    registers.rsi = arguments[1];
    registers.rdx = arguments[2];
    registers.r10 = arguments[3];
    writeRegisters(thread, registers);
    std::vector<int> postponed;
    bool wasStopped = false;  // the whole program is to stand still, but this has to be finished first
    for (int stops = 0; stops < 2;) {
        trace(PTRACE_SYSCALL, thread.tid);
        int status = 0;
        pid_t result = 0;
        do {
            result = waitpid(thread.tid, &status, __WALL);
        } while (result < 0 && errno == EINTR);
        if (result < 0) return std::nullopt;
        if (!WIFSTOPPED(status)) {
            pending_.emplace_back(thread.tid, status);
            return std::nullopt;
        }
        if (status >> 8 == (SIGTRAP | 0x80)) {
            ++stops;
        } else if (status >> 16 == PTRACE_EVENT_STOP) {
            wasStopped = true;
        } else if (status >> 16 == 0) {
            postponed.push_back(WSTOPSIG(status));  // SIGSTOP cannot be blocked
        }
    }
    readRegisters(thread, registers);
    writeRegisters(thread, before);
    ptrace(PTRACE_SETSIGMASK, thread.tid, sizeof mask, &mask);
    thread.stopsOnceMore = wasStopped || static_cast<std::int64_t>(before.orig_rax) >= 0;
    for (const int signal : postponed) syscall(SYS_tgkill, thread.process->pid, thread.tid, signal);
    return static_cast<std::int64_t>(registers.rax);
}

std::optional<Tracer::SignalAction> Tracer::trapActionOf(Thread& thread) {
    user_regs_struct registers{};
    if (!readRegisters(thread, registers)) return std::nullopt;
    const MemoryFile& memory = thread.process->space->memory;
    // Below everything that belongs to the running function.
    const std::uint64_t place = (registers.rsp - 256) & ~std::uint64_t{15};
    SignalAction before;
    if (memory.read(place, &before, sizeof before) != sizeof before) return std::nullopt;
    SignalAction action;
    const auto result = callSystem(thread, SYS_rt_sigaction, {SIGTRAP, 0, place, sizeof action.mask});
    const bool done = result && *result == 0 && memory.read(place, &action, sizeof action) == sizeof action;
    memory.write(place, &before, sizeof before);
    return done ? std::optional<SignalAction>(action) : std::nullopt;
}

void Tracer::setTrapAction(Thread& thread, const SignalAction& action) {
    user_regs_struct registers{};
    if (!readRegisters(thread, registers)) return;
    const MemoryFile& memory = thread.process->space->memory;
    const std::uint64_t place = (registers.rsp - 256) & ~std::uint64_t{15};
    SignalAction before;
    if (memory.read(place, &before, sizeof before) != sizeof before) return;
    if (memory.write(place, &action, sizeof action) == sizeof action)
        callSystem(thread, SYS_rt_sigaction, {SIGTRAP, place, 0, sizeof action.mask});
    memory.write(place, &before, sizeof before);
}

void Tracer::repairTreatmentOfTrap(Thread& thread) {
    thread.wasTrapped = false;
    std::uint64_t mask = 0;
    if (ptrace(PTRACE_GETSIGMASK, thread.tid, sizeof mask, &mask) != 0) return;
    // A handler can run with everything blocked, which nobody told. 32 and 33 belong to the C library, which never lets
    // a program block them.
    const std::uint64_t ignored = signalBit(SIGKILL) | signalBit(SIGSTOP) | signalBit(32) | signalBit(33);
    bool isBlocked = thread.blocksTrap || (mask | ignored) == ~signalBit(SIGTRAP);
    const SignalAction& wanted = thread.process->trapAction;
    if (wanted.handler != 0) {
        const auto now = trapActionOf(thread);
        if (now && now->handler == 0) {
            setTrapAction(thread, wanted);
            // A handler is only removed if the signal was blocked, which is usual while the handler itself is running.
            if (wanted.handler != reinterpret_cast<std::uint64_t>(SIG_IGN)) isBlocked = true;
        }
    }
    if (!isBlocked) return;
    mask |= signalBit(SIGTRAP);
    ptrace(PTRACE_SETSIGMASK, thread.tid, sizeof mask, &mask);
}

void Tracer::deliverTrap(Thread& thread, const siginfo_t& info) {
    SignalAction& known = thread.process->trapAction;
    siginfo_t original = info;
    if (thread.postponedTrap) {
        original = *thread.postponedTrap;
        thread.postponedTrap.reset();
        trace(PTRACE_SETSIGINFO, thread.tid, 0, &original);
    } else if (known.handler == 0 && !isReleasing_) {
        // Perhaps the treatment was changed without the library.
        const auto action = trapActionOf(thread);
        if (action) {
            known = *action;
            thread.postponedTrap = original;  // at this kind of stop, a signal comes as a new one
            return resume(thread, SIGTRAP);
        }
    }
    if (known.flags & SA_RESETHAND) known = {};
    goOn(thread, SIGTRAP);
}

void Tracer::handleSystemCall(Thread& thread) {
    user_regs_struct registers{};
    if (!readRegisters(thread, registers)) return;
    const bool isEnd = static_cast<std::int64_t>(registers.rax) != -ENOSYS;
    if (isEnd && registers.orig_rax == SYS_rt_sigaction && static_cast<int>(registers.rdi) == SIGTRAP &&
        registers.rsi != 0 && registers.rax == 0) {
        SignalAction action;
        if (thread.process->space->memory.read(registers.rsi, &action, sizeof action) == sizeof action)
            thread.process->trapAction = action;
    }
    if (isEnd && registers.orig_rax == SYS_rt_sigprocmask) {
        std::uint64_t mask = 0;
        if (ptrace(PTRACE_GETSIGMASK, thread.tid, sizeof mask, &mask) == 0)
            thread.blocksTrap = (mask & signalBit(SIGTRAP)) != 0;
    }
    if (thread.signalCallSlot && registers.rsp > *thread.signalCallSlot) thread.signalCallSlot.reset();
    goOn(thread);
}

// ---------------------------------------------------------------------------------------------------------------------
// Calls and returns

void Tracer::atEntry(Thread& thread, const EntryPoint& point, std::uint64_t address, user_regs_struct& registers) {
    const Function& function = *point.functions->front();
    AddressSpace& space = *thread.process->space;
    const std::uint64_t slot = registers.rsp;
    const bool returnsAreSeen = settings_.returns || settings_.time;

    // One variant of a constructor jumps to another one: still the same call.
    ActiveCall* top = thread.stack.innermost();
    if (top && top->slot == slot && top->object == registers.rdi && function.isVariantOf(*top->function)) {
        top->function = &function;
        return;
    }
    const ProcessMemory memory(thread.tid, space.memory);
    const auto returnAddress = memory.value<std::uint64_t>(slot);
    std::vector<ActiveCall> left;
    StackWalker walker(*this, thread, registers, returnAddress.value_or(0));
    ActiveCall call;
    call.depth = thread.stack.settle(slot, returnAddress.value_or(0), function, returnsAreSeen, walker, left);
    reportLeft(thread, left);

    call.slot = slot;
    call.returnAddress = returnAddress.value_or(0);
    call.function = &function;
    call.program = point.program;
    call.loadBias = point.bias;
    call.object = registers.rdi;
    top = thread.stack.innermost();
    if (top && !top->wasReplaced && top->object == call.object && function.isVariantOf(*top->function)) {
        // One variant calls another one. What that one calls belongs to the same call.
        call.depth = top->depth;
        thread.stack.push(call);
        return;
    }
    call.isReported = !settings_.deepest || call.depth <= *settings_.deepest;
    if (returnsAreSeen && returnAddress) {
        addReturnPoint(thread, call.returnAddress);
        call.hasReturnPoint = true;
        if (settings_.time) ++thread.active[&function];
    }
    if (call.isReported) {
        CallEvent event;
        event.origin = originOf(thread);
        event.depth = call.depth;
        event.address = address;
        event.functions = point.functions;
        if (report_.wantsValues()) {
            const Registers values = collectRegisters(thread, registers, inspector_.needsForCall(*point.program, function));
            const Moment moment{values, memory, point.bias};
            event.arguments = inspector_.arguments(*point.program, function, moment, symbolsOf(thread));
            event.variadic = point.program->signatureOf(function).variadic;
        }
        report_.call(event);
        ++reportedCalls_;
        if (settings_.mostCalls && reportedCalls_ >= *settings_.mostCalls) isEnough_ = true;
    }
    call.start = std::chrono::steady_clock::now();
    thread.stack.push(std::move(call));
}

void Tracer::atReturn(Thread& thread, std::uint64_t address, user_regs_struct& registers) {
    std::vector<ActiveCall> left;
    const auto ended = thread.stack.returned(address, registers.rsp, left);
    reportLeft(thread, left);
    AddressSpace& space = *thread.process->space;
    if (ended.empty()) {
        // The code behind a call can also be reached without the call. If nobody waits here, the breakpoint only costs
        // time.
        ExtraPoint& point = space.extra[address];
        if (point.users == 0 && point.inserted) {
            setByte(space, thread.tid, address, point.original);
            point.inserted = false;
        }
        return;
    }
    for (const ActiveCall& call : ended) {
        ReturnEvent event;
        event.time = forgetCall(thread, call);
        if (!call.isReported) continue;
        event.origin = originOf(thread);
        event.depth = call.depth;
        event.function = call.function;
        if (report_.wantsValues()) {
            event.type = inspector_.resultType(*call.program, *call.function);
            Registers values =
                collectRegisters(thread, registers, inspector_.needsForReturn(*call.program, *call.function));
            // The caller has given the place for a large result as first argument. The convention says that it comes
            // back in rax, but a compiler that knows all callers does not always do that.
            if (call.program->signatureOf(*call.function).resultPlace.kind == PassedValue::Kind::AddressInRegister)
                values.general[Registers::rax] = call.object;
            const ProcessMemory memory(thread.tid, space.memory);
            const Moment moment{values, memory, call.loadBias};
            event.value = inspector_.result(*call.program, *call.function, moment, symbolsOf(thread));
        }
        report_.returned(event);
    }
}

void Tracer::reportLeft(Thread& thread, const std::vector<ActiveCall>& left) {
    for (const ActiveCall& call : left) {
        ReturnEvent event;
        event.time = forgetCall(thread, call);
        if (!call.hasReturnPoint || !call.isReported) continue;
        event.origin = originOf(thread);
        event.depth = call.depth;
        event.function = call.function;
        event.wasLeft = true;
        report_.returned(event);
    }
}

std::optional<std::chrono::nanoseconds> Tracer::forgetCall(Thread& thread, const ActiveCall& call) {
    if (!call.hasReturnPoint) return std::nullopt;
    dropReturnPoint(*thread.process->space, call.returnAddress);
    if (!settings_.time) return std::nullopt;
    const auto active = thread.active.find(call.function);
    if (active == thread.active.end() || --active->second > 0) return std::nullopt;
    thread.active.erase(active);
    return std::chrono::steady_clock::now() - call.start;
}

void Tracer::addReturnPoint(Thread& thread, std::uint64_t address) {
    AddressSpace& space = *thread.process->space;
    const auto [found, isNew] = space.extra.try_emplace(address);
    ExtraPoint& point = found->second;
    const bool isEntry = space.entries->count(address) > 0;
    if (isNew) {
        point.code = isEntry ? space.entries->at(address).code : readCode(space, address);
        point.original = point.code[0];
    } else if (point.users == 0 && !isEntry) {
        refresh(space, address, point);
    }
    ++point.users;
    if (!point.inserted && !isEntry && point.original != breakpointCode) {
        setByte(space, thread.tid, address, breakpointCode);
        point.inserted = true;
    }
}

void Tracer::dropReturnPoint(AddressSpace& space, std::uint64_t address) {
    const auto found = space.extra.find(address);
    // The breakpoint stays: the same place is often used again.
    if (found != space.extra.end() && found->second.users > 0) --found->second.users;
}

// ---------------------------------------------------------------------------------------------------------------------
// Going on behind a breakpoint

void Tracer::continueFrom(Thread& thread, std::uint64_t address, const CodeBytes& code, user_regs_struct& registers) {
    if (code[0] == breakpointCode) {  // the program has a breakpoint of its own here
        registers.rip = address + 1;
        writeRegisters(thread, registers);
        return resume(thread, SIGTRAP);
    }
    const MemoryFile& file = thread.process->space->memory;
    const ProcessMemory memory(thread.tid, file);
    const DataAccess data{[&](std::uint64_t place, std::uint64_t value, std::size_t size) {
                              return ProcessMemory::writeData(thread.tid, place, &value, size);
                          },
                          [&](std::uint64_t place, std::size_t size) -> std::optional<std::uint64_t> {
                              std::uint64_t value = 0;
                              if (memory.read(place, &value, size) != size) return std::nullopt;
                              return value;
                          }};
    if (emulateInstruction(code, address, registers, data)) {
        writeRegisters(thread, registers);
        thread.resumed = registers;
        return resume(thread);
    }

    AddressSpace& space = *thread.process->space;
    auto relocation = space.copyPlace == 0 || space.start != Start::Done ? std::nullopt : analyzeForCopy(code);
    CodeBytes copy = code;
    if (relocation && relocation->distanceAt) {
        std::int32_t distance = 0;
        std::memcpy(&distance, copy.data() + *relocation->distanceAt, sizeof distance);
        const std::int64_t moved =
            static_cast<std::int64_t>(address) + distance - static_cast<std::int64_t>(space.copyPlace);
        if (moved < INT32_MIN || moved > INT32_MAX) {
            relocation.reset();
        } else {
            distance = static_cast<std::int32_t>(moved);
            std::memcpy(copy.data() + *relocation->distanceAt, &distance, sizeof distance);
        }
    }
    if (relocation) {
        if (writeCopy(space, thread.tid, copy)) {
            if (!step(thread, space.copyPlace, address, registers)) return;
            const std::uint64_t length = registers.rip - space.copyPlace;
            if (length <= longestInstruction) registers.rip = address + length;
            if (relocation->isCall) {
                std::uint64_t given = 0;
                if (file.read(registers.rsp, &given, sizeof given) == sizeof given) {
                    given = given - space.copyPlace + address;
                    file.write(registers.rsp, &given, sizeof given);
                }
            }
            writeRegisters(thread, registers);
            thread.resumed = registers;
            return resume(thread);
        }
    }

    // The instruction only works at its own place. Nobody else may run while the breakpoint is away.
    const auto others = stopThreads(
        [&](const Thread& other) { return other.process->space.get() == &space && other.tid != thread.tid; });
    setByte(space, thread.tid, address, code[0]);
    const bool done = step(thread, address, address, registers);
    setByte(space, thread.tid, address, breakpointCode);
    for (Thread* other : others) resume(*other);
    if (!done) return;
    thread.resumed = registers;
    resume(thread);
}

bool Tracer::writeCopy(AddressSpace& space, pid_t stopped, const CodeBytes& code) {
    // In a loop it is often the same instruction again, and writing into code is slow.
    if (space.copyContent == code) return true;
    space.copyUsed = true;
    space.copyContent.reset();
    if (!ProcessMemory::writeCode(space.memory, stopped, space.copyPlace, code.data(), code.size())) return false;
    space.copyContent = code;
    return true;
}

bool Tracer::step(Thread& thread, std::uint64_t instruction, std::uint64_t address, user_regs_struct& registers) {
    registers.rip = instruction;
    writeRegisters(thread, registers);
    thread.wasTrapped = true;
    for (;;) {
        trace(PTRACE_SINGLESTEP, thread.tid);
        int status = 0;
        pid_t result = 0;
        do {
            result = waitpid(thread.tid, &status, __WALL);
        } while (result < 0 && errno == EINTR);
        if (result < 0) return false;
        if (!WIFSTOPPED(status)) {
            pending_.emplace_back(thread.tid, status);
            return false;
        }
        siginfo_t info{};
        const bool isTrap = status >> 16 == 0 && WSTOPSIG(status) == SIGTRAP &&
                            trace(PTRACE_GETSIGINFO, thread.tid, 0, &info) == 0 && info.si_code > 0 &&
                            info.si_code != SI_KERNEL;
        if (!readRegisters(thread, registers)) return false;
        if (isTrap) {
            // An instruction with a repetition stops after every round.
            if (registers.rip == instruction) continue;
            return true;
        }
        if (status >> 16 == PTRACE_EVENT_STOP && registers.rip != instruction) {
            // The whole program is to stand still. This is reported before the end of the step, although the instruction
            // was executed. The thread must not stay behind it, because this can be another place than the program knows.
            thread.stopsOnceMore = true;
            continue;
        }
        // A signal came first. The program has to see the state before the instruction.
        if (registers.rip == instruction) {
            registers.rip = address;
            writeRegisters(thread, registers);
            thread.interrupted = registers;
        }
        pending_.emplace_back(thread.tid, status);
        return false;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Registers and memory

bool Tracer::readRegisters(const Thread& thread, user_regs_struct& out) const {
    return trace(PTRACE_GETREGS, thread.tid, 0, &out) == 0;
}

bool Tracer::writeRegisters(const Thread& thread, user_regs_struct& registers) const {
    return trace(PTRACE_SETREGS, thread.tid, 0, &registers) == 0;
}

Registers Tracer::collectRegisters(const Thread& thread, const user_regs_struct& source,
                                   CallInspector::Needs needs) const {
    Registers out;
    out.general = {source.rax, source.rdx, source.rcx, source.rbx, source.rsi, source.rdi, source.rbp, source.rsp,
                   source.r8,  source.r9,  source.r10, source.r11, source.r12, source.r13, source.r14, source.r15,
                   source.rip};
    if (!needs.vectors && !needs.wideVectors) return out;
    user_fpregs_struct values{};
    if (trace(PTRACE_GETFPREGS, thread.tid, 0, &values) == 0) {
        for (std::size_t i = 0; i < out.vector.size(); ++i)
            std::memcpy(out.vector[i].data(), reinterpret_cast<const char*>(values.xmm_space) + 16 * i, 16);
        for (std::size_t i = 0; i < out.x87.size(); ++i)
            std::memcpy(out.x87[i].data(), reinterpret_cast<const char*>(values.st_space) + 16 * i, 16);
    }
    if (!needs.wideVectors) return out;
    // The upper halves of ymm0 to ymm15, and those of zmm0 to zmm15, at the places given by the processor.
    const auto placeOf = [](unsigned component) -> std::size_t {
        unsigned size = 0;
        unsigned offset = 0;
        unsigned ignored = 0;
        unsigned ignoredToo = 0;
        if (!__get_cpuid_count(0x0d, component, &size, &offset, &ignored, &ignoredToo)) return 0;
        return size ? offset : 0;
    };
    std::vector<std::uint8_t> state(16384);
    iovec buffer{state.data(), state.size()};
    if (trace(PTRACE_GETREGSET, thread.tid, NT_X86_XSTATE, &buffer) != 0) return out;
    const std::size_t upper = placeOf(2);
    const std::size_t top = placeOf(6);
    for (std::size_t i = 0; i < out.vector.size(); ++i) {
        if (upper && upper + 16 * (i + 1) <= buffer.iov_len)
            std::memcpy(out.vector[i].data() + 16, state.data() + upper + 16 * i, 16);
        if (top && top + 32 * (i + 1) <= buffer.iov_len)
            std::memcpy(out.vector[i].data() + 32, state.data() + top + 32 * i, 32);
    }
    return out;
}

std::vector<LoadedModule> Tracer::loadedModules(const AddressSpace& space, pid_t pid) {
    std::vector<LoadedModule> out;
    for (const ElfSegment& segment : module_->elf().segments())
        if (segment.type == PT_LOAD && (segment.flags & PF_X))
            out.push_back({module_, segment.address + space.bias, segment.address + segment.memorySize + space.bias,
                           space.bias, identity_});
    const std::size_t own = out.size();
    for (LoadedModule& loaded : cache_.loadedIn(pid, space.memory)) {
        const bool isKnown = std::any_of(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(own),
                                         [&](const LoadedModule& other) {
                                             return loaded.low < other.high && other.low < loaded.high;
                                         });
        if (!isKnown) out.push_back(std::move(loaded));
    }
    return out;
}

const LoadedModule* Tracer::moduleAt(AddressSpace& space, pid_t pid, std::uint64_t address) {
    const auto find = [&]() -> const LoadedModule* {
        for (const LoadedModule& loaded : space.modules)
            if (address >= loaded.low && address < loaded.high) return &loaded;
        return nullptr;
    };
    if (const LoadedModule* known = find()) return known;
    if (space.unknownPages.count(address / pageSize)) return nullptr;
    space.modules = loadedModules(space, pid);
    if (const LoadedModule* loaded = find()) return loaded;
    if (space.unknownPages.size() > 100000) space.unknownPages.clear();
    space.unknownPages.insert(address / pageSize);
    return nullptr;
}

ValueReader::SymbolLookup Tracer::symbolsOf(Thread& thread) {
    return [this, &thread](std::uint64_t address) -> std::string {
        const LoadedModule* loaded = moduleAt(*thread.process->space, thread.tid, address);
        if (!loaded) return {};
        const std::uint64_t place = address - loaded->bias;
        if (Program* program = loaded->module->program()) return program->symbolName(place);
        const auto symbol = loaded->module->elf().symbolAt(place);
        if (!symbol) return {};
        const std::string raw(symbol->name.substr(0, symbol->name.find('@')));
        int status = 0;
        char* readable = abi::__cxa_demangle(raw.c_str(), nullptr, nullptr, &status);
        std::string name = status == 0 && readable ? readable : raw;
        std::free(readable);
        return name;
    };
}

}  // namespace calltrace
