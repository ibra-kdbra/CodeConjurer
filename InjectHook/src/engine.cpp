// Installs and removes hooks. The bytes come from relocation.cpp, the system is behind system.hpp.
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "HookLib.h"
#include "hook/hook.hpp"
#include "relocation.hpp"
#include "system.hpp"

namespace hook {

namespace detail {

// A piece of code memory belongs to each hook:
//
//     the function                 the piece
//     +-----------------+          +---------------------------+
//     | jump to the     |--------->| relay: jump to            |-----> the replacement
//     | relay (5 bytes) |          | the replacement           |
//     +-----------------+          +---------------------------+
//     | the rest of the |<---------| the moved instructions,   |<----- original()
//     | function        |          | jump to the rest          |
//     +-----------------+          +---------------------------+
constexpr std::size_t piece_size = relay_size + moved_limit;
static_assert(code_block_size / piece_size == 32, "Block::used has one bit for each piece");

struct Block {
    Block* next;
    std::uint8_t* memory;
    std::uint32_t used;
};

// A function, and everything that is needed to hook it.
struct Site {
    std::uintptr_t requested = 0;  // the address that the user has given
    std::uintptr_t target = 0;     // the address behind jumps that were followed
    std::uintptr_t replacement = 0;
    std::uint64_t module = 0;
    std::uint8_t before[jump_size] = {};
    std::uint8_t after[jump_size] = {};
    Beginning beginning;
    Moved moved;
    bool has_original = false;
    std::uint8_t* piece = nullptr;
    std::uint8_t content[piece_size] = {};

