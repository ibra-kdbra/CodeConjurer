// A file system on which nothing outside of the sandbox can be opened or changed, whatever keys a test presses. The
// tests of the user interface may run with the rights of the administrator, and the file manager can delete files.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "support/sandbox.hpp"
#include "support/special_os.hpp"

namespace test {

class FencedOs : public SpecialOs {
public:
    explicit FencedOs(const Sandbox& sandbox) : allowed_{sandbox.path("/")} {}
    // From now on only what lies below these directories can be opened.
    void allow_only(std::vector<std::string> directories) { allowed_ = std::move(directories); }

    int open_at(int directory, const std::string& name, int flags, mode_t mode) override;
    int rename_over(int from, const std::string& old_name, int to, const std::string& new_name) override;
    int remove(int directory, const std::string& name, bool is_directory) override;
    int make_directory(int directory, const std::string& name, mode_t mode) override;
    int make_pipe(int directory, const std::string& name, mode_t mode) override;
    int make_link(const std::string& target, int directory, const std::string& name) override;
    int add_name(int from, const std::string& old_name, int to, const std::string& new_name) override;
    int set_mode_at(int directory, const std::string& name, mode_t mode) override;
    int set_owner_at(int directory, const std::string& name, uid_t user, gid_t group) override;
    int set_times_at(int directory, const std::string& name, const struct stat& like) override;

protected:
    int rename_if_free(int from, const std::string& old_name, int to, const std::string& new_name) override;

private:
    bool is_inside(const std::string& path) const;
    // Whether an entry with this name lies in the sandbox; otherwise errno says that this is not permitted.
    bool allows(int directory, const std::string& name) const;

    std::vector<std::string> allowed_;
};

}  // namespace test
