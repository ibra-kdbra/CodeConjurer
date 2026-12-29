// Everything that is done with the program git.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/project.hpp"

namespace cgen {

class Git {
public:
    // Looks for git in PATH. Without it only is_available() may be called.
    Git();

    bool is_available() const { return program_.has_value(); }

    // The value of user.name as git sees it from this directory; empty if there is none.
    std::string user_name(int directory) const;

    // The reason why no repository can be created below this directory: it belongs to one already.
    std::optional<std::string> reason_against_repository(int directory) const;

    // Throws Failure if a commit is not possible because name or address are missing.
    void check_identity(int directory) const;

    // Creates the repository. Throws Failure with the message of git.
    void create_repository(int directory) const;
    // Makes one commit with exactly these files.
    void commit(int directory, const std::vector<TextFile>& files) const;

private:
    std::optional<std::string> program_;
    std::vector<std::string> environment_;
};

}  // namespace cgen
