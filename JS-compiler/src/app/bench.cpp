#include "app/bench.h"

#include "app/files.h"
#include "base/fault.h"
#include "bytecode/compiler.h"
#include "run/run.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <sstream>
#include <unistd.h>

namespace jsteps {

namespace {

struct Sample {
    std::string name;
    std::string text;
};

const std::vector<Sample>& builtInPrograms() {
    static const std::vector<Sample> kPrograms = {
        {"calls", R"js(
function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
console.log(fib(27));
)js"},
        {"loops", R"js(
let sum = 0;
for (let i = 1; i <= 1500; i++) {
  for (let j = 1; j <= 1000; j++) sum = (sum + i * j) % 1000003;
}
console.log(sum);
)js"},
        {"closures", R"js(
function counter() { let n = 0; return () => ++n; }
let sum = 0;
for (let i = 0; i < 3000; i++) {
  const next = counter();
  for (let j = 0; j < 100; j++) sum += next();
}
console.log(sum);
)js"},
        {"text", R"js(
let text = '';
for (let i = 0; i < 100000; i++) text += String.fromCharCode(97 + i % 26);
const seen = {};
for (const c of text) seen[c] = (seen[c] || 0) + 1;
let joined = [];
for (let i = 0; i < 50000; i++) joined.push(`${i}:${text[i]}`);
console.log(text.length, seen.a, joined.join(',').length, text.split('a').length);
)js"},
        {"properties", R"js(
function Vector(x, y, z) { this.x = x; this.y = y; this.z = z; }
Vector.prototype.plus = function (o) { return new Vector(this.x + o.x, this.y + o.y, this.z + o.z); };
let at = new Vector(0, 0, 0);
const step = new Vector(1, 2, 3);
for (let i = 0; i < 200000; i++) at = at.plus(step);
console.log(at.x, at.y, at.z);
)js"},
        {"sorting", R"js(
const list = [];
let state = 1;
for (let i = 0; i < 30000; i++) { state = state * 16807 % 2147483647; list.push(state); }
list.sort((a, b) => a - b);
let wrong = 0;
for (let i = 1; i < list.length; i++) if (list[i - 1] > list[i]) wrong++;
console.log(wrong, list[0], list[list.length - 1]);
)js"},
        {"sieve", R"js(
const size = 300000, composite = [];
for (let i = 0; i <= size; i++) composite.push(false);
let count = 0;
for (let i = 2; i <= size; i++) {
  if (composite[i]) continue;
  count++;
  for (let j = i * i; j <= size; j += i) composite[j] = true;
}
console.log(count);
)js"},
    };
    return kPrograms;
}

// Median and extremes in milliseconds.
struct Timing {
    std::vector<double> rounds;
    std::string output;
    bool worked = true;

