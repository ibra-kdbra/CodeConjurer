// The commands that read a bank of OPL instruments.
#include <algorithm>
#include <utility>

#include "formats/banks.hpp"
#include "formats/music.hpp"
#include "formats/opl_files.hpp"
#include "model/text.hpp"
#include "tools/run.hpp"

namespace fm {
namespace {

bool isIbk(const std::string& tool) { return tool.compare(0, 3, "ibk") == 0; }
std::string bankWord(const std::string& tool) { return isIbk(tool) ? "IBK" : "BNK"; }

std::vector<Option> withBankOptions(const std::string& tool, std::vector<Option> options, const std::string& firstHelp) {
    const std::vector<Option> common = {
        {"list", 'l', "", "show the instruments of the bank; nothing is converted"},
        {"select", 's', "LIST", "only these: numbers, ranges or names, \"0-15,40,flute\""},
        {"all", 'a', "", isIbk(tool) ? "no effect; this kind of bank has no free records" : "also the records that are marked as free"},
        {"melodic-only", 'm', "", "leave out percussive instruments"},
        {"first", 0, "NUMBER", firstHelp},
    };
    options.insert(options.end(), common.begin(), common.end());
    return options;
}

std::string lowered(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

// The records of `list`: 1 as a part of a range, 2 by its own number or name.
std::vector<char> parseSelection(const std::string& list, const Bank& bank) {
    std::vector<char> chosen(bank.instruments.size(), 0);
    const auto byName = [&](const std::string& name) {
        bool found = false;
        for (std::size_t i = 0; i < bank.instruments.size(); ++i)
            if (!name.empty() && lowered(bank.instruments[i].name) == lowered(name)) {
                chosen[i] = 2;
                found = true;
            }
        return found;
    };
    // A name can contain a comma.
    if (list.find(',') != std::string::npos && byName(list)) return chosen;
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    const auto numberOf = [](const std::string& text) {
        if (text.empty() || text.size() > 9 || text.find_first_not_of("0123456789") != std::string::npos) return kNone;
        return static_cast<std::size_t>(std::stoul(text));
    };
    for (std::size_t start = 0; start <= list.size();) {
        const std::size_t end = std::min(list.find(',', start), list.size());
        const std::string item = list.substr(start, end - start);
        start = end + 1;
        const std::size_t dash = item.find('-');
        const std::size_t first = numberOf(item.substr(0, dash));
        const std::size_t last = dash == std::string::npos ? first : numberOf(item.substr(dash + 1));
        const bool isRange = dash != std::string::npos && first != kNone && last != kNone;
        if (isRange && first > last) throw UsageError("--select: the range " + item + " is empty");
        if (first != kNone && last != kNone && first < chosen.size()) {
            for (std::size_t i = first; i <= std::min(last, chosen.size() - 1); ++i) chosen[i] = std::max<char>(chosen[i], isRange ? 1 : 2);
        } else if (!byName(item)) {
            throw UsageError("--select: there is no instrument \"" + withoutCharacters(item, "") + "\"; the bank has " + std::to_string(chosen.size()) +
                             (chosen.size() == 1 ? " record" : " records") + ", and the numbers begin with 0");
        }
    }
    return chosen;
}

std::string listBank(const Bank& bank, const std::vector<char>& chosen) {
    const auto padded = [](const std::string& text, std::size_t width) {
        const std::size_t characters = static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }));
        return text + std::string(width - std::min(width, characters), ' ');
    };
    std::string text = "   No  Name       In use  Kind\n";
    for (std::size_t i = 0; i < bank.instruments.size(); ++i) {
        if (chosen[i] == 0) continue;
        const Instrument& instrument = bank.instruments[i];
        const std::string number = std::to_string(instrument.number);
        text += std::string(5 - std::min<std::size_t>(5, number.size()), ' ') + number + "  " + padded(instrument.name, 9) + "  " +
                (instrument.used ? "yes   " : "no    ") + "  " + kindOf(instrument) + "\n";
    }
    return text;
}

// The part of the work that is the same for all of these commands.
class BankRun : public Run {
public:
    using Run::Run;

    const std::string& input() const { return line().operands().front(); }

