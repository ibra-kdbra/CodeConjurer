#include "singleton.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <ostream>
#include <stdexcept>
#include <thread>

namespace patterns::singleton {

namespace {

// Constant from the start of the program, so that it is ready before any constructor runs.
std::atomic<int> settings_created{0};

class PlainLook : public Look {
    std::string name() const override { return "plain"; }
    std::string decorate(const std::string& text) const override { return text; }
};

class LoudLook : public Look {
    std::string name() const override { return "loud"; }
    std::string decorate(const std::string& text) const override { return "*** " + text + " ***"; }
};

class QuietLook : public Look {
    std::string name() const override { return "quiet"; }
    std::string decorate(const std::string& text) const override { return "(" + text + ")"; }
};

/// Threads that are waited for, even if one more cannot be started.
struct Threads {
    ~Threads() { join(); }
    void join() {
        for (std::thread& thread : running) thread.join();
        running.clear();
    }
    std::vector<std::thread> running;
};

template <class Class>
LookRegistry::Maker maker_of() {
    return [] { return std::make_unique<const Class>(); };
}

}  // namespace

Settings::Settings() {
    ++settings_created;
}

Settings& Settings::instance() {
    static Settings settings;
    return settings;
}

int Settings::created() const { return settings_created; }

void LookRegistry::add(const std::string& name, Maker maker) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (!maker) throw std::invalid_argument("a function that creates the object is missing");
    if (!makers_.emplace(name, std::move(maker)).second) {
        throw std::invalid_argument("the name " + text::quoted(name) + " is registered already");
    }
}

const Look& LookRegistry::choose(const std::string& name) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (chosen_ == nullptr) {
        const auto maker = makers_.find(name);
        if (maker == makers_.end()) {
            std::vector<std::string> names;
            for (const auto& entry : makers_) names.push_back(entry.first);
            throw InputError("PATTERNS_LOOK is " + text::quoted(name) + "; known are " + text::joined(names));
        }
        trace::say("the registry creates the look \"", name, "\"");
        std::unique_ptr<const Look> made = maker->second();
        if (made == nullptr) throw std::logic_error("the function for the look " + text::quoted(name) + " gives nothing");
        chosen_ = std::move(made);
    }
    return *chosen_;
}

const Look& look() {
    static LookRegistry registry;
    // The registry is filled by one function and not by global objects in several files: their order
    // would not be defined, and a linker may leave out files that nobody calls.
    static const bool filled = [] {
        registry.add("plain", maker_of<PlainLook>());
        registry.add("loud", maker_of<LoudLook>());
        registry.add("quiet", maker_of<QuietLook>());
        return true;
    }();
    static_cast<void>(filled);
    const char* const name = std::getenv("PATTERNS_LOOK");
    return registry.choose(name == nullptr || *name == '\0' ? "plain" : name);
}

std::string greeting(const PlainSettings& settings) { return "The language is " + settings.language + "."; }
std::string greeting() { return "The language is " + Settings::instance().language() + "."; }

std::vector<Option> options() { return {}; }

void run(const Options&, Console& console) {
    std::vector<const Settings*> seen(16, nullptr);
    Threads threads;
    trace::say("16 threads ask for the settings; the first one to arrive creates them");
    for (const Settings*& place : seen) threads.running.emplace_back([&place] { place = &Settings::instance(); });
    threads.join();
    const bool same = std::all_of(seen.begin(), seen.end(), [](const Settings* s) { return s == &Settings::instance(); });

    const Look& chosen = look();
    console.out << "simple form:         " << greeting() << '\n'
                << "seen by 16 threads:  " << (same ? "the same object" : "DIFFERENT OBJECTS") << ", created "
                << text::counted(static_cast<std::size_t>(Settings::instance().created()), "time") << '\n'
                << "with a registry:     " << chosen.decorate(greeting()) << " (look: " << chosen.name() << ")\n"
                << "without the pattern: " << greeting(PlainSettings()) << '\n';
}

}  // namespace patterns::singleton
