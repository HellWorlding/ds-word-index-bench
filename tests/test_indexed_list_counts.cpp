#define WIX_COUNT
// 인덱스 리스트의 비교 횟수 테스트. 이 파일에서만 계수기를 켠다 (첫 줄의 WIX_COUNT).
// 요구사항 L3: find의 비교 횟수는 ⌈log₂(idx 길이)⌉ + g + 작은 상수 이하.
// 꼬리 빠른 경로의 비교 횟수도 여기서 확인한다.
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "wix/indexed_list.hpp"

namespace {

using wix::Entry;
using wix::GapPolicy;
using wix::IndexedList;

// ⌈log₂ m⌉. m이 0이나 1이면 0.
std::size_t ceil_log2(std::size_t m) {
  return m <= 1 ? 0 : static_cast<std::size_t>(std::bit_width(m - 1));
}

// find 한 번의 비교 횟수 상한.
// 이분 탐색이 ⌊log₂ m⌋ + 1 이하, 구간 안쪽 걷기가 g - 1 이하이므로 합은 ⌈log₂ m⌉ + g + 1 이하다.
std::size_t find_bound(const IndexedList& d) { return ceil_log2(d.index_size()) + d.gap() + 1; }

std::uint64_t count_find(const IndexedList& d, const std::string& w, wix::Id expected) {
  wix::reset_counters();
  const wix::Id got = d.find(w);
  const std::uint64_t c = wix::counters().compares;
  WIX_CHECK(got == expected);
  return c;
}

void test_find_counts(const wix::test::TestData& t, GapPolicy policy, const char* name) {
  IndexedList d(t.pool, policy);
  d.build(t.entries);
  const std::size_t bound = find_bound(d);

  std::uint64_t hit_sum = 0, hit_max = 0, miss_sum = 0, miss_max = 0;
  for (std::size_t i = 0; i < t.present.size(); ++i) {
    const std::uint64_t c = count_find(d, t.present[i], t.entries[i].id);
    WIX_CHECK(c >= 1);  // C6: 비교는 공통 비교 함수를 거친다.
    WIX_CHECK(c <= bound);
    hit_sum += c;
    hit_max = std::max(hit_max, c);
  }
  for (const std::string& w : t.absent) {
    const std::uint64_t c = count_find(d, w, wix::kNotFound);
    WIX_CHECK(c <= bound);
    miss_sum += c;
    miss_max = std::max(miss_max, c);
  }
  // 모든 키보다 앞이거나 뒤인 단어도 상한 안이어야 한다.
  WIX_CHECK(count_find(d, std::string{}, wix::kNotFound) <= bound);
  WIX_CHECK(count_find(d, std::string(20, 'z'), wix::kNotFound) <= bound);

  std::printf("%-10s n=%zu g=%-5zu idx=%-6zu 상한=%-5zu | 있는 단어: 평균 %8.2f 최대 %5llu | "
              "없는 단어: 평균 %8.2f 최대 %5llu\n",
              name, d.size(), d.gap(), d.index_size(), bound,
              static_cast<double>(hit_sum) / static_cast<double>(t.present.size()),
              static_cast<unsigned long long>(hit_max),
              static_cast<double>(miss_sum) / static_cast<double>(t.absent.size()),
              static_cast<unsigned long long>(miss_max));
}

// 삽입·삭제로 간격이 여유 구간 안에서 움직인 뒤에도 상한이 지켜지는가.
void test_find_counts_after_updates(const wix::test::TestData& t, GapPolicy policy) {
  IndexedList d(t.pool, policy);
  const std::size_t n = t.entries.size();
  // 뒤쪽 절반을 먼저, 앞쪽 절반을 나중에 넣는다. 그다음 셋 중 하나를 지운다.
  for (std::size_t i = n / 2; i < n; ++i) WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
  for (std::size_t i = 0; i < n / 2; ++i) WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
  for (std::size_t i = 0; i < n; i += 3) WIX_CHECK(d.erase(t.present[i]));
  WIX_CHECK(d.check_invariants());
  const std::size_t bound = find_bound(d);
  for (std::size_t i = 0; i < n; ++i) {
    const wix::Id expected = i % 3 == 0 ? wix::kNotFound : t.entries[i].id;
    WIX_CHECK(count_find(d, t.present[i], expected) <= bound);
  }
}

// 꼬리 빠른 경로의 비교 횟수.
void test_insert_counts(const wix::test::TestData& t, GapPolicy policy, const char* name) {
  const std::size_t n = t.entries.size();

  // 오름차순 삽입: 첫 원소는 0번, 그 뒤로는 꼬리와 한 번만 비교한다.
  {
    IndexedList d(t.pool, policy);
    for (std::size_t i = 0; i < n; ++i) {
      wix::reset_counters();
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      WIX_CHECK(wix::counters().compares == (i == 0 ? 0u : 1u));
    }
    WIX_CHECK(d.check_invariants());
  }

  // 꼬리에서 dist칸 앞 자리에 하나만 넣는다.
  IndexedList probe(t.pool, policy);
  probe.build(t.entries);
  const std::size_t g = probe.gap();
  const auto insert_cost = [&](std::size_t dist) {
    const std::size_t i = n - 1 - dist;
    std::vector<Entry> base = t.entries;
    base.erase(base.begin() + static_cast<long>(i));
    IndexedList d(t.pool, policy);
    d.build(base);
    wix::reset_counters();
    WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    const std::uint64_t c = wix::counters().compares;
    WIX_CHECK(d.check_invariants());
    return std::pair<std::uint64_t, std::size_t>{c, find_bound(d)};
  };

  // 조금 늦은 키: 꼬리 1번 + 뒤로 걸으며 dist번. 이분 탐색은 하지 않는다.
  for (std::size_t dist : {std::size_t{1}, std::size_t{2}, g / 2, g - 1, g}) {
    if (dist == 0 || dist > g || dist >= n) continue;
    WIX_CHECK(insert_cost(dist).first == 1 + dist);
  }
  // 많이 늦은 키: 꼬리 1번 + 뒤로 g번을 쓰고도 못 찾아서 이분 탐색으로 넘어간다.
  std::uint64_t far_max = 0;
  for (std::size_t dist : {g + 1, 2 * g, n / 2, n - 1}) {
    if (dist >= n) continue;
    const auto [c, bound] = insert_cost(dist);
    WIX_CHECK(c > 1 + g);
    WIX_CHECK(c <= 1 + g + bound);
    far_max = std::max(far_max, c);
  }
  std::printf("%-10s 삽입 비교 횟수: 꼬리에 붙이기 1, 꼬리에서 d칸 앞(d ≤ g=%zu) 1+d, "
              "더 먼 자리 최대 %llu\n",
              name, g, static_cast<unsigned long long>(far_max));
}

}  // namespace

int main() {
  wix::test::TestData t;
  wix::test::make_test_data(t, 20000, 10000, 7);

  const std::vector<std::pair<GapPolicy, const char*>> policies = {
      {GapPolicy::sqrt(), "sqrt"},        {GapPolicy::log_count(), "log_count"},
      {GapPolicy::fixed(1), "fixed 1"},   {GapPolicy::fixed(8), "fixed 8"},
      {GapPolicy::fixed(64), "fixed 64"},
  };

  std::printf("find 한 번의 비교 횟수 (무작위 2만 단어 사전, 없는 단어 1만)\n");
  for (const auto& [policy, name] : policies) test_find_counts(t, policy, name);
  for (const auto& [policy, name] : policies) {
    if (policy.kind() == GapPolicy::Kind::kLogCount) continue;  // 삽입이 느려서 아래 작은 사전으로 본다.
    test_find_counts_after_updates(t, policy);
  }

  wix::test::TestData small;
  wix::test::make_test_data(small, 3000, 0, 9);
  test_find_counts_after_updates(small, GapPolicy::log_count());
  for (const auto& [policy, name] : policies) test_insert_counts(small, policy, name);

  std::printf("통과\n");
  return 0;
}
