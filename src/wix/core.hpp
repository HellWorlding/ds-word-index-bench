// 모든 구조가 함께 쓰는 기본 타입, 문자열 저장소, 비교 함수.
// 설계: architect.md 2절, 3절. 결정: D12~D15.
#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <string_view>
#include <vector>

namespace wix {

// 단어의 번호. 정렬된 사전에서의 순위다 (D12).
using Id = std::uint32_t;
inline constexpr Id kNotFound = std::numeric_limits<Id>::max();

// 공유 문자열 저장소 안의 한 단어를 가리키는 8바이트 참조 (D14).
struct Ref {
  std::uint32_t off = 0;
  std::uint32_t len = 0;
};
static_assert(sizeof(Ref) == 8);

// 사전의 한 항목: 키 참조와 번호.
struct Entry {
  Ref key;
  Id id = kNotFound;
};

// 구조가 보고하는 크기 정보.
struct Stats {
  std::size_t memory_bytes = 0;  // 구조가 직접 할당한 바이트. 문자열 저장소는 뺀다.
  std::size_t node_count = 0;    // 노드 기반 구조의 노드 수. 해당 없으면 0.
};

// 모든 단어를 이어 붙여 두는 연속 메모리. 구조는 Ref만 갖고 이것을 가리킨다.
class StringPool {
 public:
  Ref add(std::string_view s) {
    assert(buf_.size() + s.size() <= std::numeric_limits<std::uint32_t>::max());
    Ref r{static_cast<std::uint32_t>(buf_.size()), static_cast<std::uint32_t>(s.size())};
    buf_.insert(buf_.end(), s.begin(), s.end());
    return r;
  }

  [[nodiscard]] std::string_view view(Ref r) const noexcept {
    return {buf_.data() + r.off, r.len};
  }

  void reserve(std::size_t bytes) { buf_.reserve(bytes); }
  [[nodiscard]] std::size_t bytes() const noexcept { return buf_.size(); }

 private:
  std::vector<char> buf_;
};

// 측정용 계수기. 올리는 코드는 WIX_COUNT를 정의한 빌드에만 들어간다 (D15).
struct Counters {
  std::uint64_t compares = 0;   // compare()와 equal() 호출 수
  std::uint64_t hashes = 0;     // hash() 호출 수
  std::uint64_t hot_hits = 0;   // 핫/콜드 조합기: 핫에서 찾은 조회
  std::uint64_t cold_hits = 0;  // 핫/콜드 조합기: 콜드에서 찾은 조회
  std::uint64_t misses = 0;     // 핫/콜드 조합기: 어디에도 없던 조회
};

inline Counters g_counters;

inline void reset_counters() noexcept { g_counters = Counters{}; }
[[nodiscard]] inline Counters counters() noexcept { return g_counters; }

#ifdef WIX_COUNT
#define WIX_COUNT_INC(field) (++::wix::g_counters.field)
#else
#define WIX_COUNT_INC(field) ((void)0)
#endif

// 바이트 단위 사전순 비교 (D13). 음수, 0, 양수를 돌려준다.
// 모든 구조와 어댑터는 키를 비교할 때 이 함수(또는 equal)만 쓴다.
[[nodiscard]] inline int compare(std::string_view a, std::string_view b) noexcept {
  WIX_COUNT_INC(compares);
  const std::size_t n = a.size() < b.size() ? a.size() : b.size();
  if (n != 0) {
    const int c = std::memcmp(a.data(), b.data(), n);
    if (c != 0) return c;
  }
  return static_cast<int>(a.size() > b.size()) - static_cast<int>(a.size() < b.size());
}

// 같은지만 확인한다. 해시 구조용. 비교 횟수에 포함된다.
[[nodiscard]] inline bool equal(std::string_view a, std::string_view b) noexcept {
  WIX_COUNT_INC(compares);
  return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

// 해시 구조가 쓰는 해시 함수. 해시 계산 횟수에 포함된다.
[[nodiscard]] inline std::size_t hash(std::string_view s) noexcept {
  WIX_COUNT_INC(hashes);
  return std::hash<std::string_view>{}(s);
}

}  // namespace wix
