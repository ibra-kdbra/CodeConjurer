// Starts or joins a program and reports the calls of its functions.
#pragma once

#include "report/inspector.h"
#include "report/report.h"
#include "trace/call_stack.h"
#include "trace/instruction.h"
#include "trace/module.h"

#include <csignal>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <sys/user.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace calltrace {

// The program could not be started or joined. `status` is the exit status for this case.
class StartError : public std::runtime_error {
public:
    StartError(const std::string& text, int status) : std::runtime_error(text), status(status) {}
    int status;
};

struct TraceSettings {
    bool followChildren = true;
    bool libraries = false;
    bool returns = false;
    bool time = false;
    bool keepRandomAddresses = false;
    std::optional<int> deepest;
    std::optional<std::uint64_t> mostCalls;
    std::string debugDirectory = "/usr/lib/debug";
};

class Tracer {
public:
    using WarningHandler = std::function<void(const std::string&)>;

    // `module` is the program whose functions are observed.
    Tracer(TraceSettings settings, std::shared_ptr<Module> module, FileIdentity identity, FunctionFilter filter,
           CallInspector& inspector, Report& report, WarningHandler warn);
    ~Tracer();
    Tracer(const Tracer&) = delete;
    Tracer& operator=(const Tracer&) = delete;

    // Starts the program and returns its exit status in the way of a shell. `path` is what is executed,
    // `arguments` includes the name of the program. Both functions throw StartError.
    int launch(const std::string& path, const std::vector<std::string>& arguments);
    // Observes a running process until it ends or the user interrupts. Returns 0.
    int attach(pid_t pid);

    std::uint64_t reportedCalls() const { return reportedCalls_; }

private:
    struct EntryPoint {
        std::uint8_t original = 0;
        CodeBytes code{};
        const FunctionGroup* functions = nullptr;
        Program* program = nullptr;
        std::uint64_t bias = 0;
    };
    using EntryPoints = std::unordered_map<std::uint64_t, EntryPoint>;

    // Breakpoints that are not at the start of a reported function.
    enum class Purpose {
        Return,        // behind a call
        ProgramStart,  // the first instruction after the loader has finished
        Libraries,     // the loader has loaded or removed a library
        Signals        // a function that changes the treatment of signals
    };
    struct ExtraPoint {
        std::uint8_t original = 0;
        CodeBytes code{};
        bool inserted = false;
        Purpose purpose = Purpose::Return;
        std::uint32_t users = 0;
    };

    // What a program wants to happen with a signal, in the form of the system call rt_sigaction.
    struct SignalAction {
        std::uint64_t handler = 0;
        std::uint64_t flags = 0;
        std::uint64_t restorer = 0;
        std::uint64_t mask = 0;
    };

    // The code at the start address runs once, before all other code of the program itself. After that its place is free.
    enum class Start { Expected, Reached, Done };

    // Shared by processes after vfork.
    struct AddressSpace {
        explicit AddressSpace(pid_t pid) : memory(pid) {}
        MemoryFile memory;
        std::shared_ptr<const EntryPoints> entries;
        bool entriesInserted = false;
        std::unordered_map<std::uint64_t, ExtraPoint> extra;
        std::uint64_t bias = 0;  // of the program itself
        std::vector<LoadedModule> modules;
        std::unordered_set<std::uint64_t> unknownPages;  // code that belongs to no file
        std::uint64_t copyPlace = 0;  // where single instructions are executed; 0 if there is none
        CodeBytes copyOriginal{};
        bool copyUsed = false;
        std::optional<CodeBytes> copyContent;
        Start start = Start::Expected;
    };

    struct Process {
        pid_t pid = 0;
        std::shared_ptr<AddressSpace> space;
        bool isSilent = false;  // not to be followed, but it still shares the memory of its parent
        std::optional<std::pair<int, std::uint64_t>> fault;  // last signal because of a forbidden access
        SignalAction trapAction;  // for SIGTRAP
    };

    struct Thread {
        pid_t tid = 0;
        Process* process = nullptr;
        bool isStopped = false;
        bool waitsForChild = false;  // in vfork, cannot be stopped
        bool detachAtOnce = false;   // a child that is not followed
        bool isLeaving = false;      // let go at its next stop, which is on its way
        bool isZombie = false;       // the first thread has ended, others of the process have not
        CallStack stack;
        std::unordered_map<const Function*, int> active;  // for measuring time
        // State at a breakpoint that was reported but whose instruction could not be executed because of a signal.
        std::optional<user_regs_struct> interrupted;
        bool blocksTrap = false;  // SIGTRAP is among the blocked signals
        bool hasWaitingTrap = false;  // a blocked SIGTRAP of the program was taken away and must be sent again
        bool wasTrapped = false;   // by a breakpoint or a single step, since it was last resumed
        // The system has to look at the state of the thread again when it goes on: for a system call that was interrupted,
        // or because the whole program is to stand still.
        bool stopsOnceMore = false;
        std::optional<user_regs_struct> resumed;  // behind the last breakpoint
        std::optional<siginfo_t> postponedTrap;   // a SIGTRAP of the program that has to be delivered again
        // Return address place of a function that changes the treatment of signals. Its system calls are observed.
        std::optional<std::uint64_t> signalCallSlot;
    };

    class StackWalker;

