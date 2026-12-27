#include "transposition.hpp"

#include <algorithm>
#include <climits>
#include <fstream>
#include <limits>
#include <new>
#include <sstream>
#include <string>

#if __has_include(<unistd.h>)
#include <unistd.h>
#endif
#if __has_include(<sys/resource.h>)
#include <sys/resource.h>
#endif

#include "search.hpp"

namespace Chess
{

// Layout of the data word:
// move (16 bits), score (16), eval (16), depth (8), generation (6), bound (2)
static uint64_t pack(const TTData& d, unsigned generation) {
   return uint64_t(d.move.raw())
        | uint64_t(uint16_t(int16_t(d.score))) << 16
        | uint64_t(uint16_t(int16_t(d.eval))) << 32
        | uint64_t(uint8_t(d.depth)) << 48
        | uint64_t(generation) << 56
        | uint64_t(d.bound) << 62;
}
static TTData unpack(uint64_t word) {
   TTData d;
   d.move  = Move::from_raw(uint16_t(word));
   d.score = int16_t(uint16_t(word >> 16));
   d.eval  = int16_t(uint16_t(word >> 32));
   d.depth = uint8_t(word >> 48);
   d.bound = Bound(word >> 62);
   return d;
}
static unsigned generation_of(uint64_t word) { return word >> 56 & 63; }

// Mate scores count the plies from the root, but the same position can be
// reached at different depths: they are stored as the distance from the
// position itself.
static int score_to_table(int score, int ply) {
   return score >= mate_in_max_ply ? score + ply : score <= -mate_in_max_ply ? score - ply : score;
}
static int score_from_table(int score, int ply) {
   return score >= mate_in_max_ply ? score - ply : score <= -mate_in_max_ply ? score + ply : score;
}

size_t TranspositionTable::group_megabytes(const std::string& groups, const std::string& root) {
   size_t bytes = std::numeric_limits<size_t>::max();
   std::ifstream file{ groups };
   // Each line is "number:controllers:/path", without controllers in the second version
   for (std::string line; std::getline(file, line); ) {
      const size_t first = line.find(':');
      const size_t second = first == std::string::npos ? first : line.find(':', first + 1);
      if (second == std::string::npos) continue;
      const std::string controllers = ',' + line.substr(first + 1, second - first - 1) + ',';
      const bool is_v2 = controllers == ",,";
      if (!is_v2 && controllers.find(",memory,") == std::string::npos) continue;
      const std::string directory = root + (is_v2 ? "" : "/memory");
      // The limits of the outer groups hold too. Inside a container the path can be the
      // one seen from outside, which doesn't exist: only the root is found then.
      for (std::string path = line.substr(second + 1); ; path.erase(path.rfind('/'))) {
         std::ifstream limit{ directory + path + (is_v2 ? "/memory.max" : "/memory.limit_in_bytes") };
         size_t value = 0;
         // "max" isn't a number: no limit
         if (limit >> value) bytes = std::min(bytes, value);
         if (path.find('/') == std::string::npos) break;
      }
   }
   return bytes / 1024 / 1024;
}

size_t TranspositionTable::max_megabytes() {
   // The index is computed from 32 bits
   constexpr size_t max = size_t(1) << 18;
   size_t memory = max;
#ifdef _SC_PHYS_PAGES
   const long pages = sysconf(_SC_PHYS_PAGES);
   const long page_size = sysconf(_SC_PAGESIZE);
   if (pages > 0 && page_size > 0) memory = std::min(memory, size_t(pages) / 1024 * size_t(page_size) / 1024);
#endif
#ifdef RLIMIT_AS
   // The limit of this program, set by "ulimit -v" for example
   rlimit limit{};
   if (getrlimit(RLIMIT_AS, &limit) == 0 && limit.rlim_cur != RLIM_INFINITY) {
      memory = std::min<size_t>(memory, limit.rlim_cur / 1024 / 1024);
   }
#endif
   memory = std::min(memory, group_megabytes());
   // Linux also knows how much of it isn't used by the other programs
   std::ifstream info{ "/proc/meminfo" };
   for (std::string line; std::getline(info, line); ) {
      std::istringstream fields{ line };
      std::string name;
      size_t kilobytes = 0;
      if (fields >> name >> kilobytes && name == "MemAvailable:") memory = std::min(memory, kilobytes / 1024);
   }
   return std::max<size_t>(1, memory / 4 * 3);
}

TranspositionTable::TranspositionTable(size_t megabytes) {
   resize(megabytes);
}

size_t TranspositionTable::resize(size_t megabytes) {
   // Free the previous table first, there may be no room for both
   buckets_.reset();
   megabytes = std::clamp<size_t>(megabytes, 1, max_megabytes());
   for (size_t count = megabytes * 1024 * 1024 / sizeof(Bucket); count > 0; count /= 2) {
      buckets_.reset(new (std::nothrow) Bucket[count]);
      if (buckets_) {
         bucket_count_ = count;
         return count * sizeof(Bucket) / 1024 / 1024;
      }
   }
   throw std::bad_alloc{};
}

void TranspositionTable::clear() {
   for (uint64_t i = 0; i < bucket_count_; ++i) {
      for (auto& entry: buckets_[i].entries) {
         entry.key_xor_data.store(0, std::memory_order_relaxed);
         entry.data.store(0, std::memory_order_relaxed);
      }
   }
   generation_ = 0;
}

bool TranspositionTable::probe(Key key, int ply, TTData& data) const {
   for (const auto& entry: bucket(key).entries) {
      const uint64_t word = entry.data.load(std::memory_order_relaxed);
      if ((entry.key_xor_data.load(std::memory_order_relaxed) ^ word) == key && word) {
         data = unpack(word);
         data.score = score_from_table(data.score, ply);
         return true;
      }
   }
   return false;
}

void TranspositionTable::store(Key key, int ply, const TTData& data) {
   Entry* victim = nullptr;
   int lowest = INT_MAX;
   TTData stored = data;
   stored.score = score_to_table(data.score, ply);

   for (auto& entry: bucket(key).entries) {
      const uint64_t word = entry.data.load(std::memory_order_relaxed);
      const TTData old = unpack(word);
      if ((entry.key_xor_data.load(std::memory_order_relaxed) ^ word) == key && word) {
         const bool same_search = generation_of(word) == generation_;
         // A much deeper result is worth more than the latest one
         if (data.bound != ExactBound && same_search && data.depth + 4 <= old.depth) return;
         if (!stored.move) stored.move = old.move;
         victim = &entry;
         break;
      }
      // Replace shallow and old entries first
      const int age = (generation_ - generation_of(word)) & generation_mask;
      const int value = word ? old.depth - 8 * age : INT_MIN;
      if (value < lowest) {
         lowest = value;
         victim = &entry;
      }
   }
   const uint64_t word = pack(stored, generation_);
   victim->key_xor_data.store(key ^ word, std::memory_order_relaxed);
   victim->data.store(word, std::memory_order_relaxed);
}

int TranspositionTable::hashfull() const {
   const uint64_t sample = std::min<uint64_t>(bucket_count_, 1000);
   int used = 0;
   for (uint64_t i = 0; i < sample; ++i) {
      for (const auto& entry: buckets_[i].entries) {
         const uint64_t word = entry.data.load(std::memory_order_relaxed);
         used += word && generation_of(word) == generation_;
      }
   }
   return int(used * 1000 / (sample * bucket_size));
}

} // namespace Chess
