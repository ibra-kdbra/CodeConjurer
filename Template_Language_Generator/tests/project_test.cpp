#include "core/project.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

using namespace cgen;

namespace {

Project example() {
    Project project;
    project.name = make_project_name("My Lib");
    project.title = "My Lib";
    project.license = find_license("MIT");
    project.author = "Jane Doe";
    project.year = "2031";
    return project;
}

std::map<std::string, std::string> files_of(const Project& project) {
    std::map<std::string, std::string> result;
    for (const TextFile& file : make_files(builtin_templates(), make_values(project))) {
        result[file.path] = file.content;
    }
    return result;
}

std::vector<std::string> paths_of(const Project& project) {
    std::vector<std::string> result;
    for (const auto& [path, content] : files_of(project)) {
        result.push_back(path);
    }
    return result;
}

std::string error_of(const std::vector<TextFile>& templates) {
    try {
        make_files(templates, make_values(example()));
    } catch (const Failure& error) {
        return error.what();
    }
    return "no error";
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// Calls a function with every combination of the values that change the files.
template <typename Function>
void for_all_projects(Function function) {
    for (const Language language : {Language::c, Language::cxx}) {
        for (const Kind kind : {Kind::executable, Kind::library}) {
            for (const Linking linking : {Linking::fixed, Linking::dynamic, Linking::both}) {
                for (const BuildSystem build : {BuildSystem::make, BuildSystem::cmake, BuildSystem::both}) {
                    for (const bool tests : {true, false}) {
                        for (const char* license : {"none", "Unlicense", "MIT", "LGPL-3.0-only", "GPL-2.0-only"}) {
                            for (const bool more : {true, false}) {
                                Project project = example();
                                project.language = language;
                                project.standard = language == Language::c ? 11 : 17;
                                project.kind = kind;
                                project.linking = linking;
                                project.build = build;
                                project.tests = tests;
                                project.license = find_license(license);
                                if (more) {
                                    project.description = "100% \"free\" \\ */ $(HOME) #1 ${x} <b>";
                                    project.packages = {"zlib", "gtk+-3.0"};
                                }
                                if (kind == Kind::library || linking != Linking::both) {
                                    function(project);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

}  // namespace

TEST(Project, FilesOfAProgram) {
    Project project = example();
    project.language = Language::cxx;
    project.standard = 17;
    EXPECT_EQ(paths_of(project),
              (std::vector<std::string>{".gitignore", "CMakeLists.txt", "LICENSE", "Makefile", "README.md", "src/greeting.cpp",
                                        "src/greeting.hpp", "src/main.cpp", "tests/test_greeting.cpp"}));
    project.tests = false;
    project.build = BuildSystem::make;
    project.license = find_license("none");
    EXPECT_EQ(paths_of(project), (std::vector<std::string>{".gitignore", "Makefile", "README.md", "src/greeting.cpp",
                                                           "src/greeting.hpp", "src/main.cpp"}));
}

TEST(Project, FilesOfALibrary) {
    Project project = example();
    project.kind = Kind::library;
    EXPECT_EQ(paths_of(project),
              (std::vector<std::string>{".gitignore", "CMakeLists.txt", "LICENSE", "Makefile", "README.md", "example/main.c",
                                        "include/my_lib/my_lib.h", "src/my_lib.c", "tests/test_my_lib.c"}));
}

// Line ends, white space, licence lines and placeholders of every file of every kind of project.
TEST(Project, AllFilesAreClean) {
    int count = 0;
    for_all_projects([&](const Project& project) {
        for (const auto& [path, content] : files_of(project)) {
            ++count;
            ASSERT_FALSE(content.empty()) << path;
            EXPECT_EQ(content.back(), '\n') << path;
            EXPECT_FALSE(contains(content, "\r")) << path;
            EXPECT_FALSE(contains(content, " \n") || contains(content, "\t\n")) << path;
            if (path.rfind("LICENSE", 0) == 0) {
                continue;
            }
            EXPECT_NE(content.front(), '\n') << path;
            EXPECT_NE(content.substr(content.size() - 2), "\n\n") << path;
            EXPECT_FALSE(contains(content, "\n\n\n")) << path << "\n" << content;
            EXPECT_FALSE(contains(content, "{{")) << path;
            EXPECT_EQ(contains(content, "\t"), path == "Makefile") << path;
            if (path != "README.md" && path != ".gitignore") {
                const std::string first_line = content.substr(0, content.find('\n'));
                EXPECT_EQ(contains(first_line, "SPDX-License-Identifier: " + std::string(project.license->id)),
                          project.license->id != "none")
                    << path << ": " << first_line;
            }
        }
    });
    EXPECT_GT(count, 1000);
}

TEST(Project, ReadmeNamesOnlyTheChosenBuildSystem) {
    Project project = example();
    project.build = BuildSystem::make;
    EXPECT_FALSE(contains(files_of(project)["README.md"], "cmake"));
    EXPECT_FALSE(contains(files_of(project)[".gitignore"], "build"));
    project.build = BuildSystem::cmake;
    EXPECT_FALSE(contains(files_of(project)["README.md"], "make install"));
    EXPECT_EQ(files_of(project)[".gitignore"], "/build/\n");
    EXPECT_EQ(files_of(project).count("Makefile"), 0U);
}

TEST(Project, CopyrightInTheReadme) {
    for (const License& license : all_licenses()) {
        Project project = example();
        project.license = &license;
        const std::string readme = files_of(project)["README.md"];
        EXPECT_EQ(contains(readme, "Copyright (C) 2031 Jane Doe"), !license.public_domain) << license.id;
        EXPECT_EQ(contains(readme, "All rights reserved."), license.id == "none") << license.id;
        EXPECT_EQ(files_of(project).count("LICENSE"), license.id == "none" ? 0U : 1U);
        EXPECT_EQ(files_of(project).count("LICENSE.GPL-3.0"), license.id.substr(0, 4) == "LGPL" ? 1U : 0U);
        EXPECT_EQ(contains(readme, "(LICENSE.GPL-3.0)"), license.id.substr(0, 4) == "LGPL");
    }
}

// A name that is a keyword must not lead to "new__mean" or "NEW__H".
TEST(Project, NoReservedIdentifiers) {
    for (const Language language : {Language::c, Language::cxx}) {
        for (const Kind kind : {Kind::executable, Kind::library}) {
            Project project = example();
            project.name = make_project_name("new");
            project.language = language;
            project.kind = kind;
            for (const auto& [path, content] : files_of(project)) {
                if (path.find('/') != std::string::npos) {
                    EXPECT_FALSE(contains(content, "new__") || contains(content, "NEW__")) << path;
                }
            }
        }
    }
}

TEST(Project, StandardOptions) {
    Project project = example();
    project.standard = 23;
    EXPECT_TRUE(contains(files_of(project)["Makefile"], " -std=c2x "));
    EXPECT_TRUE(contains(files_of(project)["CMakeLists.txt"], "VERSION 3.21..."));
    project.standard = 99;
    EXPECT_TRUE(contains(files_of(project)["Makefile"], " -std=c99 "));
    EXPECT_TRUE(contains(files_of(project)["CMakeLists.txt"], "VERSION 3.16..."));
    // CMake knows C17 since version 3.21, but C++17 much longer.
    project.standard = 17;
    EXPECT_TRUE(contains(files_of(project)["CMakeLists.txt"], "VERSION 3.21..."));
    EXPECT_TRUE(contains(files_of(project)["README.md"], "CMake 3.21 or newer"));
    project.language = Language::cxx;
    EXPECT_TRUE(contains(files_of(project)["CMakeLists.txt"], "VERSION 3.16..."));
    project.standard = 23;
    EXPECT_TRUE(contains(files_of(project)["Makefile"], " -std=c++23 "));
}

TEST(Project, HostilePaths) {
    Project project = example();
    for (const char* path : {"../x", "a/../x", "a/./x", ".", "..", "/x", "a//x", "a/", "{{no_text}}", "{{no_text}}/x", ".git/config", "a/.GIT/x"}) {
        Values values = make_values(project);
        values.add_text("no_text", "");
        EXPECT_THROW(make_files({{path, "x"}}, values), Failure) << path;
    }
    for (const char* title : {"/etc/x", "../x", "..", "a//b", "a\nb"}) {
        project.title = title;
        EXPECT_THROW(make_files({{"{{title|raw}}", "x"}}, make_values(project)), Failure) << title;
    }
    project.title = "a/b";
    EXPECT_EQ(make_files({{"{{title|raw}}.txt", "x"}}, make_values(project)).front().path, "a/b.txt");
}

TEST(Project, PathsOfTemplates) {
    EXPECT_EQ(error_of({{"a", "x"}, {"{{lbrace}}", "x"}}), "no error");
    EXPECT_NE(error_of({{"{{file_name}}", "x"}, {"My-Lib", "x"}}).find("is also made by"), std::string::npos);
    EXPECT_NE(error_of({{"a", "x"}, {"a/b", "x"}}).find("needs a directory 'a'"), std::string::npos);
    EXPECT_EQ(error_of({{"a", " \n"}, {"a/b", "x"}, {"a", "x{{#library}}{{/library}}"}}).find("needs a directory") !=
                  std::string::npos,
              true);
    EXPECT_EQ(error_of({{"a", "\n"}, {"a", "x"}}), "no error");  // an empty file does not count
    EXPECT_EQ(error_of({{"src/{{wrong}}.c", "x"}}), "src/{{wrong}}.c: in the name of the file: unknown value 'wrong'");
}

TEST(Project, BinaryFilesAreCopied) {
    const std::string binary = std::string("{{wrong}}\0 {{", 13);
    EXPECT_EQ(make_files({{"x", binary}}, make_values(example())).front().content, binary);
    // Only the first 8 KiB decide.
    EXPECT_NE(error_of({{"x", std::string(8192, 'a') + binary}}), "no error");
}

TEST(Project, Limits) {
    std::vector<TextFile> many;
    for (int i = 0; i < 1000; ++i) {
        many.push_back({"f" + std::to_string(i), "x"});
    }
    EXPECT_EQ(error_of(many), "no error");
    many.push_back({"last", "x"});
    EXPECT_NE(error_of(many), "no error");

    std::vector<TextFile> large;
    for (int i = 0; i < 16; ++i) {
        large.push_back({"f" + std::to_string(i), std::string(max_file_size, 'x')});
    }
    EXPECT_EQ(error_of(large), "no error");
    large.push_back({"last", "x"});
    EXPECT_NE(error_of(large), "no error");
}
