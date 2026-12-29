#include "app/git.hpp"

#include <unistd.h>

#include <string_view>

#include "app/process.hpp"
#include "core/errors.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

bool begins_with(std::string_view text, std::string_view beginning) {
    return text.substr(0, beginning.size()) == beginning;
}

// The environment for git: GIT_DIR, GIT_WORK_TREE and the like must not lead to another
// repository, so only the variables about the person and the settings are passed on.
std::vector<std::string> make_environment() {
    std::vector<std::string> result;
    for (char** entry = environ; *entry != nullptr; ++entry) {
        const std::string_view variable = *entry;
        const bool allowed = begins_with(variable, "GIT_AUTHOR_") || begins_with(variable, "GIT_COMMITTER_") ||
                             begins_with(variable, "GIT_CONFIG_") || begins_with(variable, "GIT_EXEC_PATH=");
        const bool replaced = begins_with(variable, "LC_ALL=") || begins_with(variable, "LANGUAGE=");
        if ((!begins_with(variable, "GIT_") || allowed) && !replaced) {
            result.emplace_back(variable);
        }
    }
    result.emplace_back("LC_ALL=C");
    result.emplace_back("GIT_TERMINAL_PROMPT=0");
    result.emplace_back("GIT_EDITOR=true");
    return result;
}

// The first line of a message of git, for a message of this program.
std::string first_line(const std::string& text) {
    const std::string line(trim(std::string_view(text).substr(0, text.find('\n'))));
    return line.empty() ? "no reason given" : printable(line);
}

// Settings for all commands that write: no hooks, no signature, no program in the background.
std::vector<std::string> settings() {
    return {"-c", "core.hooksPath=/dev/null", "-c", "commit.gpgSign=false", "-c", "core.fsmonitor=false",
            "-c", "gc.auto=0",                "-c", "maintenance.auto=false", "-c", "core.safecrlf=false"};
}

ProcessResult run_or_fail(const std::string& program, const std::vector<std::string>& arguments, int directory,
                          const std::vector<std::string>& environment, const std::string& task) {
    ProcessResult result = run_process(program, arguments, directory, environment);
    if (result.status != 0) {
        throw Failure("git cannot " + task + ": " + first_line(result.error_output));
    }
    return result;
}

}  // namespace

Git::Git() : program_(find_program("git")), environment_(make_environment()) {}

std::string Git::user_name(int directory) const {
    const ProcessResult result = run_process(*program_, {"config", "--get", "user.name"}, directory, environment_);
    return result.status == 0 ? std::string(trim(std::string_view(result.output).substr(0, result.output.find('\n'))))
                              : std::string();
}

std::optional<std::string> Git::reason_against_repository(int directory) const {
    const ProcessResult result = run_process(*program_, {"rev-parse", "--git-dir"}, directory, environment_);
    if (result.status == 0) {
        return "the place belongs to a git repository already";
    }
    if (result.error_output.find("not a git repository") == std::string::npos) {
        return "git cannot tell if the place belongs to a repository: " + first_line(result.error_output);
    }
    return std::nullopt;
}

void Git::check_identity(int directory) const {
    for (const char* variable : {"GIT_AUTHOR_IDENT", "GIT_COMMITTER_IDENT"}) {
        const ProcessResult result = run_process(*program_, {"-c", "user.useConfigOnly=true", "var", variable},
                                                 directory, environment_);
        if (result.status != 0) {
            throw Failure(
                "a commit needs your name and mail address; set them with"
                " git config --global user.name \"Your Name\" and"
                " git config --global user.email \"you@example.org\"");
        }
    }
}

void Git::create_repository(int directory) const {
    std::vector<std::string> arguments = settings();
    const ProcessResult branch =
        run_process(*program_, {"config", "--get", "init.defaultBranch"}, directory, environment_);
    if (branch.status != 0 || trim(branch.output).empty()) {
        arguments.insert(arguments.end(), {"-c", "init.defaultBranch=main"});
    }
    arguments.insert(arguments.end(), {"init", "--quiet", "."});
    run_or_fail(*program_, arguments, directory, environment_, "create the repository");
}

void Git::commit(int directory, const std::vector<TextFile>& files) const {
    std::vector<std::string> arguments = settings();
    arguments.insert(arguments.end(), {"--git-dir=.git", "--work-tree=.", "--literal-pathspecs"});

    std::vector<std::string> add = arguments;
    add.insert(add.end(), {"add", "--force", "--"});  // --force: also files that a global list ignores
    for (const TextFile& file : files) {
        add.push_back(file.path);
    }
    run_or_fail(*program_, add, directory, environment_, "add the files");

    arguments.insert(arguments.end(), {"commit", "--quiet", "--no-verify", "--no-gpg-sign", "-m", "Initial commit"});
    run_or_fail(*program_, arguments, directory, environment_, "make the first commit");
}

}  // namespace cgen
