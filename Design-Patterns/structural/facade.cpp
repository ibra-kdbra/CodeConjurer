#include "facade.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"
#include "report_parts.hpp"

#include <ostream>

namespace patterns::facade {

std::string report(const std::string& data, Style style) {
    const trace::Step step("the facade is asked for a report");
    const std::vector<Line> lines = read_lines(data);
    trace::say("the reader has found ", text::counted(lines.size(), "line"));
    const std::vector<Measurement> measurements = check_lines(lines);
    trace::say("the checker has no objection");
    const std::vector<Summary> summaries = summarize(measurements);
    trace::say("the calculator has made ", text::counted(summaries.size(), "row"));
    std::string result = style == Style::text ? as_text(summaries) : as_markdown(summaries);
    trace::say("the writer has finished");
    return result;
}

std::vector<Option> options() {
    return {Option::text("data", "LINES", "PLACE,VALUE in each line; lines are separated by ; or line ends")
                .with_default("north,3;south,4;north,5"),
            Option::text("style", "NAME", "text or markdown").with_default("text")};
}

void run(const Options& options, Console& console) {
    const std::string& style = options.text("style");
    if (style != "text" && style != "markdown") {
        throw InputError("unknown style " + text::quoted(style) + "; known are text, markdown");
    }
    console.out << report(options.text("data"), style == "text" ? Style::text : Style::markdown);
}

}  // namespace patterns::facade
