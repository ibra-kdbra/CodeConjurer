#if defined(__linux__)

#include <dlfcn.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>

#include <mutex>

#include "system.hpp"

// The signal handler can interrupt a thread anywhere, also inside of the thread sanitizer. So it
// contains no calls of the sanitizer.
#if defined(__clang__)
#define HOOK_PLAIN __attribute__((disable_sanitizer_instrumentation))
#else
#define HOOK_PLAIN __attribute__((no_sanitize_thread, no_sanitize_address, no_sanitize_undefined))
#endif

namespace hook::detail {

namespace {

// The system is called directly: the functions of the C library could be hooked, and some of them
// take locks that a stopped thread may hold. Errors are negative results; errno is not touched.
HOOK_PLAIN long system_call(long number, long a = 0, long b = 0, long c = 0, long d = 0, long e = 0, long f = 0) noexcept {
    long result = 0;
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    __asm__ volatile("syscall"
                     : "=a"(result)
                     : "a"(number), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
                     : "rcx", "r11", "memory");
    return result;
}

template <typename T>
HOOK_PLAIN long as_long(T* pointer) noexcept {
    return reinterpret_cast<long>(pointer);
}

bool failed(long result) noexcept { return result < 0 && result >= -4095; }

long open_file(const char* path, int flags) noexcept {
    return system_call(SYS_openat, AT_FDCWD, as_long(path), flags | O_CLOEXEC);
}

void close_file(long file) noexcept { system_call(SYS_close, file); }

// Reads a file of /proc character by character.
class Reader {
public:
    explicit Reader(const char* path) noexcept : file_(open_file(path, O_RDONLY)) {}
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader() {
        if (!failed(file_)) {
            close_file(file_);
        }
    }

    bool open() const noexcept { return !failed(file_); }

    int next() noexcept {  // -1 at the end
        if (position_ == size_) {
            const long count = failed(file_) ? 0 : system_call(SYS_read, file_, as_long(buffer_), sizeof buffer_);
            if (failed(count) || count == 0) {
                return -1;
            }
            size_ = count;
            position_ = 0;
        }
        return static_cast<unsigned char>(buffer_[position_++]);
    }

    // Reads a number and the character behind it.
    std::uint64_t number(unsigned base, int& behind) noexcept {
        std::uint64_t value = 0;
        for (;;) {
            behind = next();
            unsigned digit = base;
            if (behind >= '0' && behind <= '9') {
                digit = static_cast<unsigned>(behind - '0');
            } else if (behind >= 'a' && behind <= 'f') {
                digit = static_cast<unsigned>(behind - 'a') + 10;
            }
            if (digit >= base) {
                return value;
            }
            value = value * base + digit;
        }
    }

    // Skips everything up to this character. Returns false at the end of the file.
    bool skip_to(char wanted) noexcept {
        for (int character = next(); character != -1; character = next()) {
            if (character == wanted) {
                return true;
            }
        }
        return false;
    }

private:
    long file_;
    long size_ = 0;
    long position_ = 0;
    char buffer_[4096];
};

// Goes through the memory of the process, including the gaps.
class Regions {
public:
    enum class Kind { ordinary, heap, stack };

    bool open() const noexcept { return reader_.open(); }

    bool next(Region& region, Kind& kind) noexcept {
        kind = Kind::ordinary;
        if (waiting_) {
            waiting_ = false;
            region = found_;
            kind = found_kind_;
            end_ = region.end;
            return true;
        }
        if (!read()) {
            if (end_ == last_address) {
                return false;
            }
            region = Region();
            region.begin = end_;
            region.end = last_address;
            end_ = last_address;
            return true;
        }
        if (found_.begin > end_) {
            waiting_ = true;
            region = Region();
            region.begin = end_;
            region.end = found_.begin;
            return true;
        }
        region = found_;
        kind = found_kind_;
        end_ = region.end;
        return true;
    }

private:
    static constexpr std::uintptr_t last_address = 0x7ffffffff000;