    std::uintptr_t piece_address() const noexcept { return reinterpret_cast<std::uintptr_t>(piece); }
};

struct Record {
    Record* previous = nullptr;
    Record* next = nullptr;
    std::atomic<void*> original{nullptr};
    std::atomic<bool> installed{false};
    std::atomic<bool> enabled{false};
    bool owned = false;     // by a hook object
    bool released = false;  // the hook stays when the object goes away
    bool leaving = false;   // the running transaction removes the hook
    Site site;
};

namespace {

// Constant initialisation and no destructors: hooks work in the constructors and destructors of
// all global objects. The variables are protected by lock().
Record* first_record = nullptr;
Block* first_block = nullptr;
std::uint8_t code_copy[8192];

class Lock {
public:
    Lock() noexcept {
        prepare_system();
        lock();
    }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    ~Lock() { unlock(); }
};

void* pointer(std::uintptr_t address) noexcept { return reinterpret_cast<void*>(address); }

void link(Record& record) noexcept {
    record.previous = nullptr;
    record.next = first_record;
    if (first_record != nullptr) {
        first_record->previous = &record;
    }
    first_record = &record;
}

void unlink(Record& record) noexcept {
    (record.previous != nullptr ? record.previous->next : first_record) = record.next;
    if (record.next != nullptr) {
        record.next->previous = record.previous;
    }
}

// Code memory

std::uint8_t* allocate_piece(std::uint64_t low, std::uint64_t high, std::uint64_t wish) noexcept {
    const auto take = [](Block& block) {
        std::size_t index = 0;
        while ((block.used >> index & 1) != 0) {
            ++index;
        }
        block.used |= std::uint32_t{1} << index;
        return block.memory + index * piece_size;
    };
    for (Block* block = first_block; block != nullptr; block = block->next) {
        const auto address = reinterpret_cast<std::uintptr_t>(block->memory);
        if (block->used != 0xffffffffU && address >= low && address + code_block_size <= high) {
            return take(*block);
        }
    }
    auto* block = new (std::nothrow) Block{first_block, nullptr, 0};
    if (block == nullptr) {
        return nullptr;
    }
    block->memory = allocate_code_block(low, high, wish);
    if (block->memory == nullptr) {
        delete block;
        return nullptr;
    }
    first_block = block;
    return take(*block);
}

void free_piece(std::uint8_t* piece) noexcept {
    for (Block** link = &first_block; *link != nullptr; link = &(*link)->next) {
        Block* block = *link;
        if (piece < block->memory || piece >= block->memory + code_block_size) {
            continue;
        }
        block->used &= ~(std::uint32_t{1} << (static_cast<std::size_t>(piece - block->memory) / piece_size));
        if (block->used == 0) {
            *link = block->next;
            free_code_block(block->memory);
            delete block;
        }
        return;
    }
}

// Runs while the other threads are stopped.
unsigned long write_piece(const Site& site) noexcept {
    std::uint8_t* block = site.piece;
    for (const Block* b = first_block; b != nullptr; b = b->next) {
        if (site.piece >= b->memory && site.piece < b->memory + code_block_size) {
            block = b->memory;
        }
    }
    return write_block(block, site.piece, site.content, piece_size);
}

// Frees a piece of a function that is not hooked any more, as soon as no thread executes it. If a
// thread stays in it, the piece is given up.
void dispose_piece(std::uint8_t* piece) noexcept {
    if (piece == nullptr) {
        return;
    }
    const auto begin = reinterpret_cast<std::uintptr_t>(piece);
    for (int attempt = 0; attempt < 200; ++attempt) {
        bool used = false;
        {
            const ProcessLock process;
            OtherThreads threads;
            if (!threads.stop()) {
                return;
            }
            for (std::size_t i = 0; i < threads.count(); ++i) {
                const std::uintptr_t position = threads.position(i);
                used = used || (position >= begin && position < begin + piece_size);
            }
        }
        if (!used) {
            free_piece(piece);
            return;
        }
        sleep_shortly();
    }
}

// The target

bool is_code(const Region& region) noexcept { return region.used && region.readable && region.executable; }
bool is_code(std::uintptr_t address, Region& region) noexcept { return query(address, region) && is_code(region); }

// The number of bytes of code from an address on, up to a limit. The region contains the address.
std::size_t code_size(std::uintptr_t address, Region region, std::size_t limit) noexcept {
    std::size_t size = 0;
    while (is_code(region)) {
        size = region.end - address;
        if (size >= limit) {
            return limit;
        }
        if (!query(region.end, region)) {
            break;
        }
    }
    return size;
}

// Copies code and returns the number of bytes. No other copy of the library changes the code
// meanwhile, so the beginning of a function is either the old or the new one. Everything that is
// found out about a function must come from one copy: the next look can show other bytes.
std::size_t copy_code(std::uintptr_t address, const Region& region, std::uint8_t* bytes, std::size_t limit) noexcept {
    const ProcessLock process;
    const std::size_t size = code_size(address, region, limit);
    std::memcpy(bytes, pointer(address), size);
    return size;
}

bool begins_with_endbr64(const std::uint8_t* bytes) noexcept {
    return native_mode == Mode::x64 && bytes[0] == 0xf3 && bytes[1] == 0x0f && bytes[2] == 0x1e && bytes[3] == 0xfa;
}

// The first call of an imported function can go to a piece of code that looks up the address:
// push number; jmp.
bool is_unresolved_import(std::uintptr_t address, const Region& region) noexcept {
    std::uint8_t bytes[2 * longest_instruction] = {};
    const std::size_t size = copy_code(address, region, bytes, sizeof bytes);
    const std::size_t begin = begins_with_endbr64(bytes) ? 4 : 0;
    return native_mode == Mode::x64 && size > begin + 5 && bytes[begin] == 0x68 && decode(bytes + begin + 5, size - begin - 5, native_mode).flow == Flow::jump;
}

// A function can be a jump to the real function: in tables for imports, in tables for incremental
// linking, or because the function does nothing else. Jumps to code outside of modules are not
// followed: they belong to other hooks. If the function calls through a pointer to a function of its
// own module, the pointer is a variable of the program, and the function itself is meant.
Error follow_jumps(std::uintptr_t& address, Region& region) noexcept {
    for (int step = 0; step < 16 && is_code(region) && region.module != 0; ++step) {
        std::uint8_t bytes[2 * longest_instruction] = {};
        const std::size_t size = copy_code(address, region, bytes, sizeof bytes);
        Instruction instruction = decode(bytes, size, native_mode);
        std::size_t offset = 0;
        if (instruction.length == 4 && begins_with_endbr64(bytes)) {
            offset = 4;
            instruction = decode(bytes + offset, size - offset, native_mode);
        }
        if (instruction.length == 0) {
            return {};
        }
        const std::uintptr_t place = address + offset;
        if (instruction.flow == Flow::jump) {
            const auto to = static_cast<std::uintptr_t>(destination(bytes + offset, instruction, place, native_mode));
            Region other;
            if (!is_code(to, other) || other.module != region.module) {
                return {};
            }
            const std::size_t available = code_size(to, other, 4096);
            if (jumps_back(static_cast<const std::uint8_t*>(pointer(to)), available, to, address, native_mode)) {
                return {};
            }
            address = to;
            region = other;
            continue;
        }
        const bool in_memory = instruction.flow == Flow::jump_indirect && !instruction.fixed &&
                               (native_mode == Mode::x64 ? instruction.rip_offset != 0 : bytes[offset + instruction.modrm] == 0x25);
        if (!in_memory) {
            return {};
        }
        std::int32_t distance = 0;
        std::memcpy(&distance, bytes + offset + instruction.modrm + 1, sizeof distance);
        std::uintptr_t variable = static_cast<std::uintptr_t>(static_cast<std::intptr_t>(distance));
        if (native_mode == Mode::x64) {
            variable += place + instruction.length;
        }
        Region other;
        if (!query(variable, other) || !other.readable || other.module != region.module || other.end - variable < sizeof variable) {
            return {};
        }
        std::uintptr_t to = 0;
        std::memcpy(&to, pointer(variable), sizeof to);
        if (!is_code(to, other) || other.module == 0) {
            return {};
        }
        if (other.module == region.module) {
            if (!is_unresolved_import(to, other)) {
                return {};
            }
            return {Code::cannot_move, pointer(address), "the function is imported, but its address has not been looked up yet"};
        }
        address = to;
        region = other;
    }
    return {};
}

enum class Condition {
    expected,  // the bytes are the ones that this library knows
    restored,  // the bytes of the function are back, although the hook is on
    changed,   // other bytes: somebody else has changed the function
    gone,      // the function does not exist any more
    unknown,   // the system does not tell anything about the memory
};

Condition condition_of(const Record& record) noexcept {
    const Site& site = record.site;
    Region region;
    if (!query(site.target, region)) {
        return Condition::unknown;
    }
    if (region.module != site.module || code_size(site.target, region, jump_size) < jump_size) {
        return Condition::gone;
    }
    const bool is_before = std::memcmp(pointer(site.target), site.before, jump_size) == 0;
    if (!record.enabled.load()) {
        return is_before ? Condition::expected : Condition::changed;
    }
    if (std::memcmp(pointer(site.target), site.after, jump_size) == 0) {
        return Condition::expected;
    }
    return is_before ? Condition::restored : Condition::changed;
}

constexpr char no_information[] = "the system does not tell what the memory contains";

Error condition_error(const Record& record, Condition condition) noexcept {
    void* target = pointer(record.site.target);
    if (condition == Condition::gone) {
        return {Code::module_gone, target};
    }
    if (condition == Condition::unknown) {
        return {Code::not_supported, target, no_information};
    }
    return {Code::changed_by_others, target, nullptr, 0, static_cast<const std::uint8_t*>(target), jump_size};
}

// The hook is not in the function any more.
void forget(Record& record) noexcept {
    unlink(record);
    record.installed.store(false);
    record.enabled.store(false);
    if (record.site.has_original) {
        record.original.store(pointer(record.site.target));
    }
    if (!record.owned) {
        dispose_piece(record.site.piece);
        delete &record;
    }
}

const char* obstacle_text(Obstacle obstacle) noexcept {
    switch (obstacle) {
    case Obstacle::unknown:
        return "the function begins with an instruction that is not known";
    case Obstacle::breakpoint:
        return "the function begins with a breakpoint";
    case Obstacle::call_inside:
        return "a call would return into the overwritten bytes";
    case Obstacle::jump_inside:
        return "the function jumps into the overwritten bytes";
    default:
        return "an instruction works only at its own address";
    }
}

// "bytes" is a copy of the code.
Error obstacle_error(const Beginning& beginning, std::uintptr_t target, const std::uint8_t* bytes, std::size_t available) noexcept {
    const auto* code = static_cast<const std::uint8_t*>(pointer(target));
    const std::size_t shown = available < 16 ? available : 16;
    if (beginning.obstacle == Obstacle::not_readable) {
        return {Code::not_accessible, code, "the memory ends inside the function", 0, bytes, shown};
    }
    if (beginning.obstacle == Obstacle::too_short) {
        return {Code::too_short, code, nullptr, 0, bytes, beginning.obstacle_offset};
    }
    const std::size_t offset = beginning.obstacle_offset;
    const std::size_t rest = available - offset;
    return {Code::cannot_move, code + offset, obstacle_text(beginning.obstacle), 0, bytes + offset,
            rest < longest_instruction ? rest : longest_instruction};
}

// Prepares the contents of the piece, without writing to it. Returns false if something is out of reach.
bool fill_piece(Site& site, const std::uint8_t* code) noexcept {
    const std::uintptr_t place = site.piece_address();
    write_relay(site.content, place, site.replacement, native_mode);
    for (std::size_t i = relay_size; i < piece_size; ++i) {
        site.content[i] = 0xcc;
    }
    if (site.has_original) {
        site.moved = move(code, site.beginning, site.target, site.content + relay_size, place + relay_size);
        if (site.moved.size == 0) {
            return false;
        }
    }
    return write_jump(site.after, site.target, place, native_mode);
}

// Finds out everything about a function, and reserves its piece of code memory. Nothing that is
// used by a running hook changes. "old" is the function that this hook object had before.
Error prepare_site(Site& site, void* target, void* replacement, const Options& options, const Site& old) noexcept {
    if (target == nullptr || replacement == nullptr) {
        return {Code::null_address, nullptr, target == nullptr ? "the address of the function is a null pointer" : "the address of the replacement is a null pointer"};
    }
    if (target == replacement) {
        return {Code::same_address, target};
    }
    site.requested = reinterpret_cast<std::uintptr_t>(target);
    site.target = site.requested;
    site.replacement = reinterpret_cast<std::uintptr_t>(replacement);
    site.has_original = options.original;
    Region region;
    if (!query(site.target, region)) {
        return {Code::not_supported, target, no_information};
    }
    if (!is_code(region)) {
        return {Code::not_accessible, target};
    }
    Region other;
    if (!is_code(site.replacement, other)) {
        return {Code::not_accessible, replacement, "the replacement is not in executable memory"};
    }
    if (options.follow_jumps) {
        if (Error error = follow_jumps(site.target, region)) {
            return error;
        }
        std::uintptr_t real_replacement = site.replacement;
        if (!follow_jumps(real_replacement, other) && real_replacement == site.target) {
            return {Code::same_address, target};
        }
    }
    if (region.shared) {
        return {Code::not_accessible, pointer(site.target), "the memory is shared with other processes or a file"};
    }
    site.module = region.module;
    if (needed_while_stopped(site.target)) {
        return {Code::needed_by_library, pointer(site.target)};
    }

    for (Record* record = first_record; record != nullptr;) {
        Record* next = record->next;
        const std::uintptr_t other = record->site.target;
        if (other < site.target + jump_size && site.target < other + jump_size) {
            const Condition condition = condition_of(*record);
            if (condition != Condition::gone && condition != Condition::restored) {
                return {Code::already_hooked, pointer(site.target)};
            }
            forget(*record);  // its module was unloaded, and another one took the place
        }
        record = next;
    }

    const std::uint8_t* code = code_copy;
    const std::size_t available = copy_code(site.target, region, code_copy, sizeof code_copy);
    site.beginning = examine(code, available, site.target, native_mode, options.original);
    if (site.beginning.obstacle != Obstacle::none) {
        return obstacle_error(site.beginning, site.target, code, available);
    }
    std::memcpy(site.before, code, jump_size);

    std::uint64_t low = 0;
    std::uint64_t high = ~std::uintptr_t{0};
    limit_place(code, site.beginning, site.target, low, high);
    // The same function again: threads that are still in the old replacement go on using the
    // old piece, so it is kept.
    const bool reuse = old.piece != nullptr && old.target == site.target && old.module == site.module &&
                       old.piece_address() >= low && old.piece_address() + piece_size <= high;
    site.piece = reuse ? old.piece : allocate_piece(low, high, site.target);
    if (site.piece == nullptr) {
        return {Code::no_near_memory, pointer(site.target)};
    }
    bool complete = fill_piece(site, code);
    if (complete && reuse && std::memcmp(site.content + relay_size, old.content + relay_size, moved_limit) != 0) {
        site.piece = allocate_piece(low, high, site.target);
        complete = site.piece != nullptr && fill_piece(site, code);
    }
    if (!complete) {
        if (site.piece != nullptr && site.piece != old.piece) {
            free_piece(site.piece);
        }
        return {Code::no_near_memory, pointer(site.target)};
    }
    return {};
}

// Changes

struct Item {
    enum class Kind { install, remove, enable, disable };

