#include "report/text_report.hpp"

#include <algorithm>
#include <array>

#include "model/units.hpp"
#include "term/text.hpp"

namespace report {
namespace {

using model::duration_text;
using model::memory_text;
using model::percent_text;

std::string or_unknown(const std::string& text) { return text.empty() ? model::unknown : term::visible(text); }

std::string percent_with_sign(std::optional<double> percent) {
    return percent ? percent_text(percent) + "%" : model::unknown;
}

// "Label     value                      Label   value"
std::string pair_line(const char* left_label, const std::string& left, const char* right_label, const std::string& right) {
    return term::pad_right(left_label, 10) + term::pad_right(left, 26) + " " + term::pad_right(right_label, 8) + right +
           "\n";
}

std::string amount(std::optional<std::uint64_t> used, std::optional<std::uint64_t> total) {
    const auto share = model::share(used, total);
    return model::amount_text(used, total) + (share ? " (" + percent_with_sign(share) + ")" : "");
}

}  // namespace

std::string text_report(const model::Snapshot& snapshot, const std::vector<std::size_t>& positions,
                        const TextSettings& settings) {
    std::string cpu = percent_with_sign(snapshot.cpu_percent);
    if (!snapshot.cores.empty()) {
        cpu += "  (" + std::to_string(snapshot.cores.size()) + (snapshot.cores.size() == 1 ? " core)" : " cores)");
    }
    const std::string swap = snapshot.swap_total == std::uint64_t{0} ? "none" : amount(snapshot.swap_used, snapshot.swap_total);

    std::string out;
    out += pair_line("Host", or_unknown(snapshot.host), "OS", or_unknown(snapshot.system_name));
    out += pair_line("Kernel", or_unknown(snapshot.kernel), "Up", duration_text(snapshot.uptime));
    out += pair_line("CPU", cpu, "Load", model::load_text(snapshot.load));
    out += pair_line("Memory", amount(snapshot.memory_used, snapshot.memory_total), "Swap", swap);
    out += "Processes " + std::to_string(snapshot.processes.size()) + ", running " + std::to_string(snapshot.running) + "\n";
    if (snapshot.core_limit || snapshot.memory_limit) {
        out += "Limits   ";
        if (snapshot.core_limit) out += " " + model::cores_text(*snapshot.core_limit);
        if (snapshot.core_limit && snapshot.memory_limit) out += ",";
        if (snapshot.memory_limit) out += " " + amount(snapshot.memory_limit_used, snapshot.memory_limit) + " of memory";
        out += "\n";
    }
    if (settings.per_core) {
        for (const auto& [number, percent] : snapshot.cores) {
            out += term::pad_right("Core " + std::to_string(number), 10) + percent_with_sign(percent) + "\n";
        }
    }
    out += "\n";

    constexpr std::size_t columns = 8;
    using Row = std::array<std::string, columns>;
    std::vector<Row> rows{{"PID", "USER", "S", "CPU%", "MEM", "MEM%", "TIME", "AGE"}};
    for (const std::size_t position : positions) {
        const model::Process& process = snapshot.processes[position];
        rows.push_back({std::to_string(process.identity.number), or_unknown(process.user),
                        process.state ? term::visible(std::string(1, *process.state)) : model::unknown,
                        percent_text(process.cpu_percent), memory_text(process.resident),
                        percent_text(process.memory_percent), duration_text(process.cpu_seconds),
                        duration_text(process.age_seconds)});
    }
    std::array<int, columns> widths{7, 8, 1, 5, 6, 5, 8, 8};
    for (const Row& row : rows) {
        for (std::size_t column = 0; column < columns; ++column) {
            widths[column] = std::max(widths[column], term::width_of(row[column]));
        }
    }
    for (std::size_t line = 0; line < rows.size(); ++line) {
        for (std::size_t column = 0; column < columns; ++column) {
            const bool to_the_left = column == 1 || column == 2;
            out += (to_the_left ? term::pad_right : term::pad_left)(rows[line][column], widths[column]) + " ";
        }
        out += line == 0 ? "COMMAND" : or_unknown(snapshot.processes[positions[line - 1]].command);
        out += "\n";
    }
    if (settings.utf8) return out;

    // The line breaks between the lines are no text from outside, so the lines are converted one by one.
    std::string ascii;
    for (std::size_t begin = 0; begin < out.size();) {
        const std::size_t end = out.find('\n', begin);
        ascii += term::to_ascii(std::string_view(out).substr(begin, end - begin)) + "\n";
        begin = end + 1;
    }
    return ascii;
}

}  // namespace report
