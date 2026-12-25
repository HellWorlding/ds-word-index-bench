#define WIX_COUNT
// 핫/콜드 조합기의 계수 테스트. 이 파일만 계수 빌드(WIX_COUNT)로 컴파일된다.
// 요구사항: prd/05-requirements.md의 H4. 비용 모형: prd/02-predictions.md.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "wix/hash_dict.hpp"
#include "wix/hot_cold.hpp"
#include "wix/map_dict.hpp"
#include "wix/sorted_vector_dict.hpp"

namespace {

using wix::Counters;
using wix::Entry;
using wix::HashDict;
using wix::HotCold;
using wix::Id;
using wix::kNotFound;
using wix::MapDict;
using wix::SortedVectorDict;
using wix::test::TestData;

// 0..n-1에서 무작위로 고른 k개.
std::vector<Id> random_ids(std::size_t n, std::size_t k, std::uint64_t seed) {
  std::vector<Id> ids(n);
  for (std::size_t i = 0; i < n; ++i) ids[i] = static_cast<Id>(i);
  std::mt19937_64 rng(seed);
  std::shuffle(ids.begin(), ids.end(), rng);
  ids.resize(std::min(k, n));
  return ids;
}

// f를 돌리는 동안 오른 계수.
template <class F>
Counters measure(F&& f) {
  wix::reset_counters();
  f();
  return wix::counters();
}

// words를 전부 조회하고 계수를 돌려준다. 조회 결과가 있어야 하는지도 확인한다.
template <class D>
Counters find_all(const D& d, const std::vector<std::string>& words, bool expect_found) {
  return measure([&] {
    for (const std::string& w : words) WIX_CHECK((d.find(w) != kNotFound) == expect_found);
  });
}

// H4: 조회마다 hot_hits, cold_hits, misses 중 정확히 하나가 오른다.
template <class Hot, class Cold>
void test_hit_counters(const char* name, const TestData& t) {
  const std::size_t n = t.entries.size();
  for (std::size_t k : {std::size_t{0}, std::size_t{1}, std::size_t{100}, n / 3, n}) {
    const std::vector<Id> hot = random_ids(n, k, 500 + k);
    HotCold<Hot, Cold> d(t.pool, hot);

    // 적재는 조회 계수를 건드리지 않는다.
    Counters c = measure([&] { d.build(t.entries); });
    WIX_CHECK(c.hot_hits == 0 && c.cold_hits == 0 && c.misses == 0);
    WIX_CHECK(d.hot_size() == k && d.cold_size() == n - k);

    // 있는 단어 전부: 핫 단어 수만큼 핫 적중, 나머지는 콜드 적중.
    c = find_all(d, t.present, true);
    WIX_CHECK(c.hot_hits == k);
    WIX_CHECK(c.cold_hits == n - k);
    WIX_CHECK(c.misses == 0);

    // 없는 단어 전부: 모두 실패.
    c = find_all(d, t.absent, false);
    WIX_CHECK(c.hot_hits == 0 && c.cold_hits == 0);
    WIX_CHECK(c.misses == t.absent.size());

    // 섞인 조회 N회: 셋의 합이 N이고 각각 기대한 수와 같다.
    std::mt19937_64 rng(900 + k);
    const std::size_t n_finds = 50000;
    std::uint64_t want_hot = 0, want_cold = 0, want_miss = 0;
    std::vector<const std::string*> queries;
    for (std::size_t i = 0; i < n_finds; ++i) {
      if (rng() % 4 == 0) {
        queries.push_back(&t.absent[rng() % t.absent.size()]);
        ++want_miss;
      } else {
        const std::size_t j = rng() % n;
        queries.push_back(&t.present[j]);
        ++(d.is_hot(static_cast<Id>(j)) ? want_hot : want_cold);
      }
    }
    c = measure([&] {
      for (const std::string* q : queries) (void)d.find(*q);
    });
    WIX_CHECK(c.hot_hits + c.cold_hits + c.misses == n_finds);
    WIX_CHECK(c.hot_hits == want_hot);
    WIX_CHECK(c.cold_hits == want_cold);
    WIX_CHECK(c.misses == want_miss);

    // insert, erase, 불변식 검사는 조회 계수를 건드리지 않는다.
    c = measure([&] {
      WIX_CHECK(!d.insert(t.entries[0].key, 0));
      WIX_CHECK(d.erase(t.present[0]));
      WIX_CHECK(d.insert(t.entries[0].key, 0));
      WIX_CHECK(!d.erase(t.absent[0]));
      WIX_CHECK(d.check_invariants());
    });
    WIX_CHECK(c.hot_hits == 0 && c.cold_hits == 0 && c.misses == 0);
  }
  std::printf("[%s] 적중 계수(H4) 통과\n", name);
}

// 비용 모형의 재료: (정렬 배열, 정렬 배열)에서 조회 한 번의 비교 횟수.
//   핫 적중  = 핫(k개) 조회 비용
//   콜드 적중 = 핫을 헛짚은 비용 + 콜드(n-k개) 조회 비용
//   실패    = 핫을 헛짚은 비용 + 콜드를 헛짚은 비용
// 조합기가 덧붙이는 비교가 없는지는 따로 만든 두 정렬 배열과 총 횟수가 정확히 같은지로 보고,
// 그 값이 이분 탐색다운지는 log2로 느슨하게 본다.
void test_cost_model(const TestData& t) {
  const std::size_t n = t.entries.size();
  const double n_absent = static_cast<double>(t.absent.size());

  // 원소 m개짜리 정렬 배열 조회의 비교 횟수 범위. lower_bound가 floor(log2 m)~floor(log2 m)+1회,
  // 그 뒤 같은지 확인하는 비교가 0~1회다.
  const auto lo = [](std::size_t m) { return std::log2(static_cast<double>(m)) - 1.0; };
  const auto hi = [](std::size_t m) { return std::log2(static_cast<double>(m)) + 2.5; };

  // 기준: 단일 정렬 배열.
  SortedVectorDict single(t.pool);
  single.build(t.entries);
  const double single_hit =
      static_cast<double>(find_all(single, t.present, true).compares) / static_cast<double>(n);
  const double single_miss =
      static_cast<double>(find_all(single, t.absent, false).compares) / n_absent;
  WIX_CHECK(single_hit >= lo(n) && single_hit <= hi(n));
  WIX_CHECK(single_miss >= lo(n) && single_miss <= hi(n));

  std::printf("[비용 모형] n = %zu, 단일 정렬 배열: 적중 %.3f, 실패 %.3f (log2 n = %.3f)\n", n,
              single_hit, single_miss, std::log2(static_cast<double>(n)));
  std::printf("%8s %10s %10s %10s %10s %12s\n", "k", "핫 적중", "콜드 적중", "실패", "log2 k",
              "log2(n-k)");

  for (std::size_t k : {std::size_t{16}, std::size_t{256}, std::size_t{4096}, std::size_t{10000}}) {
    const std::vector<Id> hot = random_ids(n, k, 300 + k);
    HotCold<SortedVectorDict, SortedVectorDict> d(t.pool, hot);
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == k && d.cold_size() == n - k);

    std::vector<Entry> hot_entries, cold_entries;
    std::vector<std::string> hot_words, cold_words;
    for (std::size_t i = 0; i < n; ++i) {
      const bool is_hot = d.is_hot(t.entries[i].id);
      (is_hot ? hot_entries : cold_entries).push_back(t.entries[i]);
      (is_hot ? hot_words : cold_words).push_back(t.present[i]);
    }
    SortedVectorDict hot_alone(t.pool);
    SortedVectorDict cold_alone(t.pool);
    hot_alone.build(hot_entries);
    cold_alone.build(cold_entries);

    // 핫 적중.
    Counters c = find_all(d, hot_words, true);
    WIX_CHECK(c.hot_hits == k && c.cold_hits == 0 && c.misses == 0);
    WIX_CHECK(c.compares == find_all(hot_alone, hot_words, true).compares);
    const double hot_hit = static_cast<double>(c.compares) / static_cast<double>(k);

    // 콜드 적중.
    c = find_all(d, cold_words, true);
    WIX_CHECK(c.hot_hits == 0 && c.cold_hits == n - k && c.misses == 0);
    WIX_CHECK(c.compares == find_all(hot_alone, cold_words, false).compares +
                                find_all(cold_alone, cold_words, true).compares);
    const double cold_hit = static_cast<double>(c.compares) / static_cast<double>(n - k);

    // 실패.
    c = find_all(d, t.absent, false);
    WIX_CHECK(c.hot_hits == 0 && c.cold_hits == 0 && c.misses == t.absent.size());
    WIX_CHECK(c.compares == find_all(hot_alone, t.absent, false).compares +
                                find_all(cold_alone, t.absent, false).compares);
    const double miss = static_cast<double>(c.compares) / n_absent;

    std::printf("%8zu %10.3f %10.3f %10.3f %10.3f %12.3f\n", k, hot_hit, cold_hit, miss,
                std::log2(static_cast<double>(k)), std::log2(static_cast<double>(n - k)));

    // 핫 적중은 k개짜리 이분 탐색, 콜드 적중과 실패는 두 이분 탐색의 합이다.
    WIX_CHECK(hot_hit >= lo(k) && hot_hit <= hi(k));
    WIX_CHECK(cold_hit >= lo(k) + lo(n - k) && cold_hit <= hi(k) + hi(n - k));
    WIX_CHECK(miss >= lo(k) + lo(n - k) && miss <= hi(k) + hi(n - k));
    // 모형이 말하는 방향: 핫 적중은 단일 구조보다 싸고, 콜드 적중과 실패는 더 비싸다.
    WIX_CHECK(hot_hit < single_hit);
    WIX_CHECK(cold_hit > single_hit);
    WIX_CHECK(miss > single_miss);
  }