    Kind kind = Kind::install;
    std::atomic<Record*>* owner = nullptr;
    Record* record = nullptr;
    void* target = nullptr;
    void* replacement = nullptr;
    Options options;

    // Filled while the item is prepared.
    bool prepared = false;
    bool changes_code = false;
    bool written = false;
    bool piece_used = false;
    Site old_site;
    void* old_original = nullptr;

    bool switches_on() const noexcept { return kind == Kind::install || kind == Kind::enable; }
};

Error prepare(Item& item) noexcept {
    if (item.owner != nullptr) {
        item.record = item.owner->load();
    }
    if (item.kind == Item::Kind::install) {
        if (item.record != nullptr && item.record->installed.load()) {
            return {Code::already_hooked, pointer(item.record->site.target), "this object has a hook already"};
        }
        if (item.record == nullptr) {
            item.record = new (std::nothrow) Record;
            if (item.record == nullptr) {
                return {Code::out_of_memory, item.target};
            }
            // From now on the object keeps the record, even if there is an error.
            if (item.owner != nullptr) {
                item.record->owned = true;
                item.owner->store(item.record);
            }
        }
        Record& record = *item.record;
        item.old_site = record.site;
        item.old_original = record.original.load();
        Site site;
        if (Error error = prepare_site(site, item.target, item.replacement, item.options, item.old_site)) {
            if (item.owner == nullptr) {
                delete item.record;
            }
            return error;
        }
        record.site = site;
        record.released = false;
        // The replacement can run as soon as the function is changed, so it must find the original.
        record.original.store(site.has_original ? site.piece + relay_size : nullptr);
        record.installed.store(true);
        link(record);
        item.changes_code = true;
        item.prepared = true;
        return {};
    }

    if (item.record == nullptr || !item.record->installed.load() || item.record->leaving) {
        return {Code::not_hooked, item.record == nullptr ? nullptr : pointer(item.record->site.target)};
    }
    Record& record = *item.record;
    const bool enabled = record.enabled.load();
    item.prepared = true;
    record.leaving = item.kind == Item::Kind::remove;
    item.changes_code = item.kind == Item::Kind::enable ? !enabled : enabled;
    if (!item.changes_code && (item.kind != Item::Kind::remove || condition_of(record) != Condition::gone)) {
        return {};
    }
    const Condition condition = condition_of(record);
    if (condition == Condition::expected) {
        return {};
    }
    item.prepared = false;
    record.leaving = false;
    const Error error = condition_error(record, condition);
    if (condition == Condition::gone || condition == Condition::restored) {
        forget(record);
    }
    return error;
}

void take_back(Item& item) noexcept {
    if (!item.prepared) {
        return;
    }
    Record& record = *item.record;
    if (item.kind != Item::Kind::install) {
        record.leaving = false;
        return;
    }
    unlink(record);
    record.installed.store(false);
    if (record.site.piece != item.old_site.piece) {
        if (item.piece_used) {
            dispose_piece(record.site.piece);
        } else {
            free_piece(record.site.piece);
        }
    }
    record.site = item.old_site;
    record.original.store(item.old_original);
    if (item.owner == nullptr) {
        delete &record;
    }
}

void finish(Item& item) noexcept {
    Record& record = *item.record;
    switch (item.kind) {
    case Item::Kind::install:
        record.enabled.store(true);
        if (item.old_site.piece != record.site.piece) {
            dispose_piece(item.old_site.piece);
        }
        break;
    case Item::Kind::remove:
        record.leaving = false;
        forget(record);
        break;
    case Item::Kind::enable:
        record.enabled.store(true);
        break;
    case Item::Kind::disable:
        record.enabled.store(false);
        break;
    }
}

// Where a thread has to continue after the change: the same position, another one, or nowhere.
bool new_position(const Item& item, std::uintptr_t position, std::uintptr_t& result) noexcept {
    const Site& site = item.record->site;
    if (item.switches_on()) {
        if (position <= site.target || position >= site.target + jump_size) {
            return true;
        }
        for (std::size_t i = 0; i < site.beginning.count && site.has_original; ++i) {
            if (site.target + site.beginning.offsets[i] == position) {
                result = site.piece_address() + relay_size + site.moved.offsets[i];
                return true;
            }
        }
        return false;
    }
    if (position == site.piece_address()) {
        result = site.target;
    }
    return true;
}

bool same_bytes(std::uintptr_t address, const std::uint8_t* bytes) noexcept {
    const auto* code = static_cast<const volatile std::uint8_t*>(pointer(address));
    for (std::size_t i = 0; i < jump_size; ++i) {
        if (code[i] != bytes[i]) {
            return false;
        }
    }
    return true;
}

enum class Outcome { done, busy, failed };

// Moves the threads out of the way and changes the code. If one part fails, the others are taken back.
// Runs while the other threads are stopped: no memory is allocated, and nothing is called that could be hooked.
Outcome change_code(Item* items, std::size_t count, OtherThreads& threads, Code& code, unsigned long& system_error,
                    std::uintptr_t& address) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        const Site& site = items[i].record->site;
        if (items[i].changes_code && !same_bytes(site.target, items[i].switches_on() ? site.before : site.after)) {
            code = Code::changed_by_others;
            address = site.target;
            return Outcome::failed;
        }
    }
    for (std::size_t t = 0; t < threads.count(); ++t) {
        std::uintptr_t result = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (items[i].changes_code && !new_position(items[i], threads.position(t), result)) {
                return Outcome::busy;
            }
        }
    }
    // Until the jumps are written, every step can be the last one: a moved thread has the same
    // instructions in front of it as before.
    code = Code::protection;
    for (std::size_t i = 0; i < count; ++i) {
        if (items[i].kind == Item::Kind::install) {
            address = items[i].record->site.target;
            system_error = write_piece(items[i].record->site);
            if (system_error != 0) {
                return Outcome::failed;
            }
        }
    }
    for (std::size_t t = 0; t < threads.count(); ++t) {
        const std::uintptr_t position = threads.position(t);
        std::uintptr_t result = position;
        for (std::size_t i = 0; i < count; ++i) {
            if (items[i].changes_code) {
                new_position(items[i], position, result);
            }
        }
        if (result != position) {
            for (std::size_t i = 0; i < count; ++i) {
                items[i].piece_used = true;
            }
            if (!threads.set_position(t, result)) {
                code = Code::threads_not_stopped;
                return Outcome::busy;
            }
        }
    }
    for (std::size_t i = 0; i < count && system_error == 0; ++i) {
        Item& item = items[i];
        if (item.changes_code) {
            const Site& site = item.record->site;
            system_error = write_code(site.target, item.switches_on() ? site.after : site.before, jump_size);
            item.written = system_error == 0;
            item.piece_used = true;
            address = site.target;
        }
    }
    if (system_error == 0) {
        return Outcome::done;
    }
    for (std::size_t i = count; i > 0; --i) {
        const Item& item = items[i - 1];
        if (item.written) {
            const Site& site = item.record->site;
            write_code(site.target, item.switches_on() ? site.before : site.after, jump_size);
        }
    }
    return Outcome::failed;
}