    bool read() noexcept {  // 55d0c0a00000-55d0c0a21000 r-xp 00001000 08:01 1234      /usr/bin/x
        int behind = 0;
        found_ = Region();
        found_kind_ = Kind::ordinary;
        found_.begin = reader_.number(16, behind);
        if (behind != '-') {
            return false;
        }
        found_.end = reader_.number(16, behind);
        found_.used = true;
        found_.readable = reader_.next() == 'r';
        const bool writable = reader_.next() == 'w';
        found_.executable = reader_.next() == 'x';
        found_.shared = reader_.next() == 's';
        found_.protection = (found_.readable ? PROT_READ : 0UL) | (writable ? PROT_WRITE : 0UL) | (found_.executable ? PROT_EXEC : 0UL);
        reader_.next();
        reader_.number(16, behind);  // offset
        const std::uint64_t major = reader_.number(16, behind);
        const std::uint64_t minor = reader_.number(16, behind);
        const std::uint64_t inode = reader_.number(10, behind);
        found_.module = inode == 0 ? 0 : (major << 52 ^ minor << 40 ^ inode) | std::uint64_t{1} << 63;
        while (behind == ' ') {
            behind = reader_.next();
        }
        if (behind == '[') {
            const int name = reader_.next();
            const int second = reader_.next();
            if (name == 'h') {
                found_kind_ = Kind::heap;
            } else if (name == 's' && second == 't') {
                found_kind_ = Kind::stack;
            }
            behind = second;
        }
        return behind == '\n' || reader_.skip_to('\n');
    }

    Reader reader_{"/proc/self/maps"};
    std::uintptr_t end_ = 0;
    Region found_;
    Kind found_kind_ = Kind::ordinary;
    bool waiting_ = false;
};

unsigned long protect(std::uintptr_t begin, std::size_t size, unsigned long protection) noexcept {
    return static_cast<unsigned long>(
        -system_call(SYS_mprotect, static_cast<long>(begin), static_cast<long>(size), static_cast<long>(protection)));
}

std::uint64_t distance_between(std::uint64_t a, std::uint64_t b) noexcept { return a > b ? a - b : b - a; }

}  // namespace

void prepare_system() noexcept {}

bool query(std::uintptr_t address, Region& region) noexcept {
    Regions regions;
    Regions::Kind kind = Regions::Kind::ordinary;
    if (!regions.open()) {
        return false;
    }
    while (regions.next(region, kind)) {
        if (address < region.end) {
            return true;
        }
    }
    region = Region();
    region.begin = address;
    region.end = address + 1;
    return true;
}

std::uint64_t module_of_variable(std::uintptr_t address) noexcept {
    Regions regions;
    Regions::Kind kind = Regions::Kind::ordinary;
    Region region;
    std::uint64_t before = 0;
    while (regions.open() && regions.next(region, kind)) {
        // Variables without an initial value are not in the file, but directly behind the others.
        const bool belongs = region.used && !region.executable && kind == Regions::Kind::ordinary;
        const std::uint64_t module = region.module == 0 && belongs ? before : region.module;
        if (address < region.end) {
            return module;
        }
        before = module;
    }
    return 0;
}

std::uint8_t* allocate_code_block(std::uint64_t low, std::uint64_t high, std::uint64_t wish) noexcept {
    // Another thread can take the place between the search and the allocation.
    for (int attempt = 0; attempt < 20; ++attempt) {
        Regions regions;
        Regions::Kind kind = Regions::Kind::ordinary;
        Regions::Kind before = Regions::Kind::ordinary;
        Region region;
        std::uint64_t best = 0;
        std::uint64_t best_distance = ~std::uint64_t{0};
        std::uint64_t gap_begin = 0;
        std::uint64_t gap_end = 0;
        const auto consider_gap = [&](bool below_stack) {
            if (gap_end == 0) {
                return;
            }
            // The heap grows upwards and the stack downwards, so there is space left for them.
            std::uint64_t begin = gap_begin < 0x10000 ? 0x10000 : gap_begin;
            std::uint64_t end = gap_end;
            constexpr std::uint64_t reserve = 0x10000000;
            if (before == Regions::Kind::heap) {
                begin += reserve;
            }
            if (below_stack) {
                end = end > reserve ? end - reserve : 0;
            }
            begin = begin > low ? begin : low;
            end = end < high ? end : high;
            begin = (begin + code_block_size - 1) & ~std::uint64_t{code_block_size - 1};
            end &= ~std::uint64_t{code_block_size - 1};
            if (begin >= end) {
                return;
            }
            const std::uint64_t last = end - code_block_size;
            const std::uint64_t place = wish < begin ? begin : wish > last ? last : wish & ~std::uint64_t{code_block_size - 1};
            if (distance_between(place, wish) < best_distance) {
                best = place;
                best_distance = distance_between(place, wish);
            }
        };
        while (regions.next(region, kind)) {
            if (region.used) {
                consider_gap(kind == Regions::Kind::stack);
                gap_end = 0;
                before = kind;
            } else {
                gap_begin = region.begin;
                gap_end = region.end;
            }
        }
        consider_gap(false);
        if (best == 0) {
            return nullptr;
        }
        constexpr int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE;
        const long result = system_call(SYS_mmap, static_cast<long>(best), code_block_size, PROT_READ | PROT_WRITE, flags, -1);
        if (result == static_cast<long>(best)) {
            return reinterpret_cast<std::uint8_t*>(result);
        }
        if (!failed(result)) {  // a kernel that does not know the flag
            system_call(SYS_munmap, result, code_block_size);
        } else if (result != -EEXIST) {
            return nullptr;
        }
    }
    return nullptr;
}

void free_code_block(std::uint8_t* block) noexcept { system_call(SYS_munmap, as_long(block), code_block_size); }

// Copies without the functions of the C library. The sanitizers know nothing about the memory of
// code, so they must not look at these writes.
static void copy_bytes(void* to, const std::uint8_t* from, std::size_t count) noexcept {
    __asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(count) : : "memory");
}

