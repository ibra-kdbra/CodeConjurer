#include "samples.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace abidump::test {
namespace {

struct Manifest {
    std::vector<Sample> made;
    std::map<std::string, std::string> missing;  // reason by "source compiler kind"
};

std::string key(const std::string& source, const std::string& compiler, const std::string& kind) {
    return source + " " + compiler + " " + kind;
}

/// Lines of the form `made SOURCE COMPILER KIND FILE` and `missing SOURCE COMPILER KIND REASON`, separated by tabs.
const Manifest& manifest() {
    static const Manifest all = [] {
        Manifest result;
        const std::string folder = ABIDUMP_SAMPLES;
        std::ifstream file(folder + "/manifest.txt");
        if (!file) throw std::runtime_error("the samples have not been built: " + folder + "/manifest.txt is missing");
        for (std::string line; std::getline(file, line);) {
            std::istringstream words(line);
            std::string word, source, compiler, kind, rest;
            std::getline(words, word, '\t');
            std::getline(words, source, '\t');
            std::getline(words, compiler, '\t');
            std::getline(words, kind, '\t');
            std::getline(words, rest);
            if (word == "made") result.made.push_back({source, compiler, kind, folder + "/" + rest});
            if (word == "missing") result.missing[key(source, compiler, kind)] = rest;
        }
        return result;
    }();
    return all;
}

}  // namespace

std::vector<Sample> samples(const std::string& source, const std::string& compiler, const std::string& kind) {
    std::vector<Sample> found;
    for (const Sample& sample : manifest().made) {
        const auto fits = [](const std::string& wanted, const std::string& has) { return wanted.empty() || wanted == has; };
        if (fits(source, sample.source) && fits(compiler, sample.compiler) && fits(kind, sample.kind)) found.push_back(sample);
    }
    return found;
}

std::string sample_path(const std::string& source, const std::string& compiler, const std::string& kind) {
    const std::vector<Sample> found = samples(source, compiler, kind);
    return found.empty() ? std::string() : found.front().path;
}

std::string why_missing(const std::string& source, const std::string& compiler, const std::string& kind) {
    const auto found = manifest().missing.find(key(source, compiler, kind));
    if (found == manifest().missing.end()) throw std::logic_error("the sample " + key(source, compiler, kind) + " is not known");
    return found->second;
}

}  // namespace abidump::test
