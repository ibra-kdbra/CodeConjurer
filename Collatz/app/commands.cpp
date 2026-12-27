#include "commands.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <deque>
#include <new>
#include <optional>
#include <string>
#include <utility>

#include "hailstone/number_text.hpp"
#include "hailstone/random_start.hpp"
#include "output.hpp"
#include "stop.hpp"

namespace app {

using hailstone::Status;
using hailstone::Summary;

namespace {

void say(const std::string& text) { std::fprintf(stderr, "hailstone: %s\n", text.c_str()); }

void note(const Options& options, const std::string& text) {
    if (!options.quiet) say("note: " + text);
}

int exit_code(Status status) { return status == Status::complete ? exit_complete : exit_stopped; }

std::string limit_reason(const Options& options, Status status) {
    switch (status) {
        case Status::step_limit:
            return "1 was not reached within " + std::to_string(options.limits.max_steps) + " steps (--max-steps)";
        case Status::digit_limit:
            return "the next value has more than " + std::to_string(options.limits.max_digits) +
                   " digits (--max-digits)";
        case Status::interrupted: return "interrupted";
        case Status::complete: break;
    }
    return "";
}

void note_status(const Options& options, const Summary& summary, const std::string& start) {
    if (summary.status == Status::complete) return;
    note(options, "the sequence of " + hailstone::quoted(start) + " is incomplete: " +
                      limit_reason(options, summary.status));
}

// ---- one summary, in the four formats ----------------------------------------------------------------------------

void write_summary_text(Output& out, const Options& options, const Summary& summary,
                        const std::optional<std::uint64_t>& seed) {
    if (seed) out << "seed           " << *seed << '\n';
    out << "start          " << summary.start.to_decimal() << '\n';
    if (options.rule == hailstone::Rule::shortcut) out << "rule           shortcut\n";
    out << "status         " << hailstone::status_name(summary.status) << '\n'
        << "steps          " << summary.steps << '\n'
        << "odd steps      " << summary.odd_steps << '\n'
        << "even steps     " << summary.even_steps << '\n';
    const std::string peak = summary.peak.to_decimal();
    out << "peak           " << peak << '\n'
        << "peak digits    " << static_cast<std::uint64_t>(peak.size()) << '\n'
        << "peak position  " << summary.peak_index << '\n'
        << "stopping time  ";
    if (summary.stopping_time) out << *summary.stopping_time;
    else out << (summary.start.is_one() ? "undefined" : "not reached");
    out << '\n';
}

constexpr const char* summary_header = "n,status,steps,odd_steps,even_steps,peak,peak_index,stopping_time";

void write_summary_csv(Output& out, const Summary& summary) {
    out << summary.start.to_decimal() << ',' << hailstone::status_name(summary.status) << ',' << summary.steps << ','
        << summary.odd_steps << ',' << summary.even_steps << ',' << summary.peak.to_decimal() << ','
        << summary.peak_index << ',';
    if (summary.stopping_time) out << *summary.stopping_time;
}

// The members of a JSON object, without braces. No text in them needs escaping: they are digits and fixed words.
void write_summary_json(Output& out, const Options& options, const Summary& summary) {
    out << "\"n\":\"" << summary.start.to_decimal() << "\",\"rule\":\"" << hailstone::rule_name(options.rule)
        << "\",\"status\":\"" << hailstone::status_name(summary.status) << "\",\"steps\":" << summary.steps
        << ",\"odd_steps\":" << summary.odd_steps << ",\"even_steps\":" << summary.even_steps << ",\"peak\":\""
        << summary.peak.to_decimal() << "\",\"peak_index\":" << summary.peak_index << ",\"stopping_time\":";
    if (summary.stopping_time) out << *summary.stopping_time;
    else out << "null";
}

// ---- seq and random ----------------------------------------------------------------------------------------------

class ValueWriter {
public:
    ValueWriter(Output& out, Format format) : out_(out), format_(format) {}

    void write(std::uint64_t index, const hailstone::DecimalValue& value) {
        char* position = begin(index, value.digit_count());
        end(value.write(position));
    }

    void write(std::uint64_t index, const std::string& value) {
        char* position = begin(index, value.size());
        end(std::copy(value.begin(), value.end(), position));
    }

