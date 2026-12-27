#include "hailstone/scan.hpp"

#include <algorithm>
#include <condition_variable>
#include <exception>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "scan_tables.hpp"
#include "wide.hpp"

namespace hailstone {

using detail::low_word;
using detail::u128;

namespace {

// Order of the --top list: more steps first, then the smaller start.
bool ranks_before(const ScanRow& a, const ScanRow& b) {
    return a.steps != b.steps ? a.steps > b.steps : a.n < b.n;
}

// What must be exceeded for a start to matter, given everything up to some earlier point of the range.
struct Bar {
    bool any = false;           // false until a first start has been seen; then every start matters
    std::uint64_t steps = 0;    // most steps so far
    Natural peak;               // highest peak so far
    bool top_full = false;
    std::uint64_t top_steps = 0;  // steps of the last row of a full top list; a later start needs more
};

struct ChunkResult {
    std::uint64_t finished = 0;
    Status status = Status::complete;
    std::vector<ScanRow> steps_records;  // candidates: exceed the bar and everything before them in the chunk
    std::vector<ScanRow> peak_records;
    std::vector<ScanRow> top;            // a heap with the last row in front, sorted when handed in
};

u128 saturated(const Natural& value) {
    const auto& words = value.words();
    if (words.size() > 2) return ~u128{0};
    return (words.size() == 2 ? u128{words[1]} << 64 : 0) | (words.empty() ? 0 : words[0]);
}

class Scan {
public:
    Scan(const Natural& from, const Natural& to, const ScanOptions& options) : options_(options) {
        const auto require = [](bool condition, ErrorKind kind, const char* text) {
            if (!condition) throw Error(kind, text);
        };
        require(!from.is_zero(), ErrorKind::not_positive, "a range must start at 1 or above");
        require(from <= to, ErrorKind::out_of_range, "the range is empty: its first number is larger than its last");
        const Natural count = to - from + 1;
        require(count <= max_scan_starts, ErrorKind::out_of_range, "the range holds more than 2^63 - 1 numbers");
        require(options.top <= max_scan_top, ErrorKind::out_of_range, "the top list is limited to 10000 rows");
        require(options.threads <= max_scan_threads, ErrorKind::out_of_range, "at most 256 threads are supported");
        require(options.table_bytes >= (std::size_t{1} << 20), ErrorKind::out_of_range,
                "the lookup tables need at least 1 MiB");
        require(options.limits.max_digits == 0 || to.decimal_length() <= options.limits.max_digits,
                ErrorKind::too_long, "the range contains numbers above the digit limit");

        result_.from = from;
        result_.to = to;
        result_.total = *count.to_u64();
        max_steps_ = options.limits.max_steps == 0 ? UINT64_MAX : options.limits.max_steps;
        if (options.limits.max_digits != 0 && options.limits.max_digits <= 38) {
            digit_bound_ = 1;
            for (std::uint64_t i = 0; i < options.limits.max_digits; ++i) digit_bound_ *= 10;
            --digit_bound_;
        }
        wide_ = to.words().size() > 2;
        // Chunks are small enough that a request to stop is answered soon and large enough to make locking negligible.
        chunk_size_ = wide_ ? (to.bit_length() > 4096 ? 1 : 64) : std::uint64_t{1} << 15;
        chunks_ = (result_.total - 1) / chunk_size_ + 1;
    }