// Does all items or none. The caller has the lock.
Error run(Item* items, std::size_t count) noexcept {
    Error error;
    bool changes_code = false;
    std::size_t prepared = 0;
    for (; prepared < count && !error; ++prepared) {
        error = prepare(items[prepared]);
        changes_code = changes_code || items[prepared].changes_code;
    }
    if (!error && changes_code) {
        Outcome outcome = Outcome::busy;
        Code code = Code::threads_not_stopped;
        unsigned long system_error = 0;
        std::uintptr_t address = items[0].record->site.target;
        for (int attempt = 0; attempt < 200 && outcome == Outcome::busy; ++attempt) {
            if (attempt > 0) {
                sleep_shortly();
            }
            const ProcessLock process;
            OtherThreads threads;
            if (!threads.stop()) {
                break;
            }
            outcome = change_code(items, count, threads, code, system_error, address);
        }
        if (outcome != Outcome::done) {
            error = Error(code, pointer(address), nullptr, system_error);
        }
    }
    if (error) {
        for (; prepared > 0; --prepared) {
            take_back(items[prepared - 1]);
        }
        return error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        finish(items[i]);
    }
    return {};
}

Error run_one(Item::Kind kind, std::atomic<Record*>& owner) noexcept {
    const Lock lock;
    Item item;
    item.kind = kind;
    item.owner = &owner;
    return run(&item, 1);
}

