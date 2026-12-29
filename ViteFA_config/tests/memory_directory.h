#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "core/storage.h"

namespace vitefa::test {

struct Crash {};

// A directory that knows what would survive a power failure: only what was synchronised. `before_step` is called
// before each operation that changes something and can throw StorageError (full disk) or Crash.
class MemoryDirectory : public Directory {
 public:
  struct Content {
    std::string now;
    std::string durable;
  };
  std::function<void(const char* operation)> before_step;
  std::size_t space = SIZE_MAX;  // bytes that can still be written

  std::unique_ptr<StoredFile> open(const std::string& name) override {
    const auto found = now_.find(name);
    if (found == now_.end()) return nullptr;
    return std::make_unique<File>(*this, found->second);
  }
  std::unique_ptr<StoredFile> create(const std::string& name) override {
    step("create");
    now_[name] = std::make_shared<Content>();
    return std::make_unique<File>(*this, now_[name]);
  }
  void rename(const std::string& from, const std::string& to) override {
    step("rename");
    now_[to] = now_.at(from);
    now_.erase(from);
  }
  void remove(const std::string& name) override {
    step("remove");
    now_.erase(name);
  }
  void sync() override {
    step("sync directory");
    durable_ = now_;
  }
  std::string path(const std::string& name) const override { return "memory/" + name; }

  // What is there after a power failure. Of the bytes that were not synchronised the given share has arrived.
  std::unique_ptr<MemoryDirectory> after_power_failure(double share, bool names_arrived) const {
    auto result = std::make_unique<MemoryDirectory>();
    for (const auto& [name, content] : names_arrived ? now_ : durable_) {
      auto copy = std::make_shared<Content>();
      copy->now = content->durable;
      if (content->now.size() > content->durable.size() &&
          content->now.compare(0, content->durable.size(), content->durable) == 0) {
        const std::size_t extra = content->now.size() - content->durable.size();
        copy->now += content->now.substr(content->durable.size(), static_cast<std::size_t>(static_cast<double>(extra) * share));
      }
      copy->durable = copy->now;
      result->now_[name] = copy;
    }
    result->durable_ = result->now_;
    return result;
  }
  std::unique_ptr<MemoryDirectory> copy() const {
    auto result = std::make_unique<MemoryDirectory>();
    for (const auto& [name, content] : now_) result->now_[name] = std::make_shared<Content>(*content);
    result->durable_ = result->now_;
    return result;
  }
  std::string& content(const std::string& name) { return now_.at(name)->now; }
  bool has(const std::string& name) const { return now_.count(name) != 0; }

 private:
  void step(const char* operation) {
    if (before_step) before_step(operation);
  }

  class File : public StoredFile {
   public:
    File(MemoryDirectory& directory, std::shared_ptr<Content> content) : directory_(directory), content_(std::move(content)) {}
    std::uint64_t size() override { return content_->now.size(); }
    std::string read(std::uint64_t offset, std::size_t length) override {
      return offset >= content_->now.size() ? std::string() : content_->now.substr(static_cast<std::size_t>(offset), length);
    }
    void append(std::string_view bytes) override {
      directory_.step("append");
      if (bytes.size() > directory_.space) {
        content_->now += bytes.substr(0, directory_.space);
        directory_.space = 0;
        throw StorageError("memory: no space left");
      }
      if (directory_.space != SIZE_MAX) directory_.space -= bytes.size();
      content_->now += bytes;
    }
    void truncate(std::uint64_t size) override {
      directory_.step("truncate");
      content_->now.resize(static_cast<std::size_t>(size));
    }
    void sync() override {
      directory_.step("sync");
      content_->durable = content_->now;
    }

   private:
    MemoryDirectory& directory_;
    std::shared_ptr<Content> content_;
  };

  std::map<std::string, std::shared_ptr<Content>> now_;
  std::map<std::string, std::shared_ptr<Content>> durable_;
};

}  // namespace vitefa::test