    ScanResult run() {
        std::uint64_t threads = options_.threads != 0 ? options_.threads : std::thread::hardware_concurrency();
        threads = std::clamp<std::uint64_t>(threads, 1, std::min<std::uint64_t>(chunks_, max_scan_threads));
        window_ = 4 * threads;
        std::vector<std::thread> helpers;
        {
            // The tables are used by all threads and never written after this point.
            if (!wide_) tables_.emplace_back(options_.rule, result_.total, options_.table_bytes);
            helpers.reserve(static_cast<std::size_t>(threads - 1));
            try {
                while (helpers.size() + 1 < threads) helpers.emplace_back([this] { work(); });
            } catch (const std::exception&) {
                // The system gives no more threads, or no memory for them. The result is the same with fewer.
            }
        }
        work();
        for (std::thread& helper : helpers) helper.join();
        if (failure_) std::rethrow_exception(failure_);
        std::sort(result_.top.begin(), result_.top.end(), ranks_before);
        return std::move(result_);
    }

private:
    // Each thread takes the next chunk, examines it without holding the lock, and hands in the result. Results are
    // merged strictly in the order of the range, which makes the outcome independent of the timing.
    void work() noexcept {
        std::unique_lock<std::mutex> lock(mutex_);
        try {
            for (;;) {
                if (ended_ || next_chunk_ == chunks_) return;
                const std::uint64_t chunk = next_chunk_++;
                // Without this wait, results could pile up behind one slow chunk.
                room_.wait(lock, [&] { return ended_ || chunk < merged_chunks_ + window_; });
                if (ended_) return;
                Bar bar = bar_before(chunk);
                lock.unlock();
                ChunkResult found = examine(chunk, std::move(bar));
                std::sort_heap(found.top.begin(), found.top.end(), ranks_before);
                lock.lock();
                const Bar now = bar_before(chunk);
                while (now.top_full && !found.top.empty() && found.top.back().steps <= now.top_steps) found.top.pop_back();
                waiting_.emplace(chunk, std::move(found));
                merge_ready();
                room_.notify_all();
            }
        } catch (...) {
            if (!lock.owns_lock()) lock.lock();
            if (!failure_) failure_ = std::current_exception();
            ended_ = true;
            room_.notify_all();
        }
    }

    // Called with the lock held. What is known about the range before a chunk: the merged part, and the top lists that
    // wait to be merged. Without the latter, many threads would collect long lists of rows that are not needed.
    // Results of later chunks do not count: they are thrown away when the scan ends early.
    Bar bar_before(std::uint64_t chunk) const {
        Bar bar = bar_;
        if (options_.top == 0) return bar;
        for (auto it = waiting_.begin(); it != waiting_.end() && it->first < chunk; ++it) {
            const std::vector<ScanRow>& top = it->second.top;
            if (top.size() < options_.top) continue;
            bar.top_steps = bar.top_full ? std::max(bar.top_steps, top.back().steps) : top.back().steps;
            bar.top_full = true;
        }
        return bar;
    }

    // Called with the lock held.
    void merge_ready() {
        while (!ended_ && !waiting_.empty() && waiting_.begin()->first == merged_chunks_) {
            merge(waiting_.begin()->second);
            waiting_.erase(waiting_.begin());
            ++merged_chunks_;
            if (options_.on_progress) options_.on_progress(result_.finished, result_.total);
        }
    }

    void merge(ChunkResult& found) {
        for (ScanRow& row : found.steps_records) {
            if (bar_.any && row.steps <= bar_.steps) continue;
            bar_.steps = row.steps;
            result_.steps_records.push_back(std::move(row));
        }
        for (ScanRow& row : found.peak_records) {
            if (bar_.any && row.peak <= bar_.peak) continue;
            bar_.peak = row.peak;
            result_.peak_records.push_back(std::move(row));
        }
        if (!found.top.empty()) {
            std::vector<ScanRow> merged;
            merged.reserve(result_.top.size() + found.top.size());
            std::merge(std::make_move_iterator(result_.top.begin()), std::make_move_iterator(result_.top.end()),
                       std::make_move_iterator(found.top.begin()), std::make_move_iterator(found.top.end()),
                       std::back_inserter(merged), ranks_before);
            if (merged.size() > options_.top) merged.resize(options_.top);
            result_.top = std::move(merged);
            bar_.top_full = result_.top.size() == options_.top;
            if (bar_.top_full) bar_.top_steps = result_.top.back().steps;
        }
        if (found.finished > 0) bar_.any = true;
        result_.finished += found.finished;
        if (found.status != Status::complete) {
            result_.status = found.status;
            ended_ = true;
        }
    }