// The hook object goes away.
void give_up(std::atomic<Record*>& owner) noexcept {
    Record* record = owner.load();
    if (record == nullptr) {
        return;
    }
    const Lock lock;
    if (record->installed.load() && !record->released) {
        Item item;
        item.kind = Item::Kind::remove;
        item.record = record;
        static_cast<void>(run(&item, 1));
    }
    if (record->installed.load()) {
        // The hook stays, because it was released or cannot be removed now. A global object keeps the
        // pointer, so that its replacement can go on using original().
        record->owned = false;
        return;
    }
    owner.store(nullptr);
    dispose_piece(record->site.piece);
    delete record;
}

}  // namespace

}  // namespace detail

using detail::Item;
using detail::Lock;
using detail::Record;

// Errors

namespace {

const char* text_of(Code code) noexcept {
    switch (code) {
    case Code::none:
        return "no error";
    case Code::null_address:
        return "the address is a null pointer";
    case Code::same_address:
        return "the function and its replacement are the same";
    case Code::already_hooked:
        return "the function is hooked already";
    case Code::not_hooked:
        return "there is no hook";
    case Code::not_accessible:
        return "there is no executable code that can be read";
    case Code::protection:
        return "the system does not permit to change the code";
    case Code::too_short:
        return "the function is too short for a jump of 5 bytes";
    case Code::cannot_move:
        return "the first instructions cannot be moved";
    case Code::no_near_memory:
        return "there is no free memory near the function";
    case Code::out_of_memory:
        return "out of memory";
    case Code::name_not_found:
        return "the module is not loaded or has no function of this name";
    case Code::changed_by_others:
        return "somebody else has changed the function";
    case Code::module_gone:
        return "the module with the function has been unloaded";
    case Code::threads_not_stopped:
        return "another thread could not be stopped at a safe place";
    case Code::needed_by_library:
        return "the library itself needs this function";
    case Code::not_supported:
        return "the system lacks something that the library needs";
    }
    return "unknown error";
}

}  // namespace