    // The chosen instruments. If there is only the list to show, it is in `outputs`.
    Bank read(Outputs& outputs) {
        const std::string data = readInput(input(), streams());
        const Bank bank = about(input(), [&] { return isIbk(name()) ? readIbk(data, report()) : readBnk(data, report()); });
        std::vector<char> chosen(bank.instruments.size(), 1);
        if (line().has("select")) chosen = parseSelection(line().value("select"), bank);
        if (line().has("list")) {
            outputs.add("-", listBank(bank, chosen));
            return {};
        }
        Bank result;
        std::size_t inUse = 0;
        for (std::size_t i = 0; i < bank.instruments.size(); ++i) {
            const Instrument& instrument = bank.instruments[i];
            inUse += instrument.used ? 1 : 0;
            if (chosen[i] == 0 || (instrument.percussive && line().has("melodic-only"))) continue;
            if (instrument.used || line().has("all")) result.instruments.push_back(instrument);
            else if (chosen[i] == 2) report().loss("are marked as free and left out (--all takes them)", nameOf(instrument));
        }
        const std::size_t converted = result.instruments.size();
        if (converted == 0) report().hint("there is no instrument to convert");
        summarize(std::to_string(bank.instruments.size()) + (bank.instruments.size() == 1 ? " record, " : " records, ") + std::to_string(inUse) + " in use, " + std::to_string(converted) +
                  " converted, " + std::to_string(bank.instruments.size() - converted) + " skipped");
        return result;
    }

    bool onlyLists() const { return line().has("list"); }
    int first(unsigned long long largest) const {
        return line().has("first") ? static_cast<int>(parseNumber(line().value("first"), "--first", 0, largest)) : 0;
    }
    // Without --list, `least` operands are necessary; with it, there is no output.
    void needOperands(std::size_t least, const std::string& missing) const {
        const std::size_t count = line().operands().size();
        if (onlyLists() && count > 1) throw UsageError("--list writes no file, so \"" + line().operands()[1] + "\" is one argument too many");
        if (!onlyLists() && count < least) throw UsageError(missing);
    }
};

MusicTarget parseTarget(const std::string& text) {
    std::string known;
    for (const MusicTargetName& each : musicTargets()) {
        if (text == each.word || text == std::to_string(each.mode)) return each.target;
        known += (known.empty() ? "" : ", ") + std::to_string(each.mode) + " " + each.word;
    }
    throw UsageError("there is no mode \"" + text + "\"; the modes are " + known);
}

} // namespace

int bankToMusic(const std::string& name, const std::vector<std::string>& arguments, Streams& streams) {
    const std::string bankName = bankWord(name);
    Description description;
    description.usage = {bankName + " [TEXT [MODE]] [OPTIONS]", bankName + " --list"};
    description.text = "Writes the instruments of an " + std::string(isIbk(name) ? "Creative bank (.IBK)" : "AdLib bank (.BNK)") +
                       " as definitions for a music language.\n"
                       "\"-\" is the standard input or output; without TEXT, the result goes there as well.\n\nModes (the first one is used if none is given):";
    for (const MusicTargetName& each : musicTargets())
        description.text += "\n  " + std::to_string(each.mode) + "  " + each.word + std::string(12 - each.word.size(), ' ') + each.description;
    description.options = withBankOptions(name,
                                          {{"to", 't', "MODE", "the mode, by its number or its word"},
                                           {"split", 0, "", "if there are more than 256 instruments, write several files:\nsong.txt becomes song-1.txt, song-2.txt, ..."}},
                                          "number of the first instrument, 0 to 255 (default 0)");
    description.example = std::string(isIbk(name) ? "demo.ibk" : "demo.bnk") + " demo.txt --to sion-opm";
    description.mostOperands = 3;
    BankRun run(name, description, arguments, streams);
    if (run.isAnswered()) return 0;

    run.needOperands(1, "");
    if (run.line().has("to") && run.line().operands().size() > 2) throw UsageError("the mode is given twice, as an argument and with --to");
    const MusicTarget target = parseTarget(run.line().value("to", run.operand(2, "1")));
    const int first = run.first(kMostMusicInstruments - 1);
    const std::string output = run.operand(1, "-");
    const bool split = run.line().has("split");
    if (split && output == "-") throw UsageError("--split needs the name of an output file");

    Outputs outputs;
    const Bank bank = run.read(outputs);
    if (run.onlyLists()) return run.finish(run.input(), outputs);
    const std::size_t each = static_cast<std::size_t>(kMostMusicInstruments - first);
    const std::size_t count = bank.instruments.size();
    if (count > each && !split)
        throw FileError(titleOf(run.input()) + ": " + std::to_string(count) + " instruments from number " + std::to_string(first) +
                        " on are too many, because the numbers end with 255; choose some with --select, or write several files with --split");
    const std::string title = titleOf(run.input());
    if (count <= each) {
        outputs.add(output, writeMusic(bank, target, title, first, run.report()));
        return run.finish(run.input(), outputs);
    }
    const std::size_t files = (count + each - 1) / each;
    const std::size_t slash = output.find_last_of("/\\");
    const std::size_t dot = output.find_last_of('.');
    const std::size_t cut = dot == std::string::npos || dot == 0 || (slash != std::string::npos && dot <= slash + 1) ? output.size() : dot;
    for (std::size_t i = 0; i < files; ++i) {
        Bank part;
        part.instruments.assign(bank.instruments.begin() + static_cast<std::ptrdiff_t>(i * each),
                                bank.instruments.begin() + static_cast<std::ptrdiff_t>(std::min(count, (i + 1) * each)));
        std::string number = std::to_string(i + 1);
        number.insert(0, std::to_string(files).size() - number.size(), '0');
        outputs.add(output.substr(0, cut) + "-" + number + output.substr(cut), writeMusic(part, target, title, first, run.report()));
    }
    return run.finish(run.input(), outputs);
}

