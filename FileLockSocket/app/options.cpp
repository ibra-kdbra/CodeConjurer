#include "options.hpp"

#include "filelock/failure.hpp"
#include "filelock/header.hpp"
#include "filelock/names.hpp"

#include <openssl/crypto.h>

#include <charconv>
#include <functional>
#include <limits>
#include <set>
#include <string_view>

namespace filelock::app {
namespace {

[[noreturn]] void fail(const std::string& message) { throw Failure(Reason::Usage, message); }

std::string quoted(std::string_view text) { return "\"" + printable(text) + "\""; }

template <class Number>
Number parseNumber(const std::string& what, const std::string& text, Number low, Number high)
{
    Number value{};
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    if (text.empty() || error == std::errc::invalid_argument || stop != end)
        fail(what + " must be a whole number, not " + quoted(text));
    if (error == std::errc::result_out_of_range || value < low || value > high)
        fail(what + " must be between " + std::to_string(low) + " and " + std::to_string(high) + ", not " +
             printable(text));
    return value;
}

enum CommandSet : unsigned {
    kEncrypt = 1,
    kDecrypt = 2,
    kSend = 4,
    kReceive = 8,
    kInfo = 16,
};

struct CommandSpec {
    std::string_view name;
    Command command;
    CommandSet bit;
    std::vector<std::string_view> operands;
};

const std::vector<CommandSpec>& commandSpecs()
{
    static const std::vector<CommandSpec> specs{
        {"encrypt", Command::Encrypt, kEncrypt, {"IN"}},
        {"decrypt", Command::Decrypt, kDecrypt, {"IN"}},
        {"send", Command::Send, kSend, {"FILE", "HOST:PORT"}},
        {"receive", Command::Receive, kReceive, {"PORT"}},
        {"info", Command::Info, kInfo, {"IN"}},
    };
    return specs;
}

struct OptionSpec {
    std::string_view name;
    std::string_view shortName; // may be empty
    unsigned commands;
    bool takesValue;
    std::function<void(Options&, const std::string&)> apply;
};

const std::vector<OptionSpec>& optionSpecs()
{
    constexpr unsigned withPassword = kEncrypt | kDecrypt | kSend | kReceive;
    static const std::vector<OptionSpec> specs{
        {"--output", "-o", kEncrypt | kDecrypt | kReceive, true,
         [](Options& o, const std::string& v) { o.output = v; }},
        {"--force", "", kEncrypt | kDecrypt | kReceive, false, [](Options& o, const std::string&) { o.force = true; }},
        {"--quiet", "", withPassword, false, [](Options& o, const std::string&) { o.quiet = true; }},
        {"--password-file", "", withPassword, true,
         [](Options& o, const std::string& v) { o.passwordFile = v; }},
        {"--password-fd", "", withPassword, true,
         [](Options& o, const std::string& v) {
             o.passwordFd = parseNumber<int>("--password-fd", v, 0, std::numeric_limits<int>::max());
         }},
        {"--kdf-cost", "", kEncrypt | kSend, true,
         [](Options& o, const std::string& v) {
             o.kdfCost = static_cast<std::uint8_t>(parseNumber<unsigned>("--kdf-cost", v, 14, 20));
         }},
        {"--legacy", "", kDecrypt, false, [](Options& o, const std::string&) { o.legacy = true; }},
        {"--max-kdf-memory", "", kDecrypt | kReceive, true,
         [](Options& o, const std::string& v) {
             o.maxKdfMemoryMiB = parseNumber<std::uint64_t>("--max-kdf-memory", v, 2, 2048);
         }},
        {"--max-size", "", kDecrypt | kReceive, true,
         [](Options& o, const std::string& v) {
             o.maxSize = parseNumber<std::uint64_t>("--max-size", v, 1, std::numeric_limits<std::int64_t>::max());
         }},
        {"--timeout", "", kSend | kReceive, true,
         [](Options& o, const std::string& v) { o.timeoutSeconds = parseNumber<unsigned>("--timeout", v, 1, 86400); }},
        {"--directory", "-d", kReceive, true, [](Options& o, const std::string& v) { o.directory = v; }},
        {"--bind", "", kReceive, true, [](Options& o, const std::string& v) { o.bindAddress = v; }},
        {"--wait", "", kReceive, true,
         [](Options& o, const std::string& v) { o.waitSeconds = parseNumber<unsigned>("--wait", v, 1, 31'536'000); }},
    };
    return specs;
}

const OptionSpec* findOption(std::string_view name)
{
    for (const OptionSpec& spec : optionSpecs())
        if (name == spec.name || (!spec.shortName.empty() && name == spec.shortName))
            return &spec;
    return nullptr;
}

/// Whether an argument in the place of a value is one of our options, which means that the value was forgotten.
/// Other arguments that begin with a dash can be meant as they are, for example as a file name.
bool isOption(const std::string& argument)
{
    return argument == "--" || argument == "--help" || argument == "-h" ||
           findOption(std::string_view(argument).substr(0, argument.find('='))) != nullptr;
}

/// HOST:PORT or [ADDRESS]:PORT.
void parseEndpoint(const std::string& text, Options& options)
{
    const std::size_t colon = text.rfind(':');
    if (colon == std::string::npos)
        fail("the receiver must be given as HOST:PORT, not " + quoted(text));
    std::string host = text.substr(0, colon);
    if (!host.empty() && host.front() == '[' && host.back() == ']')
        host = host.substr(1, host.size() - 2);
    else if (host.find(':') != std::string::npos)
        fail("an IPv6 address needs brackets, as in [::1]:9000");
    if (host.empty() || host.find_first_of("[]") != std::string::npos || host.find('\0') != std::string::npos)
        fail("the receiver must be given as HOST:PORT, not " + quoted(text));
    options.host = host;
    options.port = parseNumber<std::uint16_t>("the port", text.substr(colon + 1), 1, 65535);
}

void requireConsistent(const Options& o, const std::set<std::string_view>& given)
{
    if (o.passwordFile && o.passwordFd)
        fail("--password-file and --password-fd exclude each other");
    if (o.input == "-" && o.passwordFd == 0)
        fail("standard input cannot deliver both the password and the data");
    if (o.legacy && given.count("--max-kdf-memory") != 0)
        fail("--max-kdf-memory has no meaning together with --legacy");
    if (o.legacy && o.input == "-")
        fail("--legacy reads regular files only, not standard input");
    if (o.output && o.output->empty())
        fail("the output name is empty");
    if (o.command == Command::Receive && o.output)
        if (const auto problem = componentProblem(*o.output))
            fail("-o takes a plain file name for \"receive\"; " + quoted(*o.output) + " cannot be used: " + *problem +
                 " (-d chooses the directory)");
}

} // namespace

Options parseOptions(const std::vector<std::string>& arguments)
{
    if (arguments.empty())
        fail("a command is missing");

    Options options;
    const std::string& first = arguments.front();
    if (first == "--help" || first == "-h" || first == "--version") {
        if (arguments.size() > 1)
            fail("unexpected argument " + quoted(arguments[1]) + " after " + first);
        options.command = first == "--version" ? Command::Version : Command::Help;
        return options;
    }
    const CommandSpec* command = nullptr;
    for (const CommandSpec& spec : commandSpecs())
        if (first == spec.name)
            command = &spec;
    if (command == nullptr)
        fail((first.size() > 1 && first[0] == '-' ? "a command must come before the option "
                                                   : "unknown command ") +
             quoted(first.substr(0, first.find('='))));
    options.command = command->command;

    std::vector<std::string> operands;
    std::set<std::string_view> given;
    bool help = false;
    for (std::size_t i = 1; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--") {
            operands.insert(operands.end(), arguments.begin() + static_cast<std::ptrdiff_t>(i) + 1, arguments.end());
            break;
        }
        if (argument.size() < 2 || argument[0] != '-') {
            operands.push_back(argument);
            continue;
        }
        // Split "--name=value" and "-oVALUE". Whatever follows the name may be a secret typed in the wrong place,
        // so messages show the name only.
        const bool isLong = argument[1] == '-';
        const std::size_t nameEnd = isLong ? argument.find('=') : 2;
        const std::string name = argument.substr(0, nameEnd);
        const bool attached = nameEnd != std::string::npos && nameEnd < argument.size();
        if (name == "--help" || name == "-h") {
            if (attached)
                fail(name + " takes no value");
            help = true;
            continue;
        }
        if (name == "--password" || name == "-p")
            fail("a password is not accepted as an argument, because other users can see the arguments of a running "
                 "program; use the prompt, --password-file or --password-fd");
        const OptionSpec* spec = findOption(name);
        if (spec == nullptr)
            fail("unknown option " + quoted(name));
        if ((spec->commands & command->bit) == 0)
            fail("the option " + name + " does not apply to \"" + std::string(command->name) + "\"");
        if (!given.insert(spec->name).second)
            fail("the option " + name + " is given twice");
        std::string value;
        if (spec->takesValue) {
            if (attached)
                value = argument.substr(isLong ? nameEnd + 1 : nameEnd);
            else if (i + 1 < arguments.size() && !isOption(arguments[i + 1]))
                value = arguments[++i];
            else
                fail("the option " + name + " needs a value; one that looks like an option is written as " +
                     std::string(spec->name) + "=VALUE");
        } else if (attached) {
            fail("the option " + name + " takes no value");
        }
        spec->apply(options, value);
    }
    if (help) {
        options.command = Command::Help;
        return options;
    }