Error::Error(Code code, const void* address, const char* detail, unsigned long system_code, const std::uint8_t* bytes,
             std::size_t count) noexcept
    : code_(code), system_code_(system_code), address_(address) {
    std::size_t size = 0;
    const auto add = [&](const char* text) {
        while (*text != '\0' && size + 1 < sizeof text_) {
            text_[size++] = *text++;
        }
        text_[size] = '\0';
    };
    char number[48];
    add(detail != nullptr ? detail : text_of(code));
    if (address != nullptr) {
        std::snprintf(number, sizeof number, " (0x%llx", static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(address)));
        add(number);
        for (std::size_t i = 0; i < count; ++i) {
            std::snprintf(number, sizeof number, "%s%02x", i == 0 ? ": " : " ", static_cast<unsigned>(bytes[i]));
            add(number);
        }
        add(")");
    }
    if (system_code != 0) {
        std::snprintf(number, sizeof number, ", system error %lu", system_code);
        add(number);
    }
}

// Hooks

UntypedHook::~UntypedHook() { detail::give_up(record_); }

UntypedHook& UntypedHook::operator=(UntypedHook&& other) noexcept {
    if (this != &other) {
        detail::give_up(record_);
        record_.store(other.record_.exchange(nullptr));
    }
    return *this;
}