unsigned long write_block(std::uint8_t* block, std::uint8_t* place, const std::uint8_t* bytes, std::size_t count) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(block);
    if (const unsigned long error = protect(address, code_block_size, PROT_READ | PROT_WRITE)) {
        return error;
    }
    copy_bytes(place, bytes, count);
    return protect(address, code_block_size, PROT_READ | PROT_EXEC);
}

unsigned long write_code(std::uintptr_t address, const std::uint8_t* bytes, std::size_t count) noexcept {
    // The bytes can lie on two pages with different protection. This code itself can lie on one of
    // them, so the pages stay executable.
    constexpr std::uintptr_t page_size = 4096;
    constexpr unsigned long everything = PROT_READ | PROT_WRITE | PROT_EXEC;
    const std::uintptr_t first = address & ~(page_size - 1);
    const std::uintptr_t second = (address + count - 1) & ~(page_size - 1);
    Region region;
    if (!query(first, region)) {
        return EACCES;
    }
    const unsigned long first_protection = region.protection;
    if (second >= region.end && !query(second, region)) {
        return EACCES;
    }
    const unsigned long second_protection = region.protection;

    if (first_protection != everything) {
        if (const unsigned long error = protect(first, page_size, everything)) {
            return error;
        }
    }
    if (second != first && second_protection != everything) {
        if (const unsigned long error = protect(second, page_size, everything)) {
            if (first_protection != everything) {
                protect(first, page_size, first_protection);
            }
            return error;
        }
    }
    const std::uintptr_t word = address & ~std::uintptr_t{7};
    if (address + count <= word + 8) {
        // One write: a processor sees all bytes or none.
        std::uint64_t value = 0;
        __asm__ volatile("movq %1, %0" : "=r"(value) : "m"(*reinterpret_cast<std::uint64_t*>(word)));
        for (std::size_t i = 0; i < count; ++i) {
            const std::uintptr_t shift = 8 * (address - word + i);
            value = (value & ~(std::uint64_t{0xff} << shift)) | std::uint64_t{bytes[i]} << shift;
        }
        __asm__ volatile("movq %1, %0" : "=m"(*reinterpret_cast<std::uint64_t*>(word)) : "r"(value));
    } else {
        copy_bytes(reinterpret_cast<void*>(address), bytes, count);
    }
    __builtin___clear_cache(reinterpret_cast<char*>(address), reinterpret_cast<char*>(address + count));
    if (first_protection != everything) {
        protect(first, page_size, first_protection);
    }
    if (second != first && second_protection != everything) {
        protect(second, page_size, second_protection);
    }
    return 0;
}

