// std::unordered_map(해시 테이블)을 공통 ADT에 맞춘 어댑터.
// 정렬 구조가 아니므로 lower_bound와 커서는 없다.
// 설계: architect.md 4.4절.
#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <unordered_map>

#include "wix/core.hpp"
#include "wix/counting_allocator.hpp"
#include "wix/dictionary.hpp"

namespace wix {

class HashDict {
  struct Hash {
    using is_transparent = void;
    const StringPool* pool;
    std::size_t operator()(Ref r) const noexcept { return hash(pool->view(r)); }
    std::size_t operator()(std::string_view s) const noexcept { return hash(s); }
  };
  struct Eq {
    using is_transparent = void;
    const StringPool* pool;
    bool operator()(Ref a, Ref b) const noexcept { return equal(pool->view(a), pool->view(b)); }
    bool operator()(Ref a, std::string_view b) const noexcept { return equal(pool->view(a), b); }
    bool operator()(std::string_view a, Ref b) const noexcept { return equal(a, pool->view(b)); }
  };
  using Alloc = CountingAllocator<std::pair<const Ref, Id>>;
  using Map = std::unordered_map<Ref, Id, Hash, Eq, Alloc>;

 public:
  explicit HashDict(const StringPool& pool) : map_(0, Hash{&pool}, Eq{&pool}, Alloc{&bytes_}) {}
  HashDict(const HashDict&) = delete;
  HashDict& operator=(const HashDict&) = delete;

  void build(std::span<const Entry> entries) {
    map_.clear();
    map_.reserve(entries.size());
    for (const Entry& e : entries) map_.emplace(e.key, e.id);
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

 private:
  std::size_t bytes_ = 0;  // map_보다 먼저 선언해야 한다. 할당자가 가리킨다.
  Map map_;
};

static_assert(Dictionary<HashDict>);

}  // namespace wix
