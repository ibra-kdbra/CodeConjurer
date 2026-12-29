#include "lanthorn/pool.h"

#include <algorithm>
#include <system_error>

namespace lanthorn {
namespace {
// The pool whose piece this thread is working on, to notice loops inside of loops.
thread_local const void* current = nullptr;

class Mark {
 public:
  explicit Mark(const void* pool) : before_(current) { current = pool; }
  ~Mark() { current = before_; }
  Mark(const Mark&) = delete;
  Mark& operator=(const Mark&) = delete;

 private:
  const void* before_;
};
}  // namespace

Pool::Pool(int threads) {
  if (threads <= 0) threads = static_cast<int>(std::thread::hardware_concurrency());  // 0 if the number is not known
  threads = std::clamp(threads, 1, kMost);
  workers_.reserve(static_cast<std::size_t>(threads - 1));
  try {
    for (int i = 1; i < threads; ++i) workers_.emplace_back([this] { serve(); });
  } catch (const std::system_error&) {
    // The system has no more threads. The ones that exist do the work.
  }
}

Pool::~Pool() {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    stop_ = true;
  }
  work_.notify_all();
  for (std::thread& worker : workers_) worker.join();
}

void Pool::each(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& work) {
  if (count == 0) return;
  grain = std::max<std::size_t>(1, grain);
  if (current == this || workers_.empty() || count <= grain) {
    for (std::size_t begin = 0; begin < count; begin += std::min(grain, count - begin)) work(begin, begin + std::min(grain, count - begin));
    return;
  }
  const std::lock_guard<std::mutex> only(callers_);
  Job job{count, grain, &work, 0, nullptr, 0};
  std::unique_lock<std::mutex> lock(mutex_);
  job_ = &job;
  // Waking a thread costs more than a small piece of work, so only as many as there are pieces.
  const std::size_t pieces = (count + grain - 1) / grain;
  if (pieces > workers_.size()) {
    work_.notify_all();
  } else {
    for (std::size_t i = 1; i < pieces; ++i) work_.notify_one();
  }
  help(lock, job);
  job_ = nullptr;
  done_.wait(lock, [this] { return busy_ == 0; });
  if (job.failure) std::rethrow_exception(job.failure);
}

// Takes pieces until none is left. The mutex is held on entry and on return.
void Pool::help(std::unique_lock<std::mutex>& lock, Job& job) {
  const Mark mark(this);
  while (job.next < job.count) {
    const std::size_t begin = job.next;
    const std::size_t end = begin + std::min(job.grain, job.count - begin);
    job.next = end;
    lock.unlock();
    std::exception_ptr failure;
    try {
      (*job.work)(begin, end);
    } catch (...) {
      failure = std::current_exception();
    }
    lock.lock();
    if (failure && (!job.failure || begin < job.failed_at)) {
      job.failure = failure;
      job.failed_at = begin;
    }
  }
}

void Pool::serve() {
  std::unique_lock<std::mutex> lock(mutex_);
  while (true) {
    work_.wait(lock, [this] { return stop_ || (job_ != nullptr && job_->next < job_->count); });
    if (stop_) return;
    ++busy_;
    help(lock, *job_);
    if (--busy_ == 0) done_.notify_all();
  }
}

}  // namespace lanthorn