    double median() {
        std::sort(rounds.begin(), rounds.end());
        const std::size_t half = rounds.size() / 2;
        return rounds.size() % 2 != 0 ? rounds[half] : (rounds[half - 1] + rounds[half]) / 2;
    }
};

using Work = std::function<bool(Output&, Output&)>;

Timing measure(unsigned rounds, const Work& work) {
    Timing timing;
    for (unsigned i = 0; i < rounds && timing.worked; ++i) {
        TextOutput output;
        TextOutput messages;
        const auto start = std::chrono::steady_clock::now();
        timing.worked = work(output, messages);
        const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - start;
        timing.rounds.push_back(spent.count());
        timing.output = output.text() + messages.text();
    }
    return timing;
}

// A file with the given content that is gone at the end of a block.
class TemporaryFile {
public:
    explicit TemporaryFile(const std::string& content) {
        const int file = ::mkstemp(path.data());
        if (file < 0) {
            throw FileError(std::string("cannot make a temporary file in /tmp: ") + std::strerror(errno));
        }
        ::close(file);
        try {
            writeFile(path, content);
        } catch (...) {
            ::unlink(path.c_str());
            throw;
        }
    }
    ~TemporaryFile() { ::unlink(path.c_str()); }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    std::string path = "/tmp/jsteps-bench-XXXXXX";
};

// Runs the program in node, which measures itself, so that its start does not
// count. The first line of the answer holds the times.
Timing measureNode(unsigned rounds, const std::string& text) {
    const TemporaryFile file(text);
    const std::string command =
        "node -e 'const lines = []; console.log = (...a) => lines.push(require(\"util\").format(...a));"
        "const run = new (require(\"vm\").Script)(`\"use strict\"; {` + "
        "require(\"fs\").readFileSync(process.argv[1], \"utf8\") + `\n}`); const times = [];"
        "for (let i = 0; i < " + std::to_string(rounds) + "; i++) { lines.length = 0; const t = performance.now();"
        "run.runInThisContext(); times.push(performance.now() - t); }"
        "process.stdout.write([times.join(\" \"), ...lines, \"\"].join(\"\\n\"));' " + file.path + " 2>/dev/null";
    Timing timing;
    std::string answer;
    if (FILE* pipe = ::popen(command.c_str(), "r")) {
        char block[4096];
        while (const std::size_t count = std::fread(block, 1, sizeof block, pipe)) {
            answer.append(block, count);
        }
        timing.worked = ::pclose(pipe) == 0;
    } else {
        timing.worked = false;
    }
    const std::size_t end = answer.find('\n');
    if (!timing.worked || end == std::string::npos) {
        timing.worked = false;
        return timing;
    }
    std::istringstream times(answer.substr(0, end));
    for (double value = 0; times >> value;) {
        timing.rounds.push_back(value);
    }
    timing.output = answer.substr(end + 1);
    timing.worked = !timing.rounds.empty();
    return timing;
}

std::string cell(Timing& timing) {
    if (!timing.worked) {
        return "failed";
    }
    const double median = timing.median();
    char text[64];
    std::snprintf(text, sizeof text, "%.1f (%.1f-%.1f)", median, timing.rounds.front(), timing.rounds.back());
    return text;
}

std::string padded(std::string text, std::size_t width) {
    if (text.size() < width) {
        text.resize(width, ' ');
    }
    return text + "  ";
}

}  // namespace

bool runBench(const CommandLine& line, std::shared_ptr<const SourceText>& current) {
    std::vector<Sample> samples;
    for (const std::string& file : line.files) {
        samples.push_back({shownName(file), readFile(file, line.run.maxMemory)});
    }
    if (samples.empty()) {
        samples = builtInPrograms();
    }
    std::size_t width = 10;
    for (const Sample& sample : samples) {
        width = std::max(width, sample.name.size());
    }
    FileOutput table(STDOUT_FILENO, "standard output", true);
    table.write("milliseconds, median (fastest-slowest) of " + std::to_string(line.rounds) + " rounds\n" +
                padded("program", width) + padded("interpreter", 22) + padded("virtual machine", 22) +
                (line.node ? padded("node", 22) : "") + "result\n");
    bool good = true;
    for (const Sample& sample : samples) {
        const auto source = std::make_shared<const SourceText>(sample.name, sample.text);
        current = source;
        const std::unique_ptr<SyntaxTree> tree = parseProgram(source);
        const Program program = compileProgram(*tree);
        Timing walked = measure(line.rounds, [&](Output& output, Output& messages) {
            return interpret(*tree, line.run, output, messages);
        });
        Timing compiled = measure(line.rounds, [&](Output& output, Output& messages) {
            return execute(program, source.get(), line.run, output, messages);
        });
        std::string row = padded(sample.name, width) + padded(cell(walked), 22) + padded(cell(compiled), 22);
        const bool works = walked.worked && compiled.worked;
        bool same = walked.worked == compiled.worked && walked.output == compiled.output;
        if (line.node) {
            Timing node = measureNode(line.rounds, sample.text);
            row += padded(cell(node), 22);
            same = same && (!works || !node.worked || node.output == compiled.output);
        }
        table.write(row + (!same ? "DIFFERENT\n" : works ? "same\n" : "ends with an error\n"));
        good = good && same && works;
    }
    table.flush();
    return good;
}

}  // namespace jsteps