  // k = 0: 빈 핫(정렬 배열)은 비교를 하지 않으므로 단일 구조와 비교 횟수가 정확히 같다.
  {
    HotCold<SortedVectorDict, SortedVectorDict> d(t.pool);
    d.build(t.entries);
    WIX_CHECK(find_all(d, t.present, true).compares == find_all(single, t.present, true).compares);
    WIX_CHECK(find_all(d, t.absent, false).compares == find_all(single, t.absent, false).compares);
  }
  // k = n: 있는 단어는 단일 구조와 같고, 없는 단어도 빈 콜드에서 비교를 더 하지 않는다.
  {
    HotCold<SortedVectorDict, SortedVectorDict> d(t.pool, random_ids(n, n, 1));
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == n);
    WIX_CHECK(find_all(d, t.present, true).compares == find_all(single, t.present, true).compares);
    WIX_CHECK(find_all(d, t.absent, false).compares == find_all(single, t.absent, false).compares);
  }
  std::printf("[비용 모형] 통과\n");
}

}  // namespace

int main() {
  // 이 파일은 계수 빌드여야 한다.
  wix::reset_counters();
  (void)wix::compare("a", "b");
  WIX_CHECK(wix::counters().compares == 1);

  TestData t;
  wix::test::make_test_data(t, 20000, 10000, 13);

  test_hit_counters<SortedVectorDict, SortedVectorDict>("HotCold(정렬 배열, 정렬 배열)", t);
  test_hit_counters<HashDict, HashDict>("HotCold(해시, 해시)", t);
  test_hit_counters<HashDict, SortedVectorDict>("HotCold(해시, 정렬 배열)", t);
  test_hit_counters<SortedVectorDict, MapDict>("HotCold(정렬 배열, 맵)", t);
  test_cost_model(t);

  std::printf("test_hot_cold_counts 통과\n");
  return 0;
}
