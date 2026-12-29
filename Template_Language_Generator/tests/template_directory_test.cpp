// Own template sets.
#include <gtest/gtest.h>
#include <sys/stat.h>

#include "support.hpp"

using namespace support;

namespace {

void expect_failure(const TemporaryDirectory& work, const std::string& message) {
    const Result result = run_cgen({"demo", "--template", "set"}, {work.path()});
    EXPECT_EQ(result.status, 1);
    EXPECT_NE(result.errors.find(message), std::string::npos) << result.errors;
    EXPECT_FALSE(fs::exists(work / "demo"));
}

}  // namespace

TEST(TemplateDirectory, CopyOfTheBuiltInSetGivesTheSameBytes) {
    const TemporaryDirectory work;
    const Result printed = run_cgen({"--print-template", "set"}, {work.path()});
    EXPECT_EQ(printed.status, 0) << printed.errors;
    EXPECT_EQ(printed.output, "Created set\n");
    fs::create_directories(work / "a");
    fs::create_directories(work / "b");
    int number = 0;
    for (const std::vector<std::string>& options :
         std::vector<std::vector<std::string>>{{}, {"--lang=c++"}, {"--type=library", "--linking=both", "--license=LGPL-3.0-only"},
                                               {"--type=library", "--lang=c++", "--build=cmake", "--pkg=zlib", "--no-tests"}}) {
        const std::string name = "demo" + std::to_string(number++);
        std::vector<std::string> first = {name, "--output=a"};
        std::vector<std::string> second = {name, "--output=b", "--template=set"};
        first.insert(first.end(), options.begin(), options.end());
        second.insert(second.end(), options.begin(), options.end());
        EXPECT_EQ(run_cgen(first, {work.path()}).status, 0);
        EXPECT_EQ(run_cgen(second, {work.path()}).status, 0);
    }
    EXPECT_FALSE(snapshot(work / "a").empty());
    EXPECT_EQ(snapshot(work / "a"), snapshot(work / "b"));
    // The directory must be new.
    EXPECT_EQ(run_cgen({"--print-template", "set"}, {work.path()}).status, 1);
    EXPECT_EQ(run_cgen({"--print-template", "missing/set"}, {work.path()}).status, 2);
}

TEST(TemplateDirectory, OwnSet) {
    const TemporaryDirectory work;
    write_file(work / "set/{{file_name}}.txt", "{{title|raw}}: {{#packages}}[{{name}}]{{/packages}}\n");
    write_file(work / "set/{{identifier}}/only_c.txt", "{{#c}}c{{/c}}\n");
    write_file(work / "set/{{identifier}}/only_cxx.txt", "{{#cxx}}c++{{/cxx}}\n");
    write_file(work / "set/picture.bin", std::string("\0{{wrong}}", 10));
    write_file(work / "set/.git/config", "not a template");
    const Result result = run_cgen({"My Demo", "--template", "set", "--pkg", "a", "--pkg", "b"}, {work.path()});
    EXPECT_EQ(result.status, 0) << result.errors;
    EXPECT_EQ(result.output, "Created My-Demo\n");
    EXPECT_EQ(files_below(work / "My-Demo"), (std::vector<std::string>{"My-Demo.txt", "my_demo/only_c.txt", "picture.bin"}));
    EXPECT_EQ(read_file(work / "My-Demo/My-Demo.txt"), "My Demo: [a][b]\n");
    EXPECT_EQ(read_file(work / "My-Demo/picture.bin"), std::string("\0{{wrong}}", 10));
}

TEST(TemplateDirectory, ErrorsNameThePlace) {
    const TemporaryDirectory work;
    write_file(work / "set/src/a.txt", "ok\n  {{wrong}}\n");
    expect_failure(work, "cgen: src/a.txt:2:3: unknown value 'wrong'\n");
}

TEST(TemplateDirectory, LinksAndSpecialFiles) {
    const TemporaryDirectory work;
    write_file(work / "set/a.txt", "x");
    fs::create_symlink("/etc/passwd", work / "set/b.txt");
    expect_failure(work, "set/b.txt: a template cannot be a symbolic link");
    fs::remove(work / "set/b.txt");
    ASSERT_EQ(mkfifo((work / "set/b.txt").c_str(), 0600), 0);
    expect_failure(work, "set/b.txt: a template must be a file");
}

TEST(TemplateDirectory, Limits) {
    const TemporaryDirectory work;
    write_file(work / "set/a.txt", std::string(1024 * 1024 + 1, 'x'));
    expect_failure(work, "larger than 1048576 bytes");
    write_file(work / "set/a.txt", "x");
    std::string deep = "set";
    for (int i = 0; i < 34; ++i) {
        deep += "/d";
    }
    write_file(work / deep / "x.txt", "x");
    expect_failure(work, "directories inside each other");
    fs::remove_all(work / "set/d");
    for (int i = 0; i < 1000; ++i) {
        write_file(work / "set" / ("f" + std::to_string(i)), "x");
    }
    expect_failure(work, "more than 1000 files");
}

TEST(TemplateDirectory, NoFiles) {
    const TemporaryDirectory work;
    fs::create_directories(work / "set/empty");
    expect_failure(work, "the templates make no file");
}
