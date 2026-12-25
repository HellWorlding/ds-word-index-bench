// 정렬된 std::vector와 이분 탐색을 공통 ADT에 맞춘 어댑터. 가장 단순한 정렬 구조다.
// 설계: architect.md 4.4절.
#pragma once

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "wix/core.hpp"
#include "wix/counting_allocator.hpp"
#include "wix/dictionary.hpp"

namespace wix {

class SortedVectorDict {
  using Alloc = CountingAllocator<Entry>;
  using Vec = std::vector<Entry, Alloc>;

 public:
  class Cursor {
   public:
    Cursor(const Entry* p, const Entry* end) : p_(p), end_(end) {}
    [[nodiscard]] bool valid() const { return p_ != end_; }
    [[nodiscard]] Ref key() const { return p_->key; }
    [[nodiscard]] Id id() const { return p_->id; }
    void next() { ++p_; }

   private:
    const Entry* p_;
    const Entry* end_;
  };

  explicit SortedVectorDict(const StringPool& pool) : pool_(&pool), vec_(Alloc{&bytes_}) {}
  SortedVectorDict(const SortedVectorDict&) = delete;
  SortedVectorDict& operator=(const SortedVectorDict&) = delete;

  void build(std::span<const Entry> entries) {
    vec_.assign(entries.begin(), entries.end());
    if (!is_sorted_entries(*pool_, entries)) {
      std::sort(vec_.begin(), vec_.end(), [this](const Entry& a, const Entry& b) {
        return compare(pool_->view(a.key), pool_->view(b.key)) < 0;
      });
    }
  }

  [[nodiscard]] Id find(std::string_view word) const {
    const auto it = lower(word);
    if (it == vec_.end() || compare(pool_->view(it->key), word) != 0) return kNotFound;
    return it->id;
  }

  bool insert(Ref key, Id id) {
    const std::string_view word = pool_->view(key);
    const auto it = lower(word);
    if (it != vec_.end() && compare(pool_->view(it->key), word) == 0) return false;
    vec_.insert(it, Entry{key, id});
    return true;
  }

  bool erase(std::string_view word) {
    const auto it = lower(word);
    if (it == vec_.end() || compare(pool_->view(it->key), word) != 0) return false;
    vec_.erase(it);
    return true;
  }

  [[nodiscard]] std::size_t size() const { return vec_.size(); }
  [[nodiscard]] Stats stats() const { return Stats{bytes_, 0}; }

  [[nodiscard]] Cursor lower_bound(std::string_view word) const {
    const auto it = lower(word);
    return Cursor(vec_.data() + (it - vec_.begin()), vec_.data() + vec_.size());
  }

 private:
  [[nodiscard]] Vec::const_iterator lower(std::string_view word) const {
    return std::lower_bound(vec_.begin(), vec_.end(), word,
                            [this](const Entry& e, std::string_view w) {
                              return compare(pool_->view(e.key), w) < 0;
                            });
  }

  const StringPool* pool_;
  std::size_t bytes_ = 0;  // vec_보다 먼저 선언해야 한다. 할당자가 가리킨다.
  Vec vec_;
};

static_assert(OrderedDictionary<SortedVectorDict>);

}  // namespace wix