    // Start
    void blockSignals();
    void restoreSignals() const;
    void prepareSpace(Process& process, pid_t stopped, bool isRunning);
    void addEntries(const AddressSpace& space, Module& module, std::uint64_t bias, EntryPoints& out) const;
    // Writes breakpoints, or with `insert` false what was there before.
    void writeEntries(AddressSpace& space, const EntryPoints& entries, pid_t stopped, bool insert);
    void updateLibraries(Process& process, pid_t stopped);
    void addLoaderHook(AddressSpace& space, pid_t pid, std::uint64_t loaderBase);
    void refresh(AddressSpace& space, std::uint64_t address, ExtraPoint& point) const;
    static void forgetModules(AddressSpace& space);
    void addHook(AddressSpace& space, pid_t stopped, std::uint64_t address, Purpose purpose);
    bool hasPassedStart(const AddressSpace& space, pid_t pid, std::uint64_t entry) const;
    void atProgramStart(Thread& thread);
    void addSignalHooks(AddressSpace& space, pid_t pid, pid_t stopped);

    // The treatment of SIGTRAP
    std::optional<std::int64_t> callSystem(Thread& thread, std::uint64_t number, std::array<std::uint64_t, 4> arguments);
    std::optional<SignalAction> trapActionOf(Thread& thread);
    void setTrapAction(Thread& thread, const SignalAction& action);
    void repairTreatmentOfTrap(Thread& thread);
    void deliverTrap(Thread& thread, const siginfo_t& info);
    void handleSystemCall(Thread& thread);

    // Events
    int run();
    // Handles one event and waits for it if necessary. False if there is nobody left who could cause one.
    bool handleNext();
    bool isDone() const;
    void handle(pid_t tid, int status);
    void handleEnd(pid_t tid, int status);
    void handleTrap(Thread& thread);
    void goOn(Thread& thread, int signal = 0);
    void handleSignal(Thread& thread, int signal);
    void handleNewTask(Thread& creator, int event);
    void handleExec(Thread& thread);
    void handleRequest(const siginfo_t& info);
    void takeRequests();

    // Breakpoints
    void atEntry(Thread& thread, const EntryPoint& point, std::uint64_t address, user_regs_struct& registers);
    void atReturn(Thread& thread, std::uint64_t address, user_regs_struct& registers);
    void continueFrom(Thread& thread, std::uint64_t address, const CodeBytes& code, user_regs_struct& registers);
    // Executes one instruction. False if the thread stopped for another reason first; that is handled later.
    // Puts an instruction where it can be executed without its breakpoint.
    bool writeCopy(AddressSpace& space, pid_t stopped, const CodeBytes& code);
    bool step(Thread& thread, std::uint64_t instruction, std::uint64_t address, user_regs_struct& registers);
    void addReturnPoint(Thread& thread, std::uint64_t address);
    void dropReturnPoint(AddressSpace& space, std::uint64_t address);
    void reportLeft(Thread& thread, const std::vector<ActiveCall>& left);
    // Returns the time since the start of the call if it was the outermost one of its function.
    std::optional<std::chrono::nanoseconds> forgetCall(Thread& thread, const ActiveCall& call);
    void setByte(const AddressSpace& space, pid_t stopped, std::uint64_t address, std::uint8_t value);
    CodeBytes readCode(const AddressSpace& space, std::uint64_t address) const;
    void removeBreakpoints(AddressSpace& space, pid_t stopped);

    // Threads
    Thread& addThread(pid_t tid, Process& process);
    void removeThread(pid_t tid);
    void removeOtherThreads(Process& process, pid_t survivor);
    void restoreTrap(Thread& thread);
    void resume(Thread& thread, int signal = 0);
    bool isTrapOnItsWay(const Thread& thread) const;
    // The thread stays for one more stop if it has just reached a breakpoint.
    void detach(Thread& thread, int signal = 0);
    std::vector<Thread*> stopThreads(const std::function<bool(const Thread&)>& which);
    void letGo();
    bool readRegisters(const Thread& thread, user_regs_struct& out) const;
    bool writeRegisters(const Thread& thread, user_regs_struct& registers) const;
    Registers collectRegisters(const Thread& thread, const user_regs_struct& registers,
                               CallInspector::Needs needs) const;
    std::shared_ptr<AddressSpace> copySpace(const AddressSpace& from, pid_t child) const;
    std::vector<LoadedModule> loadedModules(const AddressSpace& space, pid_t pid);
    const LoadedModule* moduleAt(AddressSpace& space, pid_t pid, std::uint64_t address);
    ValueReader::SymbolLookup symbolsOf(Thread& thread);
    Origin originOf(const Thread& thread) const { return {thread.process->pid, thread.tid}; }

    TraceSettings settings_;
    std::shared_ptr<Module> module_;
    FileIdentity identity_;
    FunctionFilter filter_;
    CallInspector& inspector_;
    Report& report_;
    WarningHandler warn_;
    ModuleCache cache_;
    std::map<std::uint64_t, std::shared_ptr<const EntryPoints>> entriesByBias_;
    std::set<Module*> examinedLibraries_;

    std::unordered_map<pid_t, std::unique_ptr<Process>> processes_;
    std::unordered_map<pid_t, std::unique_ptr<Thread>> threads_;
    std::unordered_map<pid_t, int> unclaimed_;  // stopped tasks whose creator has not told about them yet
    std::deque<std::pair<pid_t, int>> pending_;

    pid_t child_ = 0;  // the started program
    std::optional<int> childStatus_;
    bool isReleasing_ = false;  // breakpoints are gone, everything that stops is let go
    bool isEnough_ = false;     // the wanted number of calls was reported
    std::uint64_t reportedCalls_ = 0;
    int threadsSeen_ = 0;

    sigset_t requests_{};
    sigset_t originalMask_{};
    struct sigaction originalChildAction_ {};
    struct sigaction originalPipeAction_ {};
    bool signalsBlocked_ = false;
};

}  // namespace calltrace