    ChunkResult examine(std::uint64_t chunk, Bar bar) const {
        ChunkResult found;
        const std::uint64_t first_offset = chunk * chunk_size_;
        const std::uint64_t count = std::min(chunk_size_, result_.total - first_offset);
        const Natural first = result_.from + first_offset;
        if (wide_) {
            Natural n = first;
            for (; found.finished < count; n += 1) {
                if (!consider(n, bar, found)) return found;
            }
            return found;
        }

        const detail::ScanTables& tables = tables_.front();
        const u128 begin = saturated(first);
        Hurdle hurdle = hurdle_from(bar);
        for (std::uint64_t i = 0; i < count; ++i) {
            if ((i & 1023) == 0 && stop_requested()) {
                found.status = Status::interrupted;
                return found;
            }
            const u128 n = begin + i;
            const detail::ScanTables::Estimate estimate = tables.follow(n, max_steps_);
            if (estimate.known && estimate.steps < hurdle.steps && estimate.peak_bound <= hurdle.peak) {
                ++found.finished;
                continue;
            }
            if (!consider(Natural::from_words({low_word(n), detail::high_word(n)}), bar, found)) return found;
            hurdle = hurdle_from(bar);
        }
        return found;
    }

    // The bar in the form the quick test needs. A start with fewer steps and no larger peak changes nothing.
    struct Hurdle {
        std::uint64_t steps;
        u128 peak;
    };

    Hurdle hurdle_from(const Bar& bar) const {
        if (!bar.any) return {0, 0};
        Hurdle hurdle{UINT64_MAX, digit_bound_};
        if (options_.steps_records) hurdle.steps = bar.steps + 1;
        if (options_.top != 0) hurdle.steps = std::min(hurdle.steps, bar.top_full ? bar.top_steps + 1 : 0);
        if (options_.peak_records) hurdle.peak = std::min(hurdle.peak, saturated(bar.peak));
        return hurdle;
    }

    // Examines one start exactly and records it where it belongs. False when a limit was hit or a stop requested.
    bool consider(const Natural& n, Bar& bar, ChunkResult& found) const {
        const Summary summary = summarize(n, options_.rule, options_.limits);
        if (summary.status != Status::complete) {
            found.status = summary.status;
            return false;
        }
        const ScanRow row{n, summary.steps, summary.peak};
        if (options_.steps_records && (!bar.any || row.steps > bar.steps)) {
            bar.steps = row.steps;
            found.steps_records.push_back(row);
        }
        if (options_.peak_records && (!bar.any || row.peak > bar.peak)) {
            bar.peak = row.peak;
            found.peak_records.push_back(row);
        }
        if (options_.top != 0 && (!bar.top_full || row.steps > bar.top_steps)) {
            found.top.push_back(row);
            std::push_heap(found.top.begin(), found.top.end(), ranks_before);
            if (found.top.size() > options_.top) {
                std::pop_heap(found.top.begin(), found.top.end(), ranks_before);
                found.top.pop_back();
            }
            if (found.top.size() == options_.top) {
                bar.top_full = true;
                bar.top_steps = std::max(bar.top_steps, found.top.front().steps);
            }
        }
        bar.any = true;
        ++found.finished;
        return true;
    }

    bool stop_requested() const {
        return options_.limits.stop != nullptr && options_.limits.stop->load(std::memory_order_relaxed);
    }

    const ScanOptions& options_;
    std::vector<detail::ScanTables> tables_;  // empty for ranges beyond 128 bits, else one element
    bool wide_ = false;
    std::uint64_t max_steps_ = 0;
    u128 digit_bound_ = ~u128{0};
    std::uint64_t chunk_size_ = 1;
    std::uint64_t chunks_ = 0;
    std::uint64_t window_ = 1;

    std::mutex mutex_;  // guards everything below
    std::condition_variable room_;
    std::uint64_t next_chunk_ = 0;
    std::uint64_t merged_chunks_ = 0;
    std::map<std::uint64_t, ChunkResult> waiting_;
    Bar bar_;
    bool ended_ = false;
    std::exception_ptr failure_;
    ScanResult result_;
};

}  // namespace

ScanResult scan(const Natural& from, const Natural& to, const ScanOptions& options) {
    return Scan(from, to, options).run();
}

}  // namespace hailstone
