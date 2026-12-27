#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "utils.hpp"

namespace Chess
{

// What a stored score says about the real one
enum Bound : uint8_t { NoBound, UpperBound, LowerBound, ExactBound };

struct TTData {
   Move move{};
   int score = 0;
   int eval = 0;
   int depth = 0;
   Bound bound = NoBound;
};

/*
  A cache of the positions already searched, shared by all the search threads.

  There is no lock: each entry is two atomic words, the key being stored xored
  with the data. If two threads write the same entry at the same time, the
  mix of the two doesn't match any key and is simply not found. The technique
  is described in "A lock-less transposition table implementation for parallel
  search chess engines" by R. Hyatt and T. Mann.
*/
class TranspositionTable {
public:
   explicit TranspositionTable(size_t megabytes = 16);

   /*!
      Change the size, which also clears the table. It is reduced if there isn't
      enough memory, see `max_megabytes()`.
      @return the size obtained in megabytes, 0 if it is less than one.
   */
   size_t resize(size_t megabytes);
   /*!
      The largest table that can be asked for now: 3/4 of the memory that this
      program can have, and that isn't used by other ones. Many systems accept to
      give more than they have, and kill the program when it is used.
   */
   static size_t max_megabytes();
   /*!
      The memory in megabytes that Linux gives to the container or to the group of
      programs which this one belongs to, a huge number if there is no limit.
      @param groups: the file with the names of the groups
      @param root: the directory with their limits
   */
   static size_t group_megabytes(const std::string& groups = "/proc/self/cgroup", const std::string& root = "/sys/fs/cgroup");
   void clear();
   //! To be called before each search: entries of the older ones are replaced first.
   void new_search() { generation_ = (generation_ + 1) & generation_mask; }

   //! @param ply: distance from the root, see `score_to_table()`
   bool probe(Key key, int ply, TTData& data) const;
   void store(Key key, int ply, const TTData& data);
   void prefetch(Key key) const { __builtin_prefetch(&bucket(key)); }

   //! How much of the table was written by the current search, per thousand.
   int hashfull() const;

private:
   static constexpr int bucket_size = 4;
   static constexpr unsigned generation_mask = 63;

   struct Entry {
      std::atomic<uint64_t> key_xor_data{ 0 };
      std::atomic<uint64_t> data{ 0 };
   };
   // One cache line
   struct alignas(64) Bucket {
      Entry entries[bucket_size];
   };

   Bucket& bucket(Key key) const { return buckets_[((key >> 32) * bucket_count_) >> 32]; }

   std::unique_ptr<Bucket[]> buckets_;
   uint64_t bucket_count_ = 0;
   unsigned generation_ = 0;
};

} // namespace Chess
