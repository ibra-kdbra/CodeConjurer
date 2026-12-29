// A few threads that share the work of a loop.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace lanthorn {

class Pool {
 public:
  static constexpr int kMost = 64;

  // `threads` counts the caller too; 0 takes one per processor. Fewer are used if the system does not give more.
  explicit Pool(int threads = 0);
  ~Pool();
  Pool(const Pool&) = delete;
  Pool& operator=(const Pool&) = delete;

  int threads() const { return static_cast<int>(workers_.size()) + 1; }

  // Calls work(begin, end) until every number below `count` was in exactly one call, and returns when all calls have ended. The
  // pieces are the same for every number of threads: `grain` long, only the last one can be shorter. If calls throw, the exception
  // of the first piece among them is passed on, after all others have ended. A call from inside a piece runs on the same thread.
  void each(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& work);

 private:
  struct Job {
    std::size_t count;
    std::size_t grain;
    const std::function<void(std::size_t, std::size_t)>* work;
    std::size_t next = 0;
    std::exception_ptr failure;
    std::size_t failed_at = 0;
  };
  void serve();
  void help(std::unique_lock<std::mutex>& lock, Job& job);

  std::vector<std::thread> workers_;
  std::mutex callers_;  // one loop at a time
  std::mutex mutex_;    // for everything below
  std::condition_variable work_;
  std::condition_variable done_;
  Job* job_ = nullptr;
  int busy_ = 0;
  bool stop_ = false;
};

}  // namespace lanthorn