// Threads
//
// A signal is sent to every other thread; its handler waits until the change is done. The signal
// has a handler only for this time. A thread that blocks the signal is accepted if it is asleep.

enum State : int {
    asked,    // the signal is on its way
    stopped,  // the thread waits in the handler
    asleep,   // the thread does not take the signal, but sleeps in the kernel
    gone,     // the thread has ended
};

// Numbers that the handler shares with the thread that changes the code.
template <typename T>
class Shared {
public:
    HOOK_PLAIN T load() const noexcept { return __atomic_load_n(&value_, __ATOMIC_SEQ_CST); }
    HOOK_PLAIN void store(T value) noexcept { __atomic_store_n(&value_, value, __ATOMIC_SEQ_CST); }
    HOOK_PLAIN void add(T value) noexcept { __atomic_fetch_add(&value_, value, __ATOMIC_SEQ_CST); }
    HOOK_PLAIN void replace(T expected, T value) noexcept {
        __atomic_compare_exchange_n(&value_, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }

private:
    T value_ = T();
};

struct ThreadEntry {
    int id;
    Shared<int> state;
    Shared<std::uintptr_t> position;  // from the handler, if the state is "stopped"
    std::uintptr_t sleep_position;    // from /proc, if the state is "asleep"
    ucontext_t* context;
};

struct SignalAction {  // as the kernel wants it
    void (*handler)(int, siginfo_t*, void*);
    unsigned long flags;
    void (*restorer)();
    std::uint64_t mask;
};

struct ThreadTable {
    std::size_t bytes;
    std::size_t capacity;
    Shared<std::size_t> size;
    Shared<int> arrived;
    Shared<int> released;
    int signal;
    SignalAction old_action;
    std::uint64_t old_mask;
    ThreadEntry threads[1];
};

namespace {

Shared<ThreadTable*> current_table;
Shared<int> inside_handler;

HOOK_PLAIN long futex(Shared<int>& word, int operation, int value, const timespec* limit = nullptr) noexcept {
    return system_call(SYS_futex, as_long(&word), operation | FUTEX_PRIVATE_FLAG, value, as_long(limit));
}

void sleep_for(long nanoseconds) noexcept {
    const timespec time = {0, nanoseconds};
    system_call(SYS_nanosleep, as_long(&time));
}

HOOK_PLAIN int thread_id() noexcept { return static_cast<int>(system_call(SYS_gettid)); }

HOOK_PLAIN void on_stop(int, siginfo_t*, void* context) {
    // The order of these two lines tells resume() when nobody can use the table any more.
    inside_handler.add(1);
    if (ThreadTable* table = current_table.load()) {
        const int id = thread_id();
        const std::size_t size = table->size.load();
        for (std::size_t i = 0; i < size; ++i) {
            ThreadEntry& entry = table->threads[i];
            if (entry.id != id) {
                continue;
            }
            entry.context = static_cast<ucontext_t*>(context);
            entry.position.store(static_cast<std::uintptr_t>(entry.context->uc_mcontext.gregs[REG_RIP]));
            entry.state.store(stopped);
            table->arrived.add(1);
            futex(table->arrived, FUTEX_WAKE, 1);
            while (table->released.load() == 0) {
                futex(table->released, FUTEX_WAIT, 0);
            }
            break;
        }
    }
    inside_handler.add(-1);
}

long change_action(int signal, const SignalAction* action, SignalAction* old_action) noexcept {
    return system_call(SYS_rt_sigaction, signal, as_long(action), as_long(old_action), sizeof(std::uint64_t));
}

// The path of a file about a thread of this process.
struct ThreadPath {
    ThreadPath(int id, const char* name) noexcept {
        std::size_t size = 0;
        for (const char* c = "/proc/self/task/"; *c != '\0'; ++c) {
            text[size++] = *c;
        }
        char digits[12];
        int count = 0;
        for (int rest = id; rest > 0; rest /= 10) {
            digits[count++] = static_cast<char>('0' + rest % 10);
        }
        while (count > 0) {
            text[size++] = digits[--count];
        }
        for (const char* c = name; *c != '\0'; ++c) {
            text[size++] = *c;
        }
        text[size] = '\0';
    }
    char text[48];
};

bool has_ended(int id) noexcept {  // 123 (name) S 1 ...
    Reader reader(ThreadPath(id, "/stat").text);
    if (!reader.open()) {
        return true;
    }
    int state = -1;
    while (reader.skip_to(')')) {
        reader.next();
        state = reader.next();
    }
    return state == 'Z' || state == 'X' || state == -1;
}

bool blocks_signal(int id, int signal) noexcept {
    Reader reader(ThreadPath(id, "/status").text);
    static constexpr char name[] = "SigBlk:\t";
    for (;;) {
        std::size_t length = 0;
        int character = reader.next();
        while (name[length] != '\0' && character == name[length]) {
            ++length;
            character = name[length] == '\0' ? 0 : reader.next();
        }
        if (name[length] == '\0') {
            return (reader.number(16, character) >> (signal - 1) & 1) != 0;
        }
        if (character == -1 || (character != '\n' && !reader.skip_to('\n'))) {
            return false;
        }
    }
}

// Is the thread waiting in a system call? Gives the number of the call and the position in the program.
bool sleeps_in_kernel(int id, std::uint64_t& number, std::uintptr_t& position) noexcept {  // 202 0x1 ... 0x7ffd1234 0x7f001234
    Reader reader(ThreadPath(id, "/syscall").text);
    int behind = 0;
    number = reader.number(10, behind);
    if (behind != ' ') {
        return false;  // running, or -1: interrupted somewhere else
    }
    while (behind != '\n' && behind != -1) {
        position = reader.number(16, behind);  // "0x" gives an extra 0
    }
    return position != 0;
}

std::uint64_t milliseconds() noexcept {
    timespec now = {};
    system_call(SYS_clock_gettime, CLOCK_MONOTONIC, as_long(&now));
    return static_cast<std::uint64_t>(now.tv_sec) * 1000 + static_cast<std::uint64_t>(now.tv_nsec) / 1000000;
}

// Calls a function with the number of each thread. Returns false if the threads cannot be listed.
template <typename Function>
bool for_each_thread(Function function) noexcept {
    const long directory = open_file("/proc/self/task", O_RDONLY | O_DIRECTORY);
    if (failed(directory)) {
        return false;
    }
    alignas(dirent64) char buffer[1024];
    long count = 0;
    while ((count = system_call(SYS_getdents64, directory, as_long(buffer), sizeof buffer)) > 0) {
        for (long position = 0; position < count;) {
            const auto* entry = reinterpret_cast<const dirent64*>(buffer + position);
            int id = 0;
            for (const char* c = entry->d_name; *c >= '0' && *c <= '9'; ++c) {
                id = id * 10 + (*c - '0');
            }
            if (id != 0) {
                function(id);
            }
            position += entry->d_reclen;
        }
    }
    close_file(directory);
    return count == 0;
}

// Waits until every thread that was asked has stopped, sleeps or has ended. The limit is in milliseconds.
bool wait_for_threads(ThreadTable& table, std::uint64_t limit) noexcept {
    const std::uint64_t begin = milliseconds();
    for (;;) {
        const int arrived = table.arrived.load();
        const std::size_t size = table.size.load();
        bool complete = true;
        for (std::size_t i = 0; i < size; ++i) {
            complete = complete && table.threads[i].state.load() != asked;
        }
        if (complete) {
            return true;
        }
        const timespec pause = {0, 2000000};
        if (futex(table.arrived, FUTEX_WAIT, arrived, &pause) != -ETIMEDOUT) {
            continue;
        }
        for (std::size_t i = 0; i < size; ++i) {
            ThreadEntry& entry = table.threads[i];
            if (entry.state.load() != asked) {
                continue;
            }
            std::uint64_t number = 0;
            std::uintptr_t position = 0;
            if (has_ended(entry.id)) {
                entry.state.replace(asked, gone);
            } else if (blocks_signal(entry.id, table.signal) && sleeps_in_kernel(entry.id, number, position)) {
                // The thread may have reached the handler in the meantime and sleep there. Then its
                // state is not "asked" any more, and the position of the handler does not count.
                entry.sleep_position = position;
                entry.state.replace(asked, asleep);
            }
        }
        if (milliseconds() - begin > limit) {
            return false;
        }
    }
}

// Asks all threads that are not in the table yet. Returns false if the table is full.
bool ask_new_threads(ThreadTable& table, int self, std::size_t& found) noexcept {
    bool enough_space = true;
    const bool listed = for_each_thread([&](int id) {
        const std::size_t size = table.size.load();
        for (std::size_t i = 0; i < size; ++i) {
            if (table.threads[i].id == id) {
                return;
            }
        }
        if (id == self) {
            return;
        }
        if (size == table.capacity) {
            enough_space = false;
            return;
        }
        ++found;
        ThreadEntry& entry = table.threads[size];
        entry.id = id;
        // sigwait() for all signals would take this one as well.
        std::uint64_t number = 0;
        std::uintptr_t position = 0;
        const bool waits_for_signals = sleeps_in_kernel(id, number, position) && number == SYS_rt_sigtimedwait;
        entry.sleep_position = position;
        entry.state.store(waits_for_signals ? asleep : asked);
        table.size.store(size + 1);
        if (!waits_for_signals &&
            failed(system_call(SYS_tgkill, system_call(SYS_getpid), id, table.signal))) {
            entry.state.store(gone);
        }
    });
    return listed && enough_space;
}

}  // namespace

extern "C" __attribute__((visibility("hidden"))) void hook_return_from_signal();
__asm__(
    ".text\n"
    ".globl hook_return_from_signal\n"
    ".hidden hook_return_from_signal\n"
    ".type hook_return_from_signal, @function\n"
    "hook_return_from_signal:\n"
    "    mov $15, %eax\n"  // rt_sigreturn
    "    syscall\n"
    ".size hook_return_from_signal, . - hook_return_from_signal\n");

bool OtherThreads::stop() noexcept {
    std::size_t threads = 0;
    if (!for_each_thread([&](int) { ++threads; })) {
        return false;
    }
    if (threads == 1) {
        return true;
    }
    // A thread that blocks the signal can spin until a thread that is stopped already unlocks
    // something. Therefore all threads may go on after a short time, and it is tried again.
    constexpr std::uint64_t limits[] = {50, 50, 100, 100, 200, 500, 2000};
    std::size_t attempt = 0;
    std::size_t capacity = 2 * threads + 16;
    for (;;) {
        const std::size_t bytes = sizeof(ThreadTable) + capacity * sizeof(ThreadEntry);
        const long memory = system_call(SYS_mmap, 0, static_cast<long>(bytes), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1);
        if (failed(memory)) {
            return false;
        }
        table_ = reinterpret_cast<ThreadTable*>(memory);  // everything in it is zero
        table_->bytes = bytes;
        table_->capacity = capacity;

        const std::uint64_t all_signals = ~std::uint64_t{0};
        system_call(SYS_rt_sigprocmask, SIG_SETMASK, as_long(&all_signals), as_long(&table_->old_mask), sizeof all_signals);

        // The highest signal that nobody uses.
        constexpr int last_signal = 64;
        constexpr int first_signal = 35;
        for (int signal = last_signal; signal >= first_signal && table_->signal == 0; --signal) {
            if (change_action(signal, nullptr, &table_->old_action) == 0 && table_->old_action.handler == nullptr) {
                table_->signal = signal;
            }
        }
        if (table_->signal == 0) {
            resume();
            return false;
        }
        current_table.store(table_);
        constexpr unsigned long has_restorer = 0x04000000;
        const SignalAction action = {on_stop, SA_SIGINFO | SA_RESTART | SA_ONSTACK | has_restorer, hook_return_from_signal, all_signals};
        change_action(table_->signal, &action, nullptr);

        // Threads that still run can create new ones, so the list is read until nothing is new.
        bool in_time = true;
        for (;;) {
            std::size_t found = 0;
            const bool enough_space = ask_new_threads(*table_, thread_id(), found);
            in_time = wait_for_threads(*table_, limits[attempt]);
            if (!in_time) {
                break;
            }
            if (!enough_space) {
                break;
            }
            if (found == 0) {
                count_ = table_->size.load();
                return true;
            }
        }
        resume();
        if (in_time) {
            capacity *= 2;
            if (capacity > 1000000) {
                return false;
            }
        } else {
            if (attempt == sizeof limits / sizeof limits[0] - 1) {
                return false;
            }
            // On a busy computer the owner of the lock needs some time to get a processor.
            sleep_for(static_cast<long>(limits[attempt]) * 200000);
            ++attempt;
        }
    }
}

void OtherThreads::resume() noexcept {
    if (table_ == nullptr) {
        return;
    }
    if (table_->signal != 0) {
        table_->released.store(1);
        futex(table_->released, FUTEX_WAKE, 0x7fffffff);
        // Ignoring a signal also discards the ones that have not been delivered.
        const SignalAction ignore = {reinterpret_cast<void (*)(int, siginfo_t*, void*)>(1), 0, nullptr, 0};
        change_action(table_->signal, &ignore, nullptr);
        current_table.store(nullptr);
        for (int i = 0; inside_handler.load() != 0; ++i) {
            if (i < 20) {
                system_call(SYS_sched_yield);
            } else {
                sleep_for(50000);
            }
        }
        change_action(table_->signal, &table_->old_action, nullptr);
        // The last instructions of the handler belong to this library, which can be unloaded soon.
        // The kernel gives a thread its old signal mask back when it leaves the handler.
        const std::uint64_t begin = milliseconds();
        for (std::size_t i = 0; i < table_->size.load(); ++i) {
            const ThreadEntry& entry = table_->threads[i];
            while (entry.state.load() == stopped && blocks_signal(entry.id, table_->signal) && milliseconds() - begin < 1000) {
                sleep_for(20000);
            }
        }
    }
    const std::uint64_t old_mask = table_->old_mask;
    system_call(SYS_munmap, as_long(table_), static_cast<long>(table_->bytes));
    system_call(SYS_rt_sigprocmask, SIG_SETMASK, as_long(&old_mask), 0, sizeof old_mask);
    table_ = nullptr;
    count_ = 0;
}

OtherThreads::~OtherThreads() { resume(); }

std::uintptr_t OtherThreads::position(std::size_t thread) const noexcept {
    const ThreadEntry& entry = table_->threads[thread];
    switch (entry.state.load()) {
    case stopped:
        return entry.position.load();
    case asleep:
        return entry.sleep_position;
    default:
        return 0;
    }
}

bool OtherThreads::set_position(std::size_t thread, std::uintptr_t position) noexcept {
    ThreadEntry& entry = table_->threads[thread];
    if (entry.state.load() != stopped) {
        return false;
    }
    entry.context->uc_mcontext.gregs[REG_RIP] = static_cast<greg_t>(position);
    entry.position.store(position);
    return true;
}

// Every process has its own file /proc/self/stat, and all copies of the library in the process see
// the same one.
ProcessLock::ProcessLock() noexcept : handle_(open_file("/proc/self/stat", O_RDONLY)) {
    while (!failed(handle_) && system_call(SYS_flock, handle_, LOCK_EX) == -EINTR) {
    }
}

ProcessLock::~ProcessLock() {
    if (!failed(handle_)) {
        // Closing is not enough: a child process may have inherited the file.
        system_call(SYS_flock, handle_, LOCK_UN);
        close_file(handle_);
    }
}

namespace {
std::mutex library_lock;  // needs no constructor and no destructor
}

void lock() noexcept { library_lock.lock(); }
void unlock() noexcept { library_lock.unlock(); }

Code find_symbol(const char* module, const char* name, void*& address) noexcept {
    void* library = dlopen(module, RTLD_LAZY | RTLD_NOLOAD);
    if (library == nullptr) {
        return Code::name_not_found;
    }
    address = dlsym(library, name);
    dlclose(library);
    return address == nullptr ? Code::name_not_found : Code::none;
}

bool needed_while_stopped(std::uintptr_t) noexcept { return false; }

void sleep_shortly() noexcept { sleep_for(100000); }

}  // namespace hook::detail

#endif
