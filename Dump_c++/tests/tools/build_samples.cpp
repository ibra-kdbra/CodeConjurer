// Makes the files that the tests read, with the compilers that the machine has:
//
//   build_samples SOURCES RESULT GCC CLANG STRIP OBJCOPY AR LLD
//
// SOURCES is the folder tests/samples, RESULT the folder for the files; the rest are programs, `-` for one that is not
// installed. RESULT/manifest.txt lists what was made and what could not be made and why. A tool that is missing is no
// error; the tests that need it are skipped and tell the reason.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

struct Tools {
    std::string gcc, clang, strip, objcopy, ar, lld;
};

class Maker {
public:
    Maker(fs::path sources, fs::path result, Tools tools)
        : sources_(std::move(sources)), result_(std::move(result)), tools_(std::move(tools)), manifest_(result_ / "manifest.new") {}

    void everything() {
        for (const std::string compiler : {"gcc", "clang"}) {
            for (const std::string source : {"fleet", "shapes", "virtuals"}) usual_kinds(source, compiler);
            plugin(compiler);
            compile("letters", compiler, "object", "-O2 -c");
            compile("letters", compiler, "shared", "-O2 -fPIC -shared");
            compile("version_old", compiler, "shared", "-O1 -fPIC -shared");
            compile("version_new", compiler, "shared", "-O1 -fPIC -shared");
            compile("modern", compiler, "object", "-std=c++20 -O1 -c");
            offsets(compiler);
        }
        compile("folded", "gcc", "shared", "-O2 -fPIC -shared");
        compile("folded", "gcc", "symbolic", "-O2 -fPIC -shared -Wl,-Bsymbolic");
        compile("fleet", "gcc", "static", "-O2 -static -DWITH_MAIN");
        compile("fleet", "gcc", "lto-object", "-O2 -flto -fno-fat-lto-objects -c");
        compile("fleet", "gcc", "lto-shared", "-O2 -flto -fPIC -shared");
        compile("fleet", "clang", "relative-object", "-O2 -fPIC -fexperimental-relative-c++-abi-vtables -c");
        compile("fleet", "clang", "relative-shared", "-O2 -fPIC -fexperimental-relative-c++-abi-vtables -shared");
        dumps();
        archives();
        many_sections();
        for (const std::string source : {"fleet", "shapes"}) other_machines(source);
    }

    /// Returns false if the list could not be written.
    bool finish() {
        manifest_.close();
        if (!manifest_) return false;
        fs::rename(result_ / "manifest.new", result_ / "manifest.txt");
        return true;
    }

private:
    static std::string quoted(const std::string& argument) {
        std::string text = "'";
        for (const char c : argument) text += c == '\'' ? std::string("'\\''") : std::string(1, c);
        return text + "'";
    }
    static std::string quoted(const fs::path& path) { return quoted(path.string()); }

    const std::string& compiler_path(const std::string& compiler) const { return compiler == "gcc" ? tools_.gcc : tools_.clang; }
    static bool is_missing(const std::string& tool) { return tool.empty() || tool == "-"; }
    fs::path output(const std::string& source, const std::string& compiler, const std::string& kind) const {
        return result_ / (source + "." + compiler + "." + kind);
    }

    void made(const std::string& source, const std::string& compiler, const std::string& kind) {
        manifest_ << "made\t" << source << '\t' << compiler << '\t' << kind << '\t' << output(source, compiler, kind).filename().string()
                  << '\n';
    }
    void missing(const std::string& source, const std::string& compiler, const std::string& kind, const std::string& reason) {
        manifest_ << "missing\t" << source << '\t' << compiler << '\t' << kind << '\t' << reason << '\n';
    }

    static bool is_elf(const fs::path& path) {
        std::ifstream file(path, std::ios::binary);
        char start[4] = {};
        file.read(start, 4);
        return std::string(start, 4) == "\x7f" "ELF";
    }

    /// Runs a command of the shell. Returns the first line it wrote if it failed, otherwise an empty text.
    std::string run(const std::string& command) {
        const fs::path log = result_ / "log.txt";
        if (std::system((command + " >" + quoted(log) + " 2>&1").c_str()) == 0) return {};
        std::ifstream file(log);
        std::string line;
        std::getline(file, line);
        for (char& c : line) c = c == '\t' ? ' ' : c;
        return line.empty() ? "the command failed without a message" : line;
    }