Error UntypedHook::install(void* target, void* replacement, const Options& options) noexcept {
    const Lock lock;
    Item item;
    item.owner = &record_;
    item.target = target;
    item.replacement = replacement;
    item.options = options;
    return detail::run(&item, 1);
}

Error UntypedHook::install(const char* module, const char* name, void* replacement, const Options& options) noexcept {
    void* target = nullptr;
    if (name == nullptr) {
        return {Code::null_address, nullptr, "the name of the function is a null pointer"};
    }
    if (const Code code = detail::find_symbol(module, name, target); code != Code::none) {
        return {code, nullptr};
    }
    return install(target, replacement, options);
}

Error UntypedHook::remove() noexcept { return detail::run_one(Item::Kind::remove, record_); }
Error UntypedHook::disable() noexcept { return detail::run_one(Item::Kind::disable, record_); }
Error UntypedHook::enable() noexcept { return detail::run_one(Item::Kind::enable, record_); }

void UntypedHook::release() noexcept {
    const Lock lock;
    if (Record* record = record_.load(); record != nullptr && record->installed.load()) {
        record->released = true;
    }
}

bool UntypedHook::installed() const noexcept {
    const Record* record = record_.load();
    return record != nullptr && record->installed.load();
}

bool UntypedHook::enabled() const noexcept {
    const Record* record = record_.load();
    return record != nullptr && record->enabled.load();
}

void* UntypedHook::original() const noexcept {
    const Record* record = record_.load();
    return record != nullptr ? record->original.load() : nullptr;
}

// Several hooks

struct Transaction::Plan {
    std::vector<Item> items;
};

Transaction::Transaction() noexcept = default;
Transaction::~Transaction() = default;

bool Transaction::prepare() noexcept {
    if (plan_ == nullptr) {
        plan_.reset(new (std::nothrow) Plan);
    }
    if (plan_ != nullptr) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
        try {
            plan_->items.emplace_back();
            return true;
        } catch (const std::bad_alloc&) {
        }
#else
        plan_->items.emplace_back();
        return true;
#endif
    }
    out_of_memory_ = true;
    return false;
}

void Transaction::install(UntypedHook& hook, void* target, void* replacement, const Options& options) noexcept {
    if (prepare()) {
        Item& item = plan_->items.back();
        item.owner = &hook.record_;
        item.target = target;
        item.replacement = replacement;
        item.options = options;
    }
}

void Transaction::remove(UntypedHook& hook) noexcept {
    if (prepare()) {
        Item& item = plan_->items.back();
        item.kind = Item::Kind::remove;
        item.owner = &hook.record_;
    }
}

Error Transaction::commit() noexcept {
    const std::unique_ptr<Plan> plan = std::move(plan_);
    if (out_of_memory_) {
        out_of_memory_ = false;
        return {Code::out_of_memory, nullptr};
    }
    if (plan == nullptr || plan->items.empty()) {
        return {};
    }
    const Lock lock;
    return detail::run(plan->items.data(), plan->items.size());
}

