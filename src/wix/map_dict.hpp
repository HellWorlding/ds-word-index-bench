// std::map(레드블랙 트리)을 공통 ADT에 맞춘 어댑터. 모든 대조 테스트의 기준 구현이다.
// 설계: architect.md 4.4절.
#pragma once

#include <cstddef>
#include <map>
#include <span>
#include <string_view>

#include "wix/core.hpp"
#include "wix/counting_allocator.hpp"
#include "wix/dictionary.hpp"

namespace wix {

class MapDict {
  struct Less {
    using is_transparent = void;
    const StringPool* pool;
    bool operator()(Ref a, Ref b) const noexcept {
      return compare(pool->view(a), pool->view(b)) < 0;
    }
    bool operator()(Ref a, std::string_view b) const noexcept {
      return compare(pool->view(a), b) < 0;
    }
    bool operator()(std::string_view a, Ref b) const noexcept {
      return compare(a, pool->view(b)) < 0;
    }
  };
  using Alloc = CountingAllocator<std::pair<const Ref, Id>>;
  using Map = std::map<Ref, Id, Less, Alloc>;

 public:
  class Cursor {
   public:
    Cursor(Map::const_iterator it, Map::const_iterator end) : it_(it), end_(end) {}
    [[nodiscard]] bool valid() const { return it_ != end_; }
    [[nodiscard]] Ref key() const { return it_->first; }
    [[nodiscard]] Id id() const { return it_->second; }
    void next() { ++it_; }

   private:
    Map::const_iterator it_;
    Map::const_iterator end_;
  };

  explicit MapDict(const StringPool& pool) : map_(Less{&pool}, Alloc{&bytes_}) {}
  MapDict(const MapDict&) = delete;
  MapDict& operator=(const MapDict&) = delete;

  void build(std::span<const Entry> entries) {
    map_.clear();
    // 정렬된 입력이면 끝 위치 힌트 덕분에 원소당 O(1)이다. 아니어도 결과는 같다.
    for (const Entry& e : entries) map_.emplace_hint(map_.end(), e.key, e.id);
  }

  [[nodiscard]] Id find(std::string_view word) const {
    const auto it = map_.find(word);
    return it == map_.end() ? kNotFound : it->second;
  }

  bool insert(Ref key, Id id) { return map_.emplace(key, id).second; }

  bool erase(std::string_view word) {
    const auto it = map_.find(word);
    if (it == map_.end()) return false;
    map_.erase(it);
    return true;
  }

  [[nodiscard]] std::size_t size() const { return map_.size(); }
  [[nodiscard]] Stats stats() const { return Stats{bytes_, map_.size()}; }

  [[nodiscard]] Cursor lower_bound(std::string_view word) const {
    return Cursor(map_.lower_bound(word), map_.end());
  }

 private:
  std::size_t bytes_ = 0;  // map_보다 먼저 선언해야 한다. 할당자가 가리킨다.
  Map map_;
};

static_assert(OrderedDictionary<MapDict>);

}  // namespace wix