    /// `extra` stands behind the source, where libraries belong.
    bool compile(const std::string& source, const std::string& compiler, const std::string& kind, const std::string& options,
                 const std::string& extra = "") {
        const std::string& program = compiler_path(compiler);
        if (is_missing(program)) return missing(source, compiler, kind, compiler + " is not installed"), false;
        const fs::path file = output(source, compiler, kind);
        const std::string problem =
            run(quoted(program) + " -w " + options + " " + quoted(sources_ / (source + ".cpp")) + " " + extra + " -o " + quoted(file));
        if (!problem.empty()) return missing(source, compiler, kind, problem), false;
        if (!is_elf(file)) return missing(source, compiler, kind, compiler + " does not write ELF files here"), false;
        made(source, compiler, kind);
        return true;
    }

    void usual_kinds(const std::string& source, const std::string& compiler) {
        compile(source, compiler, "object", "-O2 -fPIC -c");
        compile(source, compiler, "object-O0", "-O0 -c");
        compile(source, compiler, "object-sections", "-O2 -ffunction-sections -fdata-sections -c");
        compile(source, compiler, "object-m32", "-m32 -O2 -c");
        const bool shared = compile(source, compiler, "shared", "-O2 -fPIC -shared");
        compile(source, compiler, "shared-O0", "-O0 -fPIC -shared");
        compile(source, compiler, "shared-sections", "-O2 -fPIC -shared -ffunction-sections -Wl,--gc-sections");
        compile(source, compiler, "shared-packed", "-O2 -fPIC -shared -Wl,-Bsymbolic -Wl,-z,pack-relative-relocs");
        compile(source, compiler, "pie", "-O2 -fPIE -pie -DWITH_MAIN");
        compile(source, compiler, "pie-O0", "-O0 -fPIE -pie -DWITH_MAIN");
        compile(source, compiler, "pie-packed", "-O2 -fPIE -pie -DWITH_MAIN -Wl,-z,pack-relative-relocs");
        compile(source, compiler, "fixed", "-O2 -fno-pic -no-pie -DWITH_MAIN");
        compile(source, compiler, "fixed-O0", "-O0 -fno-pic -no-pie -DWITH_MAIN");
        compile(source, compiler, "no-type-information", "-O2 -fPIC -shared -fno-rtti");
        derive(source, compiler, "stripped", shared, tools_.strip, "", "strip");
        derive(source, compiler, "debug-only", shared, tools_.objcopy, "--only-keep-debug", "objcopy");
    }

    /// Makes a file from the shared library with a tool.
    void derive(const std::string& source, const std::string& compiler, const std::string& kind, bool has_library,
                const std::string& tool, const std::string& options, const std::string& name) {
        if (is_missing(tool)) return missing(source, compiler, kind, name + " is not installed");
        if (!has_library) return missing(source, compiler, kind, "there is no shared library to start from");
        const fs::path from = output(source, compiler, "shared"), to = output(source, compiler, kind);
        const std::string files = name == "strip" ? quoted(from) + " -o " + quoted(to) : quoted(from) + " " + quoted(to);
        const std::string problem = run(quoted(tool) + " " + options + " " + files);
        if (!problem.empty()) return missing(source, compiler, kind, problem);
        made(source, compiler, kind);
    }

    void plugin(const std::string& compiler) {
        compile("plugin_base", compiler, "shared", "-O1 -fPIC -shared");
        const std::string library = quoted(output("plugin_base", compiler, "shared"));
        compile("plugin", compiler, "object", "-O1 -fPIC -c");
        compile("plugin", compiler, "shared", "-O1 -fPIC -shared", library);
        compile("plugin", compiler, "pie", "-O1 -fPIE -pie -DWITH_MAIN", library);
        compile("plugin", compiler, "fixed", "-O1 -fno-pic -no-pie -DWITH_MAIN", library);
    }

    /// A program that is run by the tests.
    void offsets(const std::string& compiler) {
        compile("offsets", compiler, "program", "-O0", quoted(sources_ / "shapes.cpp"));
    }

    /// What the compilers themselves say about the tables.
    void dumps() {
        for (const std::string source : {"fleet", "shapes", "virtuals"}) {
            for (const std::string compiler : {"gcc", "clang"}) {
                const std::string& program = compiler_path(compiler);
                if (is_missing(program)) {
                    missing(source, compiler, "dump", compiler + " is not installed");
                    continue;
                }
                const fs::path file = output(source, compiler, "dump");
                const std::string text = quoted(sources_ / (source + ".cpp"));
                const std::string command =
                    compiler == "gcc" ? quoted(program) + " -w -c -fdump-lang-class=" + quoted(file) + " " + text + " -o /dev/null"
                                      : "{ " + quoted(program) + " -w -c -Xclang -fdump-vtable-layouts " + text + " -o /dev/null >" + quoted(file) + "; }";
                const std::string problem = run(command);
                if (!problem.empty() || !fs::exists(file) || fs::file_size(file) == 0) {
                    missing(source, compiler, "dump", problem.empty() ? "the compiler wrote nothing" : problem);
                } else {
                    made(source, compiler, "dump");
                }
            }
        }
    }