    // Marks values that are left out. In CSV the jump of the index is the mark.
    void gap(std::uint64_t omitted) {
        if (format_ == Format::text) out_ << "     ...  " << omitted << (omitted == 1 ? " value" : " values") << " omitted\n";
        if (format_ == Format::jsonl) out_ << "{\"omitted\":" << omitted << "}\n";
    }

private:
    char* begin(std::uint64_t index, std::size_t digits) {
        char* position = out_.room_for(digits + 64);
        const auto put = [&](std::string_view text) { position = std::copy(text.begin(), text.end(), position); };
        char number[20];
        char* first = number + sizeof number;
        do {
            *--first = static_cast<char>('0' + index % 10);
            index /= 10;
        } while (index != 0);
        const std::string_view text(first, static_cast<std::size_t>(number + sizeof number - first));
        switch (format_) {
            case Format::text:
                for (std::size_t width = text.size(); width < 8; ++width) *position++ = ' ';
                put(text);
                put("  ");
                break;
            case Format::csv:
                put(text);
                put(",");
                break;
            case Format::json:
                if (!first_) put(",\n");
                first_ = false;
                [[fallthrough]];
            case Format::jsonl:
                put("{\"index\":");
                put(text);
                put(",\"value\":\"");
                break;
        }
        return position;
    }

    void end(char* position) {
        const std::string_view text = format_ == Format::json ? "\"}" : format_ == Format::jsonl ? "\"}\n" : "\n";
        out_.advance_to(std::copy(text.begin(), text.end(), position));
    }

