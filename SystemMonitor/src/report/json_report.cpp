#include "report/json_report.hpp"

#include <cmath>
#include <cstdio>

#include "term/text.hpp"

namespace report {
namespace {

std::string number(double value, int places) {
    if (!std::isfinite(value)) return "null";
    char buffer[400];
    std::snprintf(buffer, sizeof buffer, "%.*f", places, value);
    return buffer;
}

std::string optional_number(std::optional<double> value, int places) { return value ? number(*value, places) : "null"; }

template <typename Integer>
std::string optional_integer(const std::optional<Integer>& value) {
    return value ? std::to_string(*value) : "null";
}

std::string optional_string(const std::string& text) { return text.empty() ? "null" : json_string(text); }

std::string process_object(const model::Process& process) {
    std::string out = "{\"pid\":" + std::to_string(process.identity.number);
    out += ",\"ppid\":" + optional_integer(process.parent);
    out += ",\"user\":" + optional_string(process.user);
    out += ",\"uid\":" + optional_integer(process.user_number);
    out += ",\"state\":" + (process.state ? json_string(std::string(1, *process.state)) : "null");
    out += ",\"cpu_percent\":" + optional_number(process.cpu_percent, 1);
    out += ",\"rss\":" + optional_integer(process.resident);
    out += ",\"cpu_seconds\":" + optional_number(process.cpu_seconds, 2);
    out += ",\"age_seconds\":" + optional_number(process.age_seconds, 2);
    out += ",\"name\":" + (process.state || !process.name.empty() ? json_string(process.name) : "null");
    out += ",\"args\":[";
    for (std::size_t index = 0; index < process.arguments.size(); ++index) {
        if (index > 0) out += ',';
        out += json_string(process.arguments[index]);
    }
    return out + "]}";
}

}  // namespace

std::string json_string(std::string_view bytes) {
    std::string out = "\"";
    const auto escape = [&](unsigned value) {
        char buffer[8];
        std::snprintf(buffer, sizeof buffer, "\\u%04x", value);
        out += buffer;
    };
    for (std::size_t at = 0; at < bytes.size();) {
        const term::CodePoint point = term::decode(bytes, at);
        if (!point.valid) {
            escape(0xDC00U | static_cast<unsigned char>(bytes[at]));
        } else if (point.value == '"' || point.value == '\\') {
            out += '\\';
            out += static_cast<char>(point.value);
        } else if (point.value < 0x20 || point.value == 0x7F) {
            escape(static_cast<unsigned>(point.value));
        } else {
            out += bytes.substr(at, point.length);
        }
        at += point.length;
    }
    return out + "\"";
}

std::string json_report(const model::Snapshot& snapshot, const std::vector<std::size_t>& positions) {
    std::string out = "{\"time\":" + number(snapshot.time, 3);
    out += ",\"host\":" + optional_string(snapshot.host);
    out += ",\"os\":" + optional_string(snapshot.system_name);
    out += ",\"kernel\":" + optional_string(snapshot.kernel);
    out += ",\"uptime_seconds\":" + optional_number(snapshot.uptime, 2);

    out += ",\"cpu\":{\"percent\":" + optional_number(snapshot.cpu_percent, 1) + ",\"cores\":[";
    bool first = true;
    for (const auto& core : snapshot.cores) {
        if (!first) out += ',';
        first = false;
        out += optional_number(core.second, 1);
    }
    out += "]},\"load\":";
    if (snapshot.load) {
        const auto& load = *snapshot.load;
        out += "[" + number(load[0], 2) + "," + number(load[1], 2) + "," + number(load[2], 2) + "]";
    } else {
        out += "null";
    }
    out += ",\"memory\":{\"total\":" + optional_integer(snapshot.memory_total);
    out += ",\"used\":" + optional_integer(snapshot.memory_used);
    out += ",\"available\":" + optional_integer(snapshot.memory_available);
    out += "},\"swap\":{\"total\":" + optional_integer(snapshot.swap_total);
    out += ",\"used\":" + optional_integer(snapshot.swap_used);
    out += "},\"limits\":{\"cores\":" + optional_number(snapshot.core_limit, 3);
    out += ",\"memory\":" + optional_integer(snapshot.memory_limit);
    out += ",\"memory_used\":" + optional_integer(snapshot.memory_limit_used);
    out += "},\"process_count\":" + std::to_string(snapshot.processes.size());
    out += ",\"running_count\":" + std::to_string(snapshot.running) + ",\"processes\":[";
    for (std::size_t index = 0; index < positions.size(); ++index) {
        if (index > 0) out += ',';
        out += process_object(snapshot.processes[positions[index]]);
    }
    return out + "]}\n";
}

}  // namespace report
