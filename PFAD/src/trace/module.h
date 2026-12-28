// The ELF files that are loaded into a process.
#pragma once

#include "dwarf/frame_table.h"
#include "dwarf/program.h"
#include "trace/process_memory.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <sys/types.h>
#include <unordered_set>
#include <vector>

namespace calltrace {

using FunctionFilter = std::function<bool(const Function&)>;
using FunctionGroup = std::vector<const Function*>;

struct FileIdentity {
    std::uint64_t device = 0;
    std::uint64_t inode = 0;
    bool operator==(const FileIdentity& other) const { return device == other.device && inode == other.inode; }
    bool operator<(const FileIdentity& other) const {
        return device != other.device ? device < other.device : inode < other.inode;
    }
};

// One file with everything that is known about it.
class Module {
public:
    explicit Module(std::shared_ptr<ElfFile> file) : file_(std::move(file)) {}

    ElfFile& elf() { return *file_; }
    const std::shared_ptr<ElfFile>& elfPointer() const { return file_; }
    FrameTable& frames();
    // The functions to be observed, grouped by address. Empty for modules without debug information.
    const std::map<std::uint64_t, FunctionGroup>& selected() const { return selected_; }
    Program* program() { return program_.get(); }

    void setProgram(std::unique_ptr<Program> program, const FunctionFilter& filter);

    // Addresses of the functions of the C library that change the treatment of signals. Empty if this is another file.
    const std::vector<std::uint64_t>& signalFunctions();

private:
    std::shared_ptr<ElfFile> file_;
    std::unique_ptr<FrameTable> frames_;
    std::unique_ptr<Program> program_;
    std::map<std::uint64_t, FunctionGroup> selected_;
    std::optional<std::vector<std::uint64_t>> signalFunctions_;
};

struct Mapping {
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    std::uint64_t offset = 0;
    bool isCode = false;
    FileIdentity file;
    std::string path;
};

std::vector<Mapping> readMappings(pid_t pid);
FileIdentity identityOf(const std::string& path);

struct LoadedModule {
    std::shared_ptr<Module> module;
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    std::uint64_t bias = 0;
    FileIdentity file;
};

// Opens every file only once, however many processes use it.
class ModuleCache {
public:
    void add(const FileIdentity& identity, std::shared_ptr<Module> module) { modules_[identity] = std::move(module); }
    // The loaded code of a process.
    std::vector<LoadedModule> loadedIn(pid_t pid, const MemoryFile& memory);

private:
    std::shared_ptr<Module> open(pid_t pid, const Mapping& mapping, const MemoryFile& memory);
    std::map<FileIdentity, std::shared_ptr<Module>> modules_;
    std::shared_ptr<Module> kernelCode_;
};

}  // namespace calltrace