    Output& out_;
    Format format_;
    bool first_ = true;
};

int list_sequence(const Options& options, const hailstone::Natural& start, std::optional<std::uint64_t> seed) {
    Output out(options.output);

    if (options.summary_only) {
        const Summary summary = hailstone::summarize(start, options.rule, options.limits);
        switch (options.format) {
            case Format::text: write_summary_text(out, options, summary, seed); break;
            case Format::csv:
                out << summary_header << (seed ? ",seed\n" : "\n");
                write_summary_csv(out, summary);
                if (seed) out << ',' << *seed;
                out << '\n';
                break;
            case Format::json:
            case Format::jsonl:
                out << '{';
                if (seed) out << "\"seed\":" << *seed << ',';
                write_summary_json(out, options, summary);
                out << "}\n";
                break;
        }
        out.finish();
        note_status(options, summary, start.to_decimal());
        return exit_code(summary.status);
    }

    if (options.format == Format::csv) out << "index,value\n";
    if (options.format == Format::json) {
        out << '{';
        if (seed) out << "\"seed\":" << *seed << ',';
        out << "\"values\":[\n";
    }

    const bool everything = !options.head && !options.tail;
    const std::uint64_t head = options.head.value_or(0);
    const std::uint64_t tail = options.tail.value_or(0);
    ValueWriter writer(out, options.format);
    std::deque<std::pair<std::uint64_t, std::string>> last;
    hailstone::Walker walker(start, options.rule, options.limits);
    do {
        if (everything || walker.index() < head) {
            writer.write(walker.index(), walker.value());
        } else if (tail > 0) {
            if (last.size() == tail) last.pop_front();
            last.emplace_back(walker.index(), walker.value().to_string());
        }
    } while (walker.advance());

    const Summary summary = walker.summary();
    std::uint64_t omitted = 0;
    if (!everything) {
        const std::uint64_t visited = summary.steps + 1;
        omitted = visited - std::min(visited, head) - last.size();
        if (omitted > 0) writer.gap(omitted);
        for (const auto& [index, value] : last) writer.write(index, value);
    }
    switch (options.format) {
        case Format::text:
            out << '\n';
            write_summary_text(out, options, summary, seed);
            break;
        case Format::csv: break;
        case Format::json:
            out << "],\n\"omitted\":" << omitted << ",\n\"summary\":{";
            write_summary_json(out, options, summary);
            out << "}}\n";
            break;
        case Format::jsonl:
            out << "{\"summary\":{";
            if (seed) out << "\"seed\":" << *seed << ',';
            write_summary_json(out, options, summary);
            out << "}}\n";
            break;
    }
    out.finish();
    if (seed && options.format == Format::csv) note(options, "seed " + std::to_string(*seed));
    note_status(options, summary, start.to_decimal());
    return exit_code(summary.status);
}

int run_random(const Options& options) {
    const std::uint64_t most = options.limits.max_digits == 0 ? 1'000'000'000 : options.limits.max_digits;
    const std::uint64_t digits = hailstone::parse_count(options.operands[0], 1, most, "the number of digits");
    const std::uint64_t seed = options.seed ? *options.seed : hailstone::system_seed();
    return list_sequence(options, hailstone::random_start(digits, seed), seed);
}

// ---- info --------------------------------------------------------------------------------------------------------

int run_info(const Options& options) {
    Output out(options.output);
    int worst = exit_complete;
    std::uint64_t written = 0;
    if (options.format == Format::csv) out << summary_header << '\n';
    if (options.format == Format::json) out << "{\"results\":[\n";

    // False when the work is to end early.
    const auto examine = [&](std::string_view text, const std::string& origin) {
        try {
            const hailstone::Natural start = hailstone::parse_start(text, options.limits.max_digits);
            const Summary summary = hailstone::summarize(start, options.rule, options.limits);
            switch (options.format) {
                case Format::text:
                    if (written > 0) out << '\n';
                    write_summary_text(out, options, summary, std::nullopt);
                    break;
                case Format::csv:
                    write_summary_csv(out, summary);
                    out << '\n';
                    break;
                case Format::json:
                    if (written > 0) out << ",\n";
                    [[fallthrough]];
                case Format::jsonl:
                    out << '{';
                    write_summary_json(out, options, summary);
                    out << (options.format == Format::json ? "}" : "}\n");
                    break;
            }
            ++written;
            note_status(options, summary, start.to_decimal());
            worst = std::max(worst, exit_code(summary.status));
            return summary.status != Status::interrupted;
        } catch (const hailstone::Error& error) {
            say("error: " + origin + error.what());
            worst = std::max<int>(worst, exit_usage);
        } catch (const std::bad_alloc&) {
            say("error: " + origin + "not enough memory for " + hailstone::quoted(text));
            worst = std::max<int>(worst, exit_internal);
        }
        return true;
    };

    bool going = true;
    bool interrupted = false;  // between two numbers; an interrupted sequence has its own note
    for (const std::string& operand : options.operands) {
        interrupted = stop_flag();
        going = !interrupted && examine(operand, "");
        if (!going) break;
    }
    std::optional<FileError> failure;  // reported last, so that the results so far are complete
    if (going && options.from_stdin) {
        InputLines input;
        std::string line;
        const auto next_line = [&] {
            try {
                return input.next(line);
            } catch (const FileError& error) {
                failure = error;
                return false;
            }
        };
        while (going && next_line()) {
            const std::string_view content = std::string_view(line).substr(0, line.find('#'));
            if (content.find_first_not_of(" \t\r") == std::string_view::npos) continue;
            going = examine(content, "standard input, line " + std::to_string(input.number()) + ": ");
        }
        interrupted = input.interrupted();
    }
    if (interrupted) {
        note(options, "interrupted, the remaining numbers are left out");
        worst = std::max<int>(worst, exit_stopped);
    }
    if (options.format == Format::json) out << "\n]}\n";
    out.finish();
    if (failure) throw *failure;
    return worst;
}

// ---- scan --------------------------------------------------------------------------------------------------------

struct Section {
    const char* kind;   // in csv and jsonl
    const char* name;   // in json
    const char* title;  // in text
    const std::vector<hailstone::ScanRow>& rows;
    bool wanted;
};

void write_table(Output& out, const Section& section) {
    out << '\n' << section.title << '\n';
    if (section.rows.empty()) {
        out << "  none\n";
        return;
    }
    std::vector<std::vector<std::string>> cells = {{"n", "steps", "peak"}};
    for (const hailstone::ScanRow& row : section.rows)
        cells.push_back({row.n.to_decimal(), std::to_string(row.steps), row.peak.to_decimal()});
    std::size_t widths[3] = {0, 0, 0};
    for (const auto& line : cells) {
        for (std::size_t i = 0; i < 3; ++i) widths[i] = std::max(widths[i], line[i].size());
    }
    for (const auto& line : cells) {
        for (std::size_t i = 0; i < 3; ++i) out << std::string(widths[i] - line[i].size() + 2, ' ') << line[i];
        out << '\n';
    }
}

void write_scan_row_json(Output& out, const hailstone::ScanRow& row) {
    out << "\"n\":\"" << row.n.to_decimal() << "\",\"steps\":" << row.steps << ",\"peak\":\"" << row.peak.to_decimal()
        << '"';
}

void write_scan_head_json(Output& out, const Options& options, const hailstone::ScanResult& result,
                          const std::string& finished_to) {
    out << "\"from\":\"" << result.from.to_decimal() << "\",\"to\":\"" << result.to.to_decimal() << "\",\"rule\":\""
        << hailstone::rule_name(options.rule) << "\",\"status\":\"" << hailstone::status_name(result.status)
        << "\",\"finished\":" << result.finished << ",\"finished_to\":";
    if (finished_to.empty()) out << "null";
    else out << '"' << finished_to << '"';
    out << ",\"records_compared_with\":\"" << (result.from.is_one() ? "all smaller starts" : "smaller starts of this range")
        << '"';
}

int run_scan(const Options& options) {
    const hailstone::Natural from = hailstone::parse_start(options.operands[0], options.limits.max_digits);
    const hailstone::Natural to = hailstone::parse_start(options.operands[1], options.limits.max_digits);
    hailstone::ScanOptions scan;
    scan.rule = options.rule;
    scan.limits = options.limits;
    scan.steps_records = options.steps_records;
    scan.peak_records = options.peak_records;
    scan.top = static_cast<std::size_t>(options.top);
    scan.threads = static_cast<unsigned>(options.threads);
    scan.table_bytes = static_cast<std::size_t>(options.table_mib) << 20;
    if (options.progress) {
        using Clock = std::chrono::steady_clock;
        scan.on_progress = [last = Clock::now()](std::uint64_t finished, std::uint64_t total) mutable {
            const Clock::time_point now = Clock::now();
            if (finished != total && now - last < std::chrono::milliseconds(500)) return;
            last = now;
            std::fprintf(stderr, "progress: %.1f%% (%llu of %llu)\n",
                         100.0 * static_cast<double>(finished) / static_cast<double>(total),
                         static_cast<unsigned long long>(finished), static_cast<unsigned long long>(total));
        };
    }
    // Checked before the output is opened, so that a mistake in the range does not empty an existing file.
    if (from > to)
        throw UsageError("the range is empty: " + hailstone::quoted(options.operands[0]) + " is larger than " +
                         hailstone::quoted(options.operands[1]));
    if (to - from >= hailstone::max_scan_starts) throw UsageError("the range holds more than 2^63 - 1 numbers");
    Output out(options.output);

    const hailstone::ScanResult result = hailstone::scan(from, to, scan);

    const bool complete = result.status == Status::complete;
    const std::string finished_to =
        result.finished == 0 ? std::string() : (result.from + (result.finished - 1)).to_decimal();
    const std::string top_title = "most steps, " + std::to_string(options.top) + " wanted";
    const Section sections[] = {
        {"steps", "steps_records", "steps records", result.steps_records, options.steps_records},
        {"peak", "peak_records", "peak records", result.peak_records, options.peak_records},
        {"top", "top", top_title.c_str(), result.top, options.top > 0},
    };

    switch (options.format) {
        case Format::text:
            out << "scan " << result.from.to_decimal() << " to " << result.to.to_decimal() << ", "
                << hailstone::rule_name(options.rule) << " rule: " << hailstone::status_name(result.status) << '\n';
            if (!complete) {
                if (finished_to.empty()) out << "no start was finished\n";
                else out << "finished part: " << result.from.to_decimal() << " to " << finished_to << '\n';
            }
            if (!result.from.is_one())
                out << "the range does not begin at 1: records are compared with smaller starts of this range only\n";
            for (const Section& section : sections) {
                if (section.wanted) write_table(out, section);
            }
            break;
        case Format::csv:
            out << "kind,n,steps,peak\n";
            for (const Section& section : sections) {
                for (const hailstone::ScanRow& row : section.rows)
                    out << section.kind << ',' << row.n.to_decimal() << ',' << row.steps << ',' << row.peak.to_decimal()
                        << '\n';
            }
            if (!result.from.is_one())
                note(options, "the range does not begin at 1: records are compared with smaller starts of this range only");
            break;
        case Format::json:
            out << '{';
            write_scan_head_json(out, options, result, finished_to);
            for (const Section& section : sections) {
                if (!section.wanted) continue;
                out << ",\n\"" << section.name << "\":[";
                bool first = true;
                for (const hailstone::ScanRow& row : section.rows) {
                    out << (first ? "\n{" : ",\n{");
                    first = false;
                    write_scan_row_json(out, row);
                    out << '}';
                }
                out << ']';
            }
            out << "}\n";
            break;
        case Format::jsonl:
            for (const Section& section : sections) {
                for (const hailstone::ScanRow& row : section.rows) {
                    out << "{\"kind\":\"" << section.kind << "\",";
                    write_scan_row_json(out, row);
                    out << "}\n";
                }
            }
            out << "{\"kind\":\"summary\",";
            write_scan_head_json(out, options, result, finished_to);
            out << "}\n";
            break;
    }
    out.finish();

    if (!complete) {
        std::string reason = limit_reason(options, result.status);
        if (result.status != Status::interrupted)
            reason = "start " + hailstone::quoted((result.from + result.finished).to_decimal()) + ": " + reason;
        note(options, "the scan is incomplete, " + reason + "; " +
                          (finished_to.empty() ? "no start was finished"
                                               : "the results cover " + result.from.to_decimal() + " to " + finished_to));
    }
    return exit_code(result.status);
}

}  // namespace

int run_command(const Options& options) {
    Options with_stop = options;
    with_stop.limits.stop = &stop_flag();
    switch (options.command) {
        case Command::sequence:
            return list_sequence(with_stop, hailstone::parse_start(options.operands[0], options.limits.max_digits),
                                 std::nullopt);
        case Command::random: return run_random(with_stop);
        case Command::info: return run_info(with_stop);
        case Command::scan: return run_scan(with_stop);
        default: return exit_internal;
    }
}

}  // namespace app