    void archives() {
        const fs::path fleet = output("fleet", "gcc", "object"), shapes = output("shapes", "gcc", "object"),
                       letters = output("letters", "gcc", "object");
        for (const std::string kind : {"archive", "thin-archive"}) {
            const fs::path file = output("library", "gcc", kind);
            std::error_code ignored;
            fs::remove(file, ignored);
            const std::string problem =
                is_missing(tools_.ar)
                    ? "ar is not installed"
                    : run(quoted(tools_.ar) + (kind == "archive" ? " rcs " : " rcsT ") + quoted(file) + " " + quoted(letters) + " " +
                          quoted(fleet) + " " + quoted(shapes));
            if (problem.empty()) {
                made("library", "gcc", kind);
            } else {
                missing("library", "gcc", kind, problem);
            }
        }
    }

    /// More sections than the 16 bits of a symbol can count.
    void many_sections() {
        if (is_missing(tools_.gcc)) return missing("many", "gcc", "object", "gcc is not installed");
        const fs::path source = result_ / "many.s", file = output("many", "gcc", "object");
        {
            std::ofstream text(source);
            for (int i = 0; i < 66000; ++i) {
                text << ".section .text.f" << i << ",\"ax\"\n.globl _Z1fILi" << i << "EEvv\n.type _Z1fILi" << i << "EEvv,%function\n_Z1fILi"
                     << i << "EEvv: .byte 1\n.size _Z1fILi" << i << "EEvv,1\n";
            }
            text << ".section .data.last,\"aw\"\n.globl _ZTV4Last\n.type _ZTV4Last,%object\n.size _ZTV4Last,24\n"
                    "_ZTV4Last: .quad 0, 0, _ZN4Last3runEv\n"
                    ".section .text.last,\"ax\"\n.globl _ZN4Last3runEv\n.type _ZN4Last3runEv,%function\n_ZN4Last3runEv: .byte 1\n"
                    ".size _ZN4Last3runEv,1\n";
        }
        const std::string problem = run(quoted(tools_.gcc) + " -c " + quoted(source) + " -o " + quoted(file));
        if (problem.empty() && is_elf(file)) {
            made("many", "gcc", "object");
        } else {
            missing("many", "gcc", "object", problem.empty() ? "gcc does not write ELF files here" : problem);
        }
    }

    /// Clang can write object files for machines that are not at hand, and lld can link them if nothing is missing.
    void other_machines(const std::string& source) {
        const struct {
            const char *kind, *target;
            bool can_link;
        } machines[] = {
            {"x86", "i386-linux-gnu", true},          {"x32", "x86_64-linux-gnux32", false},
            {"aarch64", "aarch64-linux-gnu", true},   {"aarch64-big", "aarch64_be-linux-gnu", true},
            {"arm", "armv7-linux-gnueabihf", true},   {"thumb", "thumbv7-linux-gnueabihf", true},
            {"riscv64", "riscv64-linux-gnu", true},   {"ppc64le", "powerpc64le-linux-gnu", true},
            {"mips64", "mips64el-linux-gnuabi64", false}, {"s390x", "s390x-linux-gnu", false},
        };
        for (const auto& machine : machines) {
            const std::string name = machine.kind;
            const bool compiled = compile(source, "clang", "object-" + name, "-O1 -fPIC -c --target=" + std::string(machine.target));
            if (!machine.can_link) continue;
            const std::string kind = "shared-" + name;
            if (!compiled || is_missing(tools_.lld)) {
                missing(source, "clang", kind, compiled ? "ld.lld is not installed" : "there is no object file to start from");
                continue;
            }
            const std::string problem = run(quoted(tools_.lld) + " -shared " + quoted(output(source, "clang", "object-" + name)) + " -o " +
                                            quoted(output(source, "clang", kind)));
            if (problem.empty()) {
                made(source, "clang", kind);
            } else {
                missing(source, "clang", kind, problem);
            }
        }
    }

    fs::path sources_, result_;
    Tools tools_;
    std::ofstream manifest_;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 9) {
        std::cerr << "usage: build_samples SOURCES RESULT GCC CLANG STRIP OBJCOPY AR LLD\n";
        return 2;
    }
    try {
        const fs::path result = fs::absolute(argv[2]);
        fs::create_directories(result);
        Maker maker(fs::absolute(argv[1]), result, Tools{argv[3], argv[4], argv[5], argv[6], argv[7], argv[8]});
        maker.everything();
        if (!maker.finish()) throw std::runtime_error("the list of samples cannot be written");
    } catch (const std::exception& error) {
        std::cerr << "build_samples: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
