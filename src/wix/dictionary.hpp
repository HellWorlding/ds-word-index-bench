// 공통 ADT: 정렬 사전. 모든 구조가 구현해야 하는 연산을 concept으로 적는다.
// 설계: architect.md 2절. 결정: D11, D16, D17.
//
// 구조 D가 지켜야 하는 약속
//
//   explicit D(const StringPool& pool)
//       pool은 구조보다 오래 살아야 한다. 구조는 pool의 문자열을 복사하지 않는다.
//
//   void build(std::span<const Entry> entries)
//       기존 내용을 버리고 entries로 다시 채운다. 키는 서로 달라야 한다.
//       entries가 키 순으로 정렬되어 있지 않으면 구조 안에서 정렬한다
//       (sort_entries를 쓴다).
//
//   Id find(std::string_view word) const
//       word의 번호를 돌려준다. 없으면 kNotFound.
//
//   bool insert(Ref key, Id id)
//       key는 이미 pool에 들어 있는 문자열의 참조다. 같은 키가 이미 있으면
//       아무것도 바꾸지 않고 false를 돌려준다.
//
//   bool erase(std::string_view word)
//       지웠으면 true, 없었으면 false.
//
//   std::size_t size() const
//   Stats stats() const
//
// 정렬 구조는 추가로
//
//   Cursor lower_bound(std::string_view word) const
//       word 이상인 첫 원소를 가리키는 커서. 그런 원소가 없으면 valid()가 false다.
//       커서는 valid(), key(), id(), next()를 갖는다. next()는 키 순으로 다음 원소로 간다.
//       구조를 고치면 커서는 무효가 된다.
//
// 직접 구현한 구조는 추가로
//
//   bool check_invariants() const
//       architect.md 4절의 불변식을 전수 확인한다. 테스트가 매 연산 뒤에 부른다.
#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "wix/core.hpp"

namespace wix {

template <class C>
concept DictCursor = requires(C c, const C cc) {
  { cc.valid() } -> std::convertible_to<bool>;
  { cc.key() } -> std::same_as<Ref>;
  { cc.id() } -> std::same_as<Id>;
  c.next();
};

template <class D>
concept Dictionary = std::constructible_from<D, const StringPool&> &&
    requires(D d, const D cd, std::span<const Entry> entries, std::string_view word, Ref key,
             Id id) {
      d.build(entries);
      { cd.find(word) } -> std::same_as<Id>;
      { d.insert(key, id) } -> std::same_as<bool>;
      { d.erase(word) } -> std::same_as<bool>;
      { cd.size() } -> std::same_as<std::size_t>;
      { cd.stats() } -> std::same_as<Stats>;
    };

template <class D>
concept OrderedDictionary = Dictionary<D> && requires(const D cd, std::string_view word) {
  { cd.lower_bound(word) } -> DictCursor;
};

template <class D>
concept HasInvariantCheck = requires(const D cd) {
  { cd.check_invariants() } -> std::convertible_to<bool>;
};

// entries가 키 순으로 (엄격하게) 정렬되어 있는가.
[[nodiscard]] inline bool is_sorted_entries(const StringPool& pool,
                                            std::span<const Entry> entries) {
  for (std::size_t i = 1; i < entries.size(); ++i) {
    if (compare(pool.view(entries[i - 1].key), pool.view(entries[i].key)) >= 0) return false;
  }
  return true;
}

// entries를 키 순으로 정렬한다. build는 이 함수로 정렬한다 (D16).
inline void sort_entries(const StringPool& pool, std::vector<Entry>& entries) {
  std::sort(entries.begin(), entries.end(), [&pool](const Entry& a, const Entry& b) {
    return compare(pool.view(a.key), pool.view(b.key)) < 0;
  });
}

}  // namespace wix
