#include "core/project.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "core/embedded.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

constexpr std::string_view first_version = "0.1.0";

// A file with a NUL byte near its beginning is not a text. It is copied as it is.
bool is_binary(std::string_view content) {
    return content.substr(0, 8192).find('\0') != std::string_view::npos;
}

bool is_white_space(std::string_view content) {
    return content.find_first_not_of(" \t\r\n\v\f") == std::string_view::npos;
}

std::vector<std::string_view> split_path(std::string_view path) {
    std::vector<std::string_view> parts;
    for (;;) {
        const std::size_t slash = path.find('/');
        parts.push_back(path.substr(0, slash));
        if (slash == std::string_view::npos) {
            return parts;
        }
        path.remove_prefix(slash + 1);
    }
}

std::string expand_path(const std::string& path, const Values& values) {
    std::string result;
    bool first = true;
    for (const std::string_view part : split_path(path)) {
        if (!first) {
            result += '/';
        }
        first = false;
        try {
            result += expand_template(part, "", values);
        } catch (const TemplateError& error) {
            // The message begins with ":LINE:COLUMN: ", which makes no sense for a name.
            const std::string message = error.what();
            throw Failure(printable(path) + ": in the name of the file: " +
                          message.substr(message.find(": ") + 2));
        }
    }
    return result;
}

void check_path(const std::string& path, const std::string& template_path) {
    const auto refuse = [&](const std::string& reason) {
        throw Failure(printable(template_path) + ": the resulting path " + quoted(path) + " " + reason);
    };
    if (!path.empty() && path.front() == '/') {
        refuse("is absolute");
    }
    for (const char c : path) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
            refuse("contains a control character");
        }
    }
    for (const std::string_view part : split_path(path)) {
        if (part.empty()) {
            refuse("has an empty part");
        }
        if (part == "." || part == "..") {
            refuse("contains " + quoted(part));
        }
        if (to_lower(part) == ".git") {
            refuse("lies in the directory of git");
        }
    }
}

// Two templates must not make the same file, and none may need a file as directory.
void check_collisions(const std::map<std::string, std::string>& sources) {
    for (const auto& [path, source] : sources) {
        for (std::size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1)) {
            const auto file = sources.find(path.substr(0, slash));
            if (file != sources.end()) {
                throw Failure(printable(source) + ": the resulting path " + quoted(path) + " needs a directory " +
                              quoted(file->first) + ", but " + printable(file->second) + " makes a file of this name");
            }
        }
    }
}

}  // namespace

bool standard_exists(Language language, int standard) {
    static const std::set<int> c = {99, 11, 17, 23};
    static const std::set<int> cxx = {11, 14, 17, 20, 23};
    return (language == Language::c ? c : cxx).count(standard) > 0;
}

std::vector<TextFile> builtin_templates() {
    std::vector<TextFile> result;
    for (const EmbeddedFile& file : embedded_templates()) {
        result.push_back({std::string(file.path), std::string(file.content)});
    }
    return result;
}

Values make_values(const Project& project) {
    const bool c = project.language == Language::c;
    const bool executable = project.kind == Kind::executable;
    const bool make = project.build != BuildSystem::cmake;
    const bool cmake = project.build != BuildSystem::make;
    const License& license = *project.license;
    const std::string standard = std::to_string(project.standard);
    const bool has_copyright = !license.public_domain && !project.author.empty();

    Values values;
    values.add_text("file_name", project.name.file_name);
    values.add_text("identifier", project.name.identifier);
    values.add_text("macro", project.name.macro);
    values.add_text("function_prefix", project.name.function_prefix);
    values.add_text("macro_prefix", project.name.macro_prefix);
    values.add_text("library_file", project.name.library_file);
    values.add_text("link_name", project.name.link_name);
    values.add_text("year", project.year);
    values.add_text("version", std::string(first_version));

    values.add_text("std", standard);
    // GCC knows the option -std=c23 only since version 14, and Clang since version 18.
    values.add_text("std_option", !c ? "c++" + standard : standard == "23" ? "c2x" : "c" + standard);
    values.add_text("compiler", c ? "CC" : "CXX");
    values.add_text("compiler_flags", c ? "CFLAGS" : "CXXFLAGS");
    values.add_text("source_suffix", c ? "c" : "cpp");
    values.add_text("header_suffix", c ? "h" : "hpp");
    values.add_text("cmake_language", c ? "C" : "CXX");
    // The first version of CMake that knows the standard; everything else works with 3.16.
    const bool new_standard = project.standard == 23 || (c && project.standard == 17);
    values.add_text("cmake_version", new_standard ? "3.21" : "3.16");

    values.add_text("license_id", license.file.empty() ? "" : std::string(license.id));
    values.add_text("license_name", std::string(license.name));
    values.add_text("license_text", license_text(license, project.year, project.author));
    values.add_text("license_extra_text", license_extra_text(license));

    values.add_free_text("title", project.title);
    values.add_free_text("description", project.description);
    values.add_free_text("author", project.author);

    values.add_condition("c", c);
    values.add_condition("cxx", !c);
    values.add_condition("executable", executable);
    values.add_condition("library", !executable);
    values.add_condition("static", project.linking != Linking::dynamic);
    values.add_condition("shared", project.linking != Linking::fixed);
    values.add_condition("static_program", executable && project.linking == Linking::fixed);
    values.add_condition("make", make);
    values.add_condition("cmake", cmake);
    values.add_condition("tests", project.tests);
    values.add_condition("has_license", !license.file.empty());
    values.add_condition("has_copyright", has_copyright);
    values.add_condition("has_packages", !project.packages.empty());
    values.add_condition("has_dollar", (project.title + project.description).find('$') != std::string::npos);

    std::vector<Values::Item> packages;
    for (const std::string& name : project.packages) {
        Values::Item item;
        item["name"] = name;
        packages.push_back(std::move(item));
    }
    values.add_list("packages", {"name"}, std::move(packages));
    return values;
}

std::vector<TextFile> make_files(const std::vector<TextFile>& templates, const Values& values) {
    if (templates.size() > max_files) {
        throw Failure("the template set has more than " + std::to_string(max_files) + " files");
    }
    std::vector<TextFile> files;
    std::map<std::string, std::string> sources;  // path of the result, path of the template
    std::size_t total_size = 0;
    for (const TextFile& source : templates) {
        const std::string path = expand_path(source.path, values);
        std::string content =
            is_binary(source.content) ? source.content : expand_template(source.content, source.path, values);
        if (is_white_space(content)) {
            continue;
        }
        check_path(path, source.path);
        const auto [other, is_new] = sources.emplace(path, source.path);
        if (!is_new) {
            throw Failure(printable(source.path) + ": the resulting path " + quoted(path) + " is also made by " +
                          printable(other->second));
        }
        total_size += content.size();
        if (total_size > max_total_size) {
            throw Failure("the files of the project are larger than " + std::to_string(max_total_size) + " bytes");
        }
        files.push_back({path, std::move(content)});
    }
    check_collisions(sources);
    std::sort(files.begin(), files.end(),
              [](const TextFile& left, const TextFile& right) { return left.path < right.path; });
    return files;
}

}  // namespace cgen