    if (operands.size() < command->operands.size())
        fail("\"" + std::string(command->name) + "\" needs " + std::string(command->operands[operands.size()]));
    if (operands.size() > command->operands.size())
        fail("unexpected argument " + quoted(operands[command->operands.size()]));
    if (options.command == Command::Receive)
        options.port = parseNumber<std::uint16_t>("the port", operands[0], 0, 65535);
    else
        options.input = operands[0];
    if (options.command == Command::Send)
        parseEndpoint(operands[1], options);
    requireConsistent(options, given);
    return options;
}

std::string helpText()
{
    return R"(Usage:
  filelock encrypt IN [-o OUT]            write an encrypted container, default IN.fls
  filelock decrypt IN [-o OUT]            restore the content, default IN without .fls
  filelock decrypt --legacy IN [-o OUT]   the same for a file of the old format (.ufsec)
  filelock send FILE HOST:PORT            deliver FILE to a waiting receiver
  filelock receive PORT [-d DIR]          wait for one file and store it in DIR
  filelock info IN                        show the public header fields of a container
  filelock --help | --version

IN and FILE may be "-" for standard input. IPv6: [ADDRESS]:PORT. Port 0 lets the system choose.

Output (encrypt, decrypt, receive):
  -o, --output NAME         name of the result; for receive, used in place of the offered name
      --force               replace an existing file
Password (prompt on the terminal unless one of these is given):
      --password-file FILE  first line of FILE
      --password-fd N       first line read from the open descriptor N
Creating (encrypt, send):
      --kdf-cost N          work for deriving the key, 14 to 20, default 17; one more doubles time and memory
Reading (decrypt, receive):
      --max-kdf-memory MIB  refuse containers that need more memory for the key, default 256
      --max-size BYTES      refuse more content; default for receive 16 GiB, for decrypt none
Network (send, receive):
      --timeout SECONDS     how long one chunk of data may take, default 60; waiting for the answer to a
                            complete file ends after twice that time, a shorter value also limits the greeting
  -d, --directory DIR       receive: where the file is stored, default "."
      --bind ADDRESS        receive: listen on this address only
      --wait SECONDS        receive: how long to wait for a sender, default without limit
General:
      --quiet               no progress and no report of success; warnings and errors remain
      --                    end of the options

Exit codes: 0 success, 1 input/output or system error, 2 wrong usage, 3 wrong password or
refused data, 4 output exists, 5 network error, 6 the other side reported a failure.
)";
}

std::string versionText()
{
    return "filelock " FILELOCK_VERSION " (container format " + std::to_string(kFormatVersion) + ", " +
           OpenSSL_version(OPENSSL_VERSION) + ")\n";
}

} // namespace filelock::app
