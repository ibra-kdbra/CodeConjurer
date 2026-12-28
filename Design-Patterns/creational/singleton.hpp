#pragma once

#include "common/lesson.hpp"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

/// Singleton: the settings of a program exist exactly once. The simple form, a form with a registry of classes, and
/// the same program without the pattern.
namespace patterns::singleton {

/// Role: singleton, the simple form.
class Settings {
public:
    /// Created by the first call, wherever that is, also from a constructor of a global object. The language
    /// guarantees that this happens once, even if several threads arrive at the same time.
    static Settings& instance();

    // A second object is an error of the compiler, and so is a copy.
    Settings(const Settings&) = delete;
    Settings& operator=(const Settings&) = delete;

    std::string language() const { return "English"; }
    int created() const;  ///< how many objects of this class there have ever been: always 1

private:
    Settings();
    ~Settings() = default;
};

/// The settings of the second form have several classes, but only one object of one of them is ever used.
class Look {
public:
    virtual ~Look() = default;
    Look(const Look&) = delete;
    Look& operator=(const Look&) = delete;

    virtual std::string name() const = 0;
    virtual std::string decorate(const std::string& text) const = 0;

protected:
    Look() = default;
};

/// Role: registry of singletons. Classes are registered under a name; a name chooses which one becomes the object.
class LookRegistry {
public:
    using Maker = std::function<std::unique_ptr<const Look>()>;

    /// Throws std::invalid_argument for a name that is taken. After the choice an addition has no effect.
    void add(const std::string& name, Maker maker);

    /// Creates the object with this name at the first call. Later calls return the same object, whatever
    /// their argument is. Throws InputError with the known names for an unknown one; the next call tries again.
    /// May be called by several threads at the same time.
    const Look& choose(const std::string& name);

private:
    std::mutex mutex_;
    std::map<std::string, Maker> makers_;
    std::unique_ptr<const Look> chosen_;
};

/// Role: singleton with a registry. The environment variable PATTERNS_LOOK selects "plain" (the default, also
/// if it is empty), "loud" or "quiet".
const Look& look();

// --- The same without the pattern: whoever needs the settings gets them handed over. ---

struct PlainSettings {
    std::string language = "English";
};
std::string greeting(const PlainSettings& settings);
std::string greeting();  ///< the same with Settings::instance()

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::singleton
