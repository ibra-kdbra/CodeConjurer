// The commands for tables, for instruments of the PC-98, and for the examples.
#include <algorithm>

#include "formats/banks.hpp"
#include "formats/opn.hpp"
#include "formats/patch_table.hpp"
#include "model/demo.hpp"
#include "model/text.hpp"
#include "tools/run.hpp"

namespace fm {
namespace {

// The number of the line that follows `text`.
int lineBehind(const std::string& text) {
    int line = 1;
    for (std::size_t i = 0; i < text.size(); ++i) line += text[i] == '\n' || (text[i] == '\r' && (i + 1 == text.size() || text[i + 1] != '\n')) ? 1 : 0;
    return line;
}

std::string plural(std::size_t count, const std::string& word) { return std::to_string(count) + " " + word + (count == 1 ? "" : "s"); }

} // namespace

int tableToList(const std::string& name, const std::vector<std::string>& arguments, Streams& streams) {
    Description description;
    description.usage = {"CSV [OPTIONS]"};
    description.text = "Makes the list of patches for a MIDI sequencer, in the form of an INI file, from a table with\n"
                       "the columns Type, Bank, Number, Name, MSB, LSB, PC, Category. If the first line holds the names\n"
                       "of the columns, their order is free, and only Type, Bank, Name, MSB, LSB and PC are necessary.\n"
                       "\"-\" is the standard input.";
    description.options = {
        {"output", 'o', "FILE", "write to this file instead of the standard output"},
        {"prefix", 0, "TEXT", "words in front of the names of the sets\n(default \"General MIDI Level 2\")"},
        {"encoding", 0, "NAME", "encoding of the table, for example windows-1252, cp437, utf-16\n(default utf-8)"},
        {"skip-bad", 0, "", "leave out lines that cannot be used"},
    };
    description.example = "demo.csv -o patches.ini";
    Run run(name, description, arguments, streams);
    if (run.isAnswered()) return 0;

    const std::string input = run.operand(0);
    const std::string encoding = run.line().value("encoding", "utf-8");
    const std::string data = readInput(input, streams);
    std::string text;
    try {
        text = toUtf8(data, encoding);
    } catch (const UnknownEncoding&) {
        throw UsageError("the encoding \"" + withoutCharacters(encoding, "") + "\" is not known");
    } catch (const InvalidText& error) {
        throw FileError(titleOf(input) + ": line " + std::to_string(lineBehind(error.before)) + " has bytes that are not " + encoding +
                        "; --encoding NAME reads other encodings, for example windows-1252");
    }
    TableSummary summary;
    const std::vector<PatchSet> sets = Run::about(input, [&] { return readPatchTable(text, run.line().has("skip-bad"), run.report(), summary); });
    if (sets.empty()) run.report().hint("the table has no patches");
    std::size_t banks = 0;
    std::size_t patches = 0;
    for (const PatchSet& set : sets) {
        banks += set.banks.size();
        for (const PatchBank& bank : set.banks) patches += bank.patches.size();
    }
    run.summarize(plural(static_cast<std::size_t>(summary.rows), "line") + " used, " + std::to_string(summary.bad) + " left out, " +
                  plural(sets.size(), "set") + ", " + plural(banks, "bank") + ", " + std::to_string(patches) + (patches == 1 ? " patch" : " patches"));
    Outputs outputs;
    outputs.add(run.line().value("output", "-"), writePatchList(sets, run.line().value("prefix", "General MIDI Level 2")));
    return run.finish(input, outputs);
}

int dumpOpn(const std::string& name, const std::vector<std::string>& arguments, Streams& streams) {
    Description description;
    description.usage = {"FILE [OPTIONS]"};
    description.text = "Reads FM instruments that were cut out of the driver for OPN sound boards of the PC-98 (64 bytes\n"
                       "each) and writes them for the synthesiser FMMIDI or the plug-in VOPM. Without --fmmidi, --opm and\n"
                       "--list, programs.txt for FMMIDI is written into the current directory. \"-\" is the standard input\n"
                       "or output.";
    description.options = {
        {"fmmidi", 0, "FILE", "write the programs for FMMIDI to this file"},
        {"opm", 0, "FILE", "write the instruments for VOPM to this file (.OPM)"},
        {"crlf", 0, "", "with --opm: end lines like Windows does"},
        {"list", 'l', "", "show the instruments"},
        {"offset", 0, "N", "position of the first instrument in the file, 8192 or 0x2000"},
        {"count", 0, "N", "number of instruments (default: all, but at most 128)"},
    };
    description.example = "demo.bin --opm demo.opm";
    Run run(name, description, arguments, streams);
    if (run.isAnswered()) return 0;

    const std::string input = run.operand(0);
    const CommandLine& line = run.line();
    const unsigned long long offset = line.has("offset") ? parseNumber(line.value("offset"), "--offset", 0, kLargestInput, true) : 0;
    const unsigned long long count = line.has("count") ? parseNumber(line.value("count"), "--count", 1, kLargestInput / kPc98Record) : 0;
    if (line.has("crlf") && !line.has("opm")) throw UsageError("--crlf needs --opm");
    const std::string data = readInput(input, streams);
    const std::vector<OpnInstrument> instruments = Run::about(input, [&] { return readPc98(data, offset, count, run.report()); });
    Outputs outputs;
    if (line.has("list")) outputs.add("-", listOpn(instruments));
    if (line.has("opm"))
        outputs.add(line.value("opm"),
                    Run::about(input, [&] { return writeVopm(instruments, titleOf(input), line.has("crlf"), run.report()); }));
    if (line.has("fmmidi") || (!line.has("opm") && !line.has("list")))
        outputs.add(line.value("fmmidi", "programs.txt"), writeFmmidi(instruments, run.report()));
    run.summarize(plural(instruments.size(), "instrument") + " converted");
    return run.finish(input, outputs);
}

int makeDemo(const std::string& name, const std::vector<std::string>& arguments, Streams& streams) {
    Description description;
    description.usage = {"KIND FILE"};
    description.text = "Writes a small example to try the other commands with. \"-\" is the standard output. The kinds:\n"
                       "  bnk   AdLib bank with nine instruments and a free record\n"
                       "  ibk   Creative bank with the same instruments\n"
                       "  pc98  three instruments in the form of the PC-98 driver\n"
                       "  csv   table of patches";
    description.example = "bnk demo.bnk";
    description.leastOperands = 2;
    description.mostOperands = 2;
    Run run(name, description, arguments, streams);
    if (run.isAnswered()) return 0;

    const std::string kind = run.operand(0);
    std::string data;
    if (kind == "bnk") data = writeBnk(demoBank());
    else if (kind == "ibk") data = writeIbk(demoBank());
    else if (kind == "pc98") data = demoPc98();
    else if (kind == "csv") data = demoTable();
    else throw UsageError("there is no kind \"" + withoutCharacters(kind, "") + "\"; the kinds are bnk, ibk, pc98 and csv");
    Outputs outputs;
    outputs.add(run.operand(1), data);
    return run.finish("", outputs);
}

} // namespace fm
