#pragma once

#include <gtest/gtest.h>

#include <cstdio>
#include <random>
#include <string>

/// The name of a file that belongs to this test alone, also if the tests run twice at the same time. The file is removed
/// at the end.
class ScratchFile {
public:
    explicit ScratchFile(const std::string& ending = "") {
        std::random_device random;
        name_ = testing::TempDir() + "regauto_" + std::to_string(random()) + "_" + std::to_string(random()) + ending;
    }
    ~ScratchFile() { std::remove(name_.c_str()); }
    ScratchFile(const ScratchFile&) = delete;
    ScratchFile& operator=(const ScratchFile&) = delete;

    const std::string& name() const { return name_; }

private:
    std::string name_;
};