int bankToOpl(const std::string& name, const std::vector<std::string>& arguments, Streams& streams) {
    const std::string bankName = bankWord(name);
    Description description;
    description.usage = {bankName + " OUTPUT [OPTIONS]", bankName + " --list"};
    description.text = "Writes the instruments of an " + std::string(isIbk(name) ? "Creative bank (.IBK)" : "AdLib bank (.BNK)") +
                       " as a bank for the OPL3 MIDI drivers of\nWindows (.OP3), or as a C header with the same data. \"-\" is the standard input or output.";
    description.options = withBankOptions(name, {{"header", 0, "", "write a C header; -header means the same"}},
                                          "with --header: number of the first instrument in gbPercMap\n(default 0)");
    description.example = isIbk(name) ? "demo.ibk demo.h --header" : "demo.bnk demo.op3";
    description.mostOperands = 2;
    BankRun run(name, description, arguments, streams);
    if (run.isAnswered()) return 0;

    run.needOperands(2, "the name of the output is missing");
    const bool header = run.line().has("header");
    if (run.line().has("first") && !header) throw UsageError("--first needs --header, because .OP3 has no numbers");
    const int first = run.first(127);

    Outputs outputs;
    const Bank bank = run.read(outputs);
    if (!run.onlyLists())
        outputs.add(run.operand(1), Run::about(run.input(), [&] {
                        return header ? writeOplHeader(bank, titleOf(run.input()), first, run.report()) : writeOp3(bank, run.report());
                    }));
    return run.finish(run.input(), outputs);
}

int bankToSbi(const std::string& name, const std::vector<std::string>& arguments, Streams& streams) {
    const std::string bankName = bankWord(name);
    const std::string example = isIbk(name) ? "demo.ibk" : "demo.bnk";
    Description description;
    description.usage = {bankName + " [DIRECTORY] [OPTIONS]", bankName + " --list"};
    description.text = "Writes each instrument of an " + std::string(isIbk(name) ? "Creative bank (.IBK)" : "AdLib bank (.BNK)") +
                       " as a file of its own for Sound Blaster programs\n(.SBI). The files are " + example + "_0.sbi, " + example +
                       "_1.sbi and so on, next to the bank or in DIRECTORY,\nwith the numbers of the records. \"-\" reads the bank from the standard input.";
    description.options = withBankOptions(name, {{"by-name", 'n', "", "call the files 003-FLUTE.sbi, with number and name"}},
                                          "count the files from this number on");
    description.example = example + " sounds --by-name";
    description.mostOperands = 2;
    BankRun run(name, description, arguments, streams);
    if (run.isAnswered()) return 0;

    run.needOperands(1, "");
    const int first = run.first(1000000);
    const std::string directory = run.operand(1, run.input() == "-" ? "" : directoryOf(run.input()));
    if (run.line().operands().size() > 1 && directory.empty()) throw UsageError("the name of the directory is empty");
    if (run.operand(1) == "-") throw UsageError("the instruments cannot go to the standard output, because each one is a file");
    if (!run.onlyLists() && !directory.empty() && !isDirectory(directory)) throw FileError(directory + ": there is no such directory");

    Outputs outputs;
    const Bank bank = run.read(outputs);
    if (run.onlyLists()) return run.finish(run.input(), outputs);
    const auto numberOf = [&](std::size_t i) { return run.line().has("first") ? first + static_cast<int>(i) : bank.instruments[i].number; };
    const std::size_t width = bank.instruments.empty() ? 3 : std::max<std::size_t>(3, std::to_string(numberOf(bank.instruments.size() - 1)).size());
    for (std::size_t i = 0; i < bank.instruments.size(); ++i) {
        const Instrument& instrument = bank.instruments[i];
        std::string file = std::to_string(numberOf(i));
        if (run.line().has("by-name")) {
            file.insert(0, width - file.size(), '0');
            // These are not allowed on at least one of Linux, macOS and Windows.
            const std::string part = withoutCharacters(instrument.name, "<>:\"/\\|?*");
            if (!part.empty()) file += "-" + part;
        } else {
            file = fileNameOf(run.input()) + "_" + file;
        }
        outputs.add(joinPath(directory, file + ".sbi"), writeSbi(instrument, run.report()));
    }
    return run.finish(run.input(), outputs);
}

} // namespace fm
