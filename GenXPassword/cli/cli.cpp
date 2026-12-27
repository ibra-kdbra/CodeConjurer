#include "cli.h"

#include "passphrase.h"
#include "password.h"
#include "unicode.h"
#include "version.h"

#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <optional>
#include <sstream>

namespace genx {

namespace {

constexpr std::size_t MAX_COUNT{ 1000000 };
constexpr std::size_t MAX_WORDLIST_BYTES{ 16U << 20 };

const char *const USAGE{ "Usage: genxpass [OPTION]...\n" };

const char *const HELP{ R"(Prints random passwords or passphrases, made with the random generator of the operating system.

Passwords:
  -l, --length N        characters per password, 1 to 512 (default 32)
      --digits          0-9
      --symbols         !"#$%&'()*+,-./:;<=>?@[\]^_`{|}~
      --lower           a-z
      --upper           A-Z
                        Without any of these four all of them are used, with some of them only those.
      --no-digits, --no-symbols, --no-lower, --no-upper
                        leave a kind out
      --add CHARS       characters to use as well, any Unicode text
      --remove CHARS    characters never to use, wins over everything else
      --no-ambiguous    leave out look-alikes: 0Oo 1Il| 2Z 5S 8B ' ` "
      --no-guarantee    do not insist on at least one character of every kind

Passphrases:
  -w, --words N         N random words instead of characters, 1 to 100 (6 if only one of the next two is given)
      --separator TEXT  what to put between the words (default "-")
      --wordlist FILE   use your own list, one word per line or "11111 word" lines
                        (default: a built-in list of 2048 words)

Both:
  -c, --count N         how many to print, 1 to 1000000 (default 1)
      --entropy         also print the entropy to standard error

Other:
      --list-words      print the word list with its dice numbers
  -h, --help
      --version

Passwords go to standard output, one per line, and messages to standard error.
Exit status: 0 success, 1 no randomness or a read or write error, 2 wrong usage or an impossible request.
)" };

class UsageError: public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class FileError: public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

struct Options
{
    PasswordPolicy password;
    PassphrasePolicy passphrase;
    std::optional<std::string> wordListFile;
    std::size_t count{ 1 };
    bool entropy{ false }, listWords{ false }, help{ false }, version{ false };
    // Name of the first option seen that only makes sense for the one or the other.
    std::string passwordOption, passphraseOption;
};

std::size_t parseNumber(const std::string &name, const std::string &text, std::size_t least, std::size_t most)
{
    std::size_t value{ 0 };
    const char *const end{ text.data() + text.size() };
    const auto [stop, error]{ std::from_chars(text.data(), end, value) };
    if (error != std::errc{ } || stop != end || value < least || value > most)
        throw UsageError{ name + " needs a whole number from " + std::to_string(least) + " to "
                          + std::to_string(most) + ", not \"" + text + "\"" };
    return value;
}

std::u32string parseCharacters(const std::string &name, const std::string &text)
{
    auto characters{ decodeUtf8(text) };
    if (!characters)
        throw UsageError{ name + " needs valid UTF-8 text" };
    return *std::move(characters);
}

struct ClassOption { const char *name; CharClass characterClass; };
constexpr ClassOption CLASS_OPTIONS[]{
    { "digits", CharClass::Digits }, { "symbols", CharClass::Symbols },
    { "lower", CharClass::Lowercase }, { "upper", CharClass::Uppercase },
};

Options parseArguments(const std::vector<std::string> &arguments)
{
    Options options;
    std::array<bool, CLASS_COUNT> only{ }, without{ };

    for (std::size_t i{ 0 }; i < arguments.size(); ++i) {
        std::string name{ arguments[i] };
        std::optional<std::string> attached;

        // --name=value, -n value and -nvalue
        if (name.size() > 2 && name.compare(0, 2, "--") == 0) {
            const std::size_t equals{ name.find('=') };
            if (equals != std::string::npos) {
                attached = name.substr(equals + 1);
                name.resize(equals);
            }
        } else if (name.size() >= 2 && name[0] == '-' && name[1] != '-') {
            if (name.size() > 2)
                attached = name.substr(2);
            name.resize(2);
            if (name == "-l") name = "--length";
            else if (name == "-c") name = "--count";
            else if (name == "-w") name = "--words";
            else if (name == "-h") name = "--help";
            else throw UsageError{ "unknown option " + name };
        } else {
            throw UsageError{ "unexpected argument \"" + name + "\"" };
        }

        bool valueUsed{ false };
        const auto value{ [&] () -> std::string {
            valueUsed = true;
            if (attached)
                return *attached;
            if (i + 1 == arguments.size())
                throw UsageError{ name + " needs a value" };
            return arguments[++i];
        } };
        const auto forPassword{ [&] { if (options.passwordOption.empty()) options.passwordOption = name; } };
        const auto forPassphrase{ [&] { if (options.passphraseOption.empty()) options.passphraseOption = name; } };

        bool known{ true };
        if (name == "--length") {
            forPassword();
            options.password.length = parseNumber(name, value(), MIN_LENGTH, MAX_LENGTH);
        } else if (name == "--add") {
            forPassword();
            options.password.add += parseCharacters(name, value());
        } else if (name == "--remove") {
            forPassword();
            options.password.remove += parseCharacters(name, value());
        } else if (name == "--no-ambiguous") {
            forPassword();
            options.password.avoidAmbiguous = true;
        } else if (name == "--no-guarantee") {
            forPassword();
            options.password.requireEachClass = false;
        } else if (name == "--words") {
            forPassphrase();
            options.passphrase.words = parseNumber(name, value(), MIN_WORDS, MAX_WORDS);
        } else if (name == "--separator") {
            forPassphrase();
            options.passphrase.separator = value();
        } else if (name == "--wordlist") {
            forPassphrase();
            options.wordListFile = value();
        } else if (name == "--count") {
            options.count = parseNumber(name, value(), 1, MAX_COUNT);
        } else if (name == "--entropy") {
            options.entropy = true;
        } else if (name == "--list-words") {
            options.listWords = true;
        } else if (name == "--help") {
            options.help = true;
        } else if (name == "--version") {
            options.version = true;
        } else {
            known = false;
            for (const ClassOption &option: CLASS_OPTIONS) {
                const auto index{ static_cast<std::size_t>(option.characterClass) };
                if (name == std::string{ "--" } + option.name) {
                    only[index] = known = true;
                } else if (name == std::string{ "--no-" } + option.name) {
                    without[index] = known = true;
                }
            }
            if (known)
                forPassword();
        }
        if (!known)
            throw UsageError{ "unknown option " + name };
        if (attached && !valueUsed)
            throw UsageError{ name + " does not take a value" };
    }

    if (!options.passwordOption.empty() && !options.passphraseOption.empty())
        throw UsageError{ options.passwordOption + " is for passwords and " + options.passphraseOption
                          + " is for passphrases, use one or the other" };

    const bool some{ only[0] || only[1] || only[2] || only[3] };
    for (std::size_t i{ 0 }; i < CLASS_COUNT; ++i)
        options.password.classes[i] = (!some || only[i]) && !without[i];
    return options;
}

WordList readWordList(const std::string &fileName)
{
    std::ifstream file{ std::filesystem::u8path(fileName), std::ios::binary };
    if (!file)
        throw FileError{ "cannot open the word list \"" + fileName + "\"" };
    std::string text;
    char block[65536];
    while (file.read(block, sizeof block), file.gcount() > 0) {
        text.append(block, static_cast<std::size_t>(file.gcount()));
        if (text.size() > MAX_WORDLIST_BYTES)
            throw FileError{ "the word list \"" + fileName + "\" is larger than 16 MiB" };
    }
    if (!file.eof())
        throw FileError{ "cannot read the word list \"" + fileName + "\"" };
    try {
        return WordList::parse(text);
    } catch (const WordListError &error) {
        throw FileError{ "word list \"" + fileName + "\": " + error.what() };
    }
}

void listWords(const WordList &list, std::ostream &out)
{
    // As many dice as needed to give every word its own roll.
    std::size_t dice{ 1 };
    for (std::size_t rolls{ 6 }; rolls < list.size(); rolls *= 6)
        ++dice;
    for (std::size_t i{ 0 }; i < list.size(); ++i) {
        std::string roll(dice, '1');
        std::size_t rest{ i };
        for (std::size_t d{ dice }; d-- > 0; rest /= 6)
            roll[d] = static_cast<char>('1' + rest % 6);
        out << roll << '\t' << list[i] << '\n';
    }
}

void printEntropy(std::ostream &err, double bits, bool exact, std::size_t picks, const char *what, std::size_t choices)
{
    // Rounded down, never promise more than there is.
    std::ostringstream number;
    number << std::fixed << std::setprecision(1) << std::floor(bits * 10.0 + 1e-6) / 10.0;
    err << "entropy: " << (exact? "": "at most ") << number.str() << " bits (" << strengthName(strengthOf(bits))
        << "), " << picks << ' ' << what << " out of " << choices << '\n';
}

void generateAll(const Options &options, std::ostream &out, RandomSource &source,
                 const std::function<SecretString(UniformSource &)> &generate)
{
    UniformSampler random{ source };
    for (std::size_t i{ 0 }; i < options.count && out; ++i) {
        SecretString secret{ generate(random) };
        secret.append("\n");
        out.write(secret.view().data(), static_cast<std::streamsize>(secret.size()));
    }
}

} // namespace

int runCli(const std::vector<std::string> &arguments, std::ostream &out, std::ostream &err, RandomSource &source)
{
    try {
        const Options options{ parseArguments(arguments) };

        if (options.help) {
            out << USAGE << HELP;
        } else if (options.version) {
            out << "genxpass " GENX_VERSION "\n";
        } else if (options.listWords) {
            listWords(options.wordListFile? readWordList(*options.wordListFile): WordList::builtIn(), out);
        } else if (!options.passphraseOption.empty()) {
            const WordList list{ options.wordListFile? readWordList(*options.wordListFile): WordList::builtIn() };
            const PassphraseSampler sampler{ list, options.passphrase };
            if (!sampler.isEntropyExact())
                err << "genxpass: note: some words run into each other with this separator, so different draws can "
                       "give the same passphrase. Another separator avoids that.\n";
            if (options.entropy)
                printEntropy(err, sampler.entropyBits(), sampler.isEntropyExact(),
                             options.passphrase.words, options.passphrase.words == 1? "word": "words", list.size());
            generateAll(options, out, source, [&sampler] (UniformSource &random) { return sampler.generate(random); });
        } else {
            const PasswordSampler sampler{ options.password };
            if (options.entropy)
                printEntropy(err, sampler.entropyBits(), true, options.password.length,
                             options.password.length == 1? "character": "characters", sampler.alphabet().size());
            generateAll(options, out, source, [&sampler] (UniformSource &random) { return sampler.generate(random); });
        }

        out.flush();
        if (!out) {
            err << "genxpass: cannot write to standard output\n";
            return EXIT_RUNTIME;
        }
        return EXIT_OK;
    } catch (const UsageError &error) {
        err << "genxpass: " << error.what() << '\n' << USAGE << "Try \"genxpass --help\".\n";
        return EXIT_USAGE;
    } catch (const PolicyError &error) {
        err << "genxpass: " << error.what() << '\n';
        return EXIT_USAGE;
    } catch (const std::exception &error) {
        err << "genxpass: " << error.what() << '\n';
        return EXIT_RUNTIME;
    }
}

} // namespace genx
