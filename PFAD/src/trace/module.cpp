#include "trace/module.h"

#include <cinttypes>
#include <cstdio>
#include <elf.h>
#include <fstream>
#include <set>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <system_error>

namespace calltrace {

FrameTable& Module::frames() {
    if (!frames_) frames_ = std::make_unique<FrameTable>(*file_);
    return *frames_;
}

void Module::setProgram(std::unique_ptr<Program> program, const FunctionFilter& filter) {
    program_ = std::move(program);
    selected_.clear();
    for (const Function& function : program_->functions())
        if (filter(function)) selected_[function.entry].push_back(&function);
}

const std::vector<std::uint64_t>& Module::signalFunctions() {
    if (!signalFunctions_) {
        std::set<std::uint64_t> found;
        if (file_->symbolAddress("sigaction") && file_->symbolAddress("raise"))
            for (const char* name : {"sigaction", "signal", "sysv_signal", "sigset", "sigignore", "sigprocmask",
                                     "pthread_sigmask", "sigblock", "sigsetmask", "sighold", "sigrelse"})
                if (const auto address = file_->symbolAddress(name)) found.insert(*address);
        signalFunctions_.emplace(found.begin(), found.end());
    }
    return *signalFunctions_;
}

std::vector<Mapping> readMappings(pid_t pid) {
    std::vector<Mapping> out;
    std::ifstream file("/proc/" + std::to_string(pid) + "/maps");
    std::string line;
    while (std::getline(file, line)) {
        Mapping mapping;
        unsigned major = 0;
        unsigned minor = 0;
        char rights[8] = {};
        int nameAt = 0;
        if (std::sscanf(line.c_str(), "%" SCNx64 "-%" SCNx64 " %7s %" SCNx64 " %x:%x %" SCNu64 " %n", &mapping.low,
                        &mapping.high, rights, &mapping.offset, &major, &minor, &mapping.file.inode, &nameAt) < 7)
            continue;
        mapping.isCode = rights[2] == 'x';
        mapping.file.device = makedev(major, minor);
        if (nameAt > 0 && static_cast<std::size_t>(nameAt) < line.size())
            mapping.path = line.substr(static_cast<std::size_t>(nameAt));
        out.push_back(std::move(mapping));
    }
    return out;
}

FileIdentity identityOf(const std::string& path) {
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) return {};
    return {info.st_dev, info.st_ino};
}

std::shared_ptr<Module> ModuleCache::open(pid_t pid, const Mapping& mapping, const MemoryFile& memory) {
    try {
        if (mapping.path == "[vdso]") {
            if (!kernelCode_) {
                std::vector<std::uint8_t> bytes(static_cast<std::size_t>(mapping.high - mapping.low));
                if (memory.read(mapping.low, bytes.data(), bytes.size()) != bytes.size()) return nullptr;
                kernelCode_ = std::make_shared<Module>(ElfFile::fromBytes(std::move(bytes), mapping.path));
            }
            return kernelCode_;
        }
        if (mapping.file.inode == 0) return nullptr;
        const auto known = modules_.find(mapping.file);
        if (known != modules_.end()) return known->second;
        auto& slot = modules_[mapping.file];
        // The process can see other files under this name, for example in a container.
        slot = std::make_shared<Module>(
            ElfFile::open("/proc/" + std::to_string(pid) + "/root" + mapping.path));
        return slot;
    } catch (const std::system_error&) {
        return nullptr;
    } catch (const FormatError&) {
        return nullptr;
    }
}

std::vector<LoadedModule> ModuleCache::loadedIn(pid_t pid, const MemoryFile& memory) {
    std::vector<LoadedModule> out;
    for (const Mapping& mapping : readMappings(pid)) {
        if (!mapping.isCode) continue;
        const auto module = open(pid, mapping, memory);
        if (!module) continue;
        LoadedModule loaded{module, mapping.low, mapping.high, 0, mapping.file};
        bool found = false;
        for (const ElfSegment& segment : module->elf().segments()) {
            if (segment.type != PT_LOAD || !(segment.flags & PF_X)) continue;
            const std::uint64_t start = segment.offset & ~std::uint64_t{4095};
            if (mapping.offset < start || mapping.offset >= segment.offset + segment.fileSize) continue;
            loaded.bias = mapping.low - (mapping.offset - segment.offset) - segment.address;
            found = true;
            break;
        }
        if (found) out.push_back(std::move(loaded));
    }
    return out;
}

}  // namespace calltrace
