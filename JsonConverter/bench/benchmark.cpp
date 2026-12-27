// Measures the time to read, write, copy, compare and destroy an array of small objects, for two
// sizes. Each number is the best of several runs, which is the one least disturbed by other
// programs.

#include <jsonconverter/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

namespace json = jsonconverter;

namespace {

constexpr int runs = 9;

std::string small_objects(int count) {
    std::string text = "[";
    for (int index = 0; index < count; ++index) {
        const std::string number = std::to_string(index);
        text += index == 0 ? "" : ",";
        text += R"({"id":)" + number + R"(,"name":"item )" + number + R"(","ratio":)" + number + R"(.25,"active":)" +
                (index % 2 == 0 ? "true" : "false") + "}";
    }
    return text + "]";
}

template <class Action>
double best_milliseconds(Action action) {
    double best = 1e9;
    for (int run = 0; run < runs; ++run) {
        const auto start = std::chrono::steady_clock::now();
        action();
        const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
        best = std::min(best, time.count());
    }
    return best;
}

void row(const char* name, double milliseconds, std::size_t bytes) {
    std::printf("  %-22s %8.1f ms  %6.0f MB/s\n", name, milliseconds, static_cast<double>(bytes) / 1e3 / milliseconds);
}

bool measure(int count) {
    const std::string text = small_objects(count);
    const json::Value value = json::read(text);
    bool plausible = value.size() == static_cast<std::size_t>(count);

    std::printf("%d objects, %.1f MB\n", count, static_cast<double>(text.size()) / 1e6);
    row("read (and destroy)", best_milliseconds([&] { plausible = plausible && json::read(text).is_array(); }), text.size());
    row("write, compact", best_milliseconds([&] { plausible = plausible && json::write(value).size() == text.size(); }),
        text.size());
    json::WriteOptions indented;
    indented.layout = json::Layout::spaces;
    row("write, indented", best_milliseconds([&] { plausible = plausible && json::write(value, indented).size() > text.size(); }),
        text.size());
    row("copy (and destroy)", best_milliseconds([&] { plausible = plausible && json::Value(value).is_array(); }), text.size());
    row("compare", best_milliseconds([&] { plausible = plausible && value == value; }), text.size());
    return plausible;
}

bool look_up(int count) {
    json::Object object;
    const double add = best_milliseconds([&] {
        object.clear();
        for (int index = 0; index < count; ++index) {
            object.set("member " + std::to_string(index), index);
        }
    });
    bool plausible = true;
    const double find = best_milliseconds([&] {
        for (int index = 0; index < count; ++index) {
            plausible = plausible && object.at("member " + std::to_string(index)).as<int>() == index;
        }
    });
    std::printf("One object with %d members\n", count);
    std::printf("  %-22s %8.1f ms\n  %-22s %8.1f ms\n", "add each", add, "look up each", find);
    return plausible;
}

}  // namespace

int main() {
    const bool plausible = measure(80000) && measure(320000) && look_up(100000);
    return plausible ? 0 : 1;
}