Error remove_all() noexcept {
    const Lock lock;
    Error first;
    for (Record* record = detail::first_record; record != nullptr;) {
        Record* next = record->next;
        Item item;
        item.kind = Item::Kind::remove;
        item.record = record;
        if (const Error error = detail::run(&item, 1); error && !first) {
            first = error;
        }
        record = next;
    }
    return first;
}

std::size_t count() noexcept {
    const Lock lock;
    std::size_t result = 0;
    for (const Record* record = detail::first_record; record != nullptr; record = record->next) {
        ++result;
    }
    return result;
}

bool CallCounter::wait_until_unused(std::chrono::milliseconds limit) const noexcept {
    const auto begin = std::chrono::steady_clock::now();
    const std::uint64_t module = detail::module_of_variable(reinterpret_cast<std::uintptr_t>(this));
    for (;;) {
        bool used = active() != 0;
        if (!used) {
            // A thread can be in the replacement before the first or behind the last line of it.
            const Lock lock;
            const detail::ProcessLock process;
            detail::OtherThreads threads;
            used = !threads.stop() || active() != 0;
            for (std::size_t i = 0; i < threads.count() && module != 0 && !used; ++i) {
                detail::Region region;
                used = detail::query(threads.position(i), region) && region.module == module;
            }
        }
        if (!used) {
            return true;
        }
        if (std::chrono::steady_clock::now() - begin >= limit) {
            return false;
        }
        detail::sleep_shortly();
    }
}

std::string describe(const void* function) noexcept {
    std::string result;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
#endif
        char line[128];
        auto address = reinterpret_cast<std::uintptr_t>(function);
        Error error;
        detail::Region region;
        if (function == nullptr) {
            error = Error(Code::null_address, nullptr);
        } else if (!detail::is_code(address, region)) {
            error = Error(Code::not_accessible, function);
        } else {
            error = detail::follow_jumps(address, region);
        }
        if (error) {
            return std::string("cannot be hooked: ") + error.message() + "\n";
        }
        std::vector<std::uint8_t> copy(sizeof detail::code_copy);
        const std::uint8_t* code = copy.data();
        const std::size_t available = detail::copy_code(address, region, copy.data(), copy.size());
        const detail::Beginning beginning = detail::examine(code, available, address, detail::native_mode, true);
        if (address != reinterpret_cast<std::uintptr_t>(function)) {
            std::snprintf(line, sizeof line, "0x%llx is a jump to\n",
                          static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(function)));
            result += line;
        }
        std::snprintf(line, sizeof line, "0x%llx:\n", static_cast<unsigned long long>(address));
        result += line;
        std::size_t position = 0;
        for (int i = 0; i < 8; ++i) {
            const detail::Instruction instruction = detail::decode(code + position, available - position, detail::native_mode);
            if (instruction.length == 0) {
                result += "  ?   not known\n";
                break;
            }
            std::snprintf(line, sizeof line, "  %-3u", static_cast<unsigned>(instruction.length));
            result += line;
            for (std::size_t j = 0; j < instruction.length; ++j) {
                std::snprintf(line, sizeof line, " %02x", static_cast<unsigned>(code[position + j]));
                result += line;
            }
            result += '\n';
            position += instruction.length;
            if (instruction.flow == detail::Flow::end || instruction.flow == detail::Flow::jump ||
                instruction.flow == detail::Flow::jump_indirect) {
                break;
            }
        }
        if (beginning.obstacle != detail::Obstacle::none) {
            result += std::string("cannot be hooked: ") + detail::obstacle_error(beginning, address, code, available).message() + "\n";
        } else {
            std::snprintf(line, sizeof line, "can be hooked: the first %u bytes are moved\n", static_cast<unsigned>(beginning.size));
            result += line;
        }
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    } catch (const std::bad_alloc&) {
        result.clear();
    }
#endif
    return result;
}

}  // namespace hook

namespace HookLib {

bool InstallHook(void* targetFunction, void* hookAddress, HookType type) {
    if (type != JMP_LONG) {
        return false;
    }
    const hook::Lock lock;
    hook::Item item;
    item.target = targetFunction;
    item.replacement = hookAddress;
    item.options.original = false;
    return !hook::detail::run(&item, 1);
}

bool RemoveHook(void* targetFunction) {
    const hook::Lock lock;
    const auto address = reinterpret_cast<std::uintptr_t>(targetFunction);
    for (hook::Record* record = hook::detail::first_record; record != nullptr; record = record->next) {
        if (!record->owned && (record->site.requested == address || record->site.target == address)) {
            hook::Item item;
            item.kind = hook::Item::Kind::remove;
            item.record = record;
            return !hook::detail::run(&item, 1);
        }
    }
    return false;
}

}  // namespace HookLib
