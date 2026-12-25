// 핫/콜드 조합기 테스트. 요구사항: prd/05-requirements.md의 H1~H5, V1~V3.
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "test_support.hpp"
#include "wix/hash_dict.hpp"
#include "wix/hot_cold.hpp"
#include "wix/map_dict.hpp"
#include "wix/sorted_vector_dict.hpp"

namespace {

using wix::Entry;
using wix::HashDict;
using wix::HotCold;
using wix::Id;
using wix::kNotFound;
using wix::MapDict;
using wix::SortedVectorDict;
using wix::test::TestData;

// H1: 어떤 조합이든 공통 ADT를 만족한다. 둘 다 정렬 구조일 때만 정렬 구조다.
static_assert(wix::Dictionary<HotCold<HashDict, HashDict>>);
static_assert(wix::Dictionary<HotCold<HashDict, SortedVectorDict>>);
static_assert(wix::OrderedDictionary<HotCold<SortedVectorDict, SortedVectorDict>>);
static_assert(wix::OrderedDictionary<HotCold<SortedVectorDict, MapDict>>);
static_assert(!wix::OrderedDictionary<HotCold<HashDict, SortedVectorDict>>);
static_assert(!wix::OrderedDictionary<HotCold<SortedVectorDict, HashDict>>);
static_assert(wix::HasInvariantCheck<HotCold<HashDict, HashDict>>);
// 조합기를 다시 조합기에 넣을 수 있다 (3단).
static_assert(wix::OrderedDictionary<
              HotCold<SortedVectorDict, HotCold<SortedVectorDict, MapDict>>>);

// 번호가 k 미만인 것 전부.
std::vector<Id> ids_below(std::size_t k) {
  std::vector<Id> ids(k);
  for (std::size_t i = 0; i < k; ++i) ids[i] = static_cast<Id>(i);
  return ids;
}

// 0..n-1에서 무작위로 고른 k개. 핫 단어가 키 순서 전체에 흩어지게 한다.
std::vector<Id> random_ids(std::size_t n, std::size_t k, std::uint64_t seed) {
  std::vector<Id> ids = ids_below(n);
  std::mt19937_64 rng(seed);
  std::shuffle(ids.begin(), ids.end(), rng);
  ids.resize(std::min(k, n));
  return ids;
}

std::vector<Id> entry_ids(const TestData& t) {
  std::vector<Id> ids;
  for (const Entry& e : t.entries) ids.push_back(e.id);
  return ids;
}

// H5: k = 0과 k = n에서 단일 구조와 같은 결과를 낸다.
template <class Hot, class Cold>
void test_extremes(const TestData& t) {
  const std::size_t n = t.entries.size();
  Hot hot_alone(t.pool);
  Cold cold_alone(t.pool);
  hot_alone.build(t.entries);
  cold_alone.build(t.entries);

  HotCold<Hot, Cold> none(t.pool);                    // 핫 집합 없음
  HotCold<Hot, Cold> zero(t.pool, ids_below(0));      // k = 0
  HotCold<Hot, Cold> all(t.pool, ids_below(n));       // k = n
  none.build(t.entries);
  zero.build(t.entries);
  all.build(t.entries);

  WIX_CHECK(none.hot_size() == 0 && none.cold_size() == n);
  WIX_CHECK(zero.hot_size() == 0 && zero.cold_size() == n);
  WIX_CHECK(all.hot_size() == n && all.cold_size() == 0);
  WIX_CHECK(none.check_invariants() && zero.check_invariants() && all.check_invariants());

  for (const std::string& w : t.present) {
    const Id expected = cold_alone.find(w);
    WIX_CHECK(expected != kNotFound);
    WIX_CHECK(hot_alone.find(w) == expected);
    WIX_CHECK(none.find(w) == expected);
    WIX_CHECK(zero.find(w) == expected);
    WIX_CHECK(all.find(w) == expected);
  }
  for (const std::string& w : t.absent) {
    WIX_CHECK(cold_alone.find(w) == kNotFound);
    WIX_CHECK(hot_alone.find(w) == kNotFound);
    WIX_CHECK(none.find(w) == kNotFound);
    WIX_CHECK(zero.find(w) == kNotFound);
    WIX_CHECK(all.find(w) == kNotFound);
  }
}

// H2, H3: 핫 집합이 "번호 k 미만"이면 핫에 min(k, n)개, 콜드에 나머지가 들어간다.
template <class Hot, class Cold>
void test_split_sizes(const TestData& t) {
  const std::size_t n = t.entries.size();
  for (std::size_t k : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{63},
                        std::size_t{64}, std::size_t{65}, n / 2, n - 1, n, n + 1, 2 * n,
                        10 * n + 7}) {
    HotCold<Hot, Cold> d(t.pool, ids_below(k));
    d.build(t.entries);
    const std::size_t expected_hot = std::min(k, n);
    WIX_CHECK(d.hot_size() == expected_hot);
    WIX_CHECK(d.cold_size() == n - expected_hot);
    WIX_CHECK(d.size() == n);
    WIX_CHECK(d.hot().size() == expected_hot);
    WIX_CHECK(d.cold().size() == n - expected_hot);
    WIX_CHECK(d.check_invariants());
    // 각 단어가 정해진 쪽에만 있다.
    for (std::size_t i = 0; i < n; i += n / 200 + 1) {
      const bool hot = i < k;
      WIX_CHECK(d.hot().find(t.present[i]) == (hot ? static_cast<Id>(i) : kNotFound));
      WIX_CHECK(d.cold().find(t.present[i]) == (hot ? kNotFound : static_cast<Id>(i)));
    }
  }
}

// k를 바꿔 가며 모든 조회를 기준 구현(MapDict)과 대조한다.
template <class Hot, class Cold>
void test_sweep(const TestData& t) {
  const std::size_t n = t.entries.size();
  MapDict ref(t.pool);
  ref.build(t.entries);
  const std::vector<Id> ids = entry_ids(t);

  for (std::size_t k : {std::size_t{0}, std::size_t{1}, std::size_t{16}, std::size_t{256},
                        std::size_t{4096}, n}) {
    for (int scattered = 0; scattered < 2; ++scattered) {
      const std::vector<Id> hot = scattered ? random_ids(n, k, 100 + k) : ids_below(k);
      HotCold<Hot, Cold> d(t.pool, hot);
      d.build(t.entries);
      WIX_CHECK(d.hot_size() == std::min(k, n));
      WIX_CHECK(d.cold_size() == n - std::min(k, n));
      for (const std::string& w : t.present) WIX_CHECK(d.find(w) == ref.find(w));
      for (const std::string& w : t.absent) WIX_CHECK(d.find(w) == ref.find(w));
      // 크기, 조회, 불변식, (정렬 구조면) 순회와 lower_bound까지 한 번 더 본다.
      wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);
    }
  }
}

// 병합 커서: 임의의 위치에서 시작해 끝까지 걸으면 기준과 같은 순서로 나온다.
template <class Hot, class Cold>
void test_merged_cursor(const TestData& t) {
  const std::size_t n = t.entries.size();
  const std::vector<Id> ids = entry_ids(t);

  std::vector<Id> even;
  for (std::size_t i = 0; i < n; i += 2) even.push_back(static_cast<Id>(i));
  std::vector<std::vector<Id>> hot_sets;
  hot_sets.push_back({});                             // 핫이 비어 있음
  hot_sets.push_back(ids_below(n));                   // 콜드가 비어 있음
  hot_sets.push_back(ids_below(1));                   // 맨 앞 하나만 핫
  hot_sets.push_back({static_cast<Id>(n - 1)});       // 맨 뒤 하나만 핫
  hot_sets.push_back(ids_below(n / 2));               // 앞 절반이 핫
  hot_sets.push_back(even);                           // 하나 걸러 하나
  hot_sets.push_back(random_ids(n, n / 10, 77));      // 흩어진 10%

  std::vector<std::string> probes = {"", "a", std::string(20, 'z')};
  for (std::size_t i = 0; i < n; i += n / 37 + 1) probes.push_back(t.present[i]);
  for (std::size_t i = 0; i < t.absent.size(); i += t.absent.size() / 37 + 1) {
    probes.push_back(t.absent[i]);
  }

  for (const std::vector<Id>& hot : hot_sets) {
    HotCold<Hot, Cold> d(t.pool, hot);
    d.build(t.entries);
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);

    for (const std::string& p : probes) {
      std::size_t i = static_cast<std::size_t>(
          std::lower_bound(t.present.begin(), t.present.end(), p) - t.present.begin());
      auto cur = d.lower_bound(p);
      for (; i < n; ++i) {
        WIX_CHECK(cur.valid());
        WIX_CHECK(t.pool.view(cur.key()) == t.present[i]);
        WIX_CHECK(cur.id() == ids[i]);
        WIX_CHECK(cur.on_hot() == d.is_hot(ids[i]));
        cur.next();
      }
      WIX_CHECK(!cur.valid());
    }
  }

  // 빈 조합기의 커서.
  HotCold<Hot, Cold> empty(t.pool, ids_below(10));
  WIX_CHECK(!empty.lower_bound("").valid());
  WIX_CHECK(!empty.lower_bound("m").valid());
}

// 핫 집합을 다루는 경계 경우들과 insert/erase가 I1(H2)을 지키는지.
template <class Hot, class Cold>
void test_hot_set_handling() {
  TestData t;
  wix::test::make_test_data(t, 1000, 200, 21);
  const std::size_t n = t.entries.size();
  const std::vector<Id> ids = entry_ids(t);

  // 핫 목록에 중복, 사전에 없는 번호, kNotFound가 섞여 있어도 된다.
  {
    const std::vector<Id> hot = {5, 5, 5, 7, 7, 999, 999, 1000, 5000, 123456, kNotFound, 0};
    HotCold<Hot, Cold> d(t.pool, hot);
    WIX_CHECK(d.is_hot(5) && d.is_hot(7) && d.is_hot(999) && d.is_hot(0));
    WIX_CHECK(d.is_hot(1000) && d.is_hot(5000) && d.is_hot(123456));
    WIX_CHECK(!d.is_hot(6) && !d.is_hot(123457) && !d.is_hot(kNotFound));
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 4);  // 0, 5, 7, 999만 사전에 있다
    WIX_CHECK(d.cold_size() == n - 4);
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);
    for (std::size_t i : {std::size_t{0}, std::size_t{5}, std::size_t{7}, std::size_t{999}}) {
      WIX_CHECK(d.hot().find(t.present[i]) == static_cast<Id>(i));
      WIX_CHECK(d.cold().find(t.present[i]) == kNotFound);
    }
    WIX_CHECK(d.hot().find(t.present[6]) == kNotFound);
    WIX_CHECK(d.cold().find(t.present[6]) == 6);
  }

  // set_hot은 다음 build부터 적용된다. 그 전에는 아무것도 바뀌지 않는다.
  {
    HotCold<Hot, Cold> d(t.pool, ids_below(100));
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 100);

    d.set_hot(ids_below(300));
    WIX_CHECK(d.hot_size() == 100 && d.cold_size() == n - 100);
    WIX_CHECK(d.is_hot(99) && !d.is_hot(100) && !d.is_hot(299));
    WIX_CHECK(d.check_invariants());
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);

    // build 전의 insert는 예전 집합을 따른다. 번호 150은 아직 콜드다.
    WIX_CHECK(d.erase(t.present[150]));
    WIX_CHECK(d.insert(t.entries[150].key, 150));
    WIX_CHECK(d.hot_size() == 100 && d.cold_size() == n - 100);
    WIX_CHECK(d.check_invariants());

    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 300 && d.cold_size() == n - 300);
    WIX_CHECK(d.is_hot(299) && !d.is_hot(300));
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);

    // set_hot 없이 다시 build하면 같은 집합을 그대로 쓴다.
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 300 && d.cold_size() == n - 300);

    // 더 작은 집합, 겹치지 않는 집합, 빈 집합으로 바꿔 다시 적재한다.
    d.set_hot(ids_below(10));
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 10 && !d.is_hot(10) && !d.is_hot(299));
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);

    const std::vector<Id> tail = {990, 991, 992};
    d.set_hot(tail);
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 3 && !d.is_hot(0) && d.is_hot(991));
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);

    // set_hot을 연달아 부르면 마지막 것만 남는다.
    d.set_hot(ids_below(500));
    d.set_hot(std::span<const Id>{});
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 0 && d.cold_size() == n);
    wix::test::verify_contents(d, t.pool, t.present, ids, t.absent);
  }

  // 생성 뒤 build 없이 set_hot만 한 경우: insert는 생성 때의 집합(없음)을 따른다.
  {
    HotCold<Hot, Cold> d(t.pool);
    d.set_hot(ids_below(n));
    WIX_CHECK(d.insert(t.entries[3].key, 3));
    WIX_CHECK(d.hot_size() == 0 && d.cold_size() == 1);
    WIX_CHECK(d.check_invariants());
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == n && d.cold_size() == 0);
  }

  // insert와 erase: 번호가 정하는 쪽으로 들어가고, 어느 쪽에든 이미 있으면 거절한다.
  {
    HotCold<Hot, Cold> d(t.pool, ids_below(500));
    d.build(t.entries);
    WIX_CHECK(d.hot_size() == 500 && d.cold_size() == n - 500);

    // 콜드에 있는 단어를 핫 번호로 넣으려 해도, 핫에 있는 단어를 콜드 번호로 넣으려 해도 거절.
    WIX_CHECK(!d.insert(t.entries[700].key, 3));
    WIX_CHECK(!d.insert(t.entries[700].key, 700));
    WIX_CHECK(!d.insert(t.entries[20].key, 800));
    WIX_CHECK(!d.insert(t.entries[20].key, 20));
    WIX_CHECK(d.hot_size() == 500 && d.cold_size() == n - 500);
    WIX_CHECK(d.find(t.present[700]) == 700 && d.find(t.present[20]) == 20);
    WIX_CHECK(d.check_invariants());

    // 양쪽에서 하나씩 지운다. 없는 단어는 지울 수 없다.
    WIX_CHECK(d.erase(t.present[700]));
    WIX_CHECK(d.hot_size() == 500 && d.cold_size() == n - 501);
    WIX_CHECK(d.erase(t.present[20]));
    WIX_CHECK(d.hot_size() == 499 && d.cold_size() == n - 501);
    WIX_CHECK(!d.erase(t.present[700]) && !d.erase(t.present[20]));
    WIX_CHECK(!d.erase(t.absent[0]));
    WIX_CHECK(d.find(t.present[700]) == kNotFound && d.find(t.present[20]) == kNotFound);
    WIX_CHECK(d.check_invariants());

    // 지운 단어를 반대쪽 번호로 다시 넣으면 반대쪽으로 간다.
    WIX_CHECK(d.insert(t.entries[700].key, 3));    // 핫 번호
    WIX_CHECK(d.hot_size() == 500 && d.cold_size() == n - 501);
    WIX_CHECK(d.hot().find(t.present[700]) == 3 && d.cold().find(t.present[700]) == kNotFound);
    WIX_CHECK(d.insert(t.entries[20].key, 800));   // 콜드 번호
    WIX_CHECK(d.hot_size() == 500 && d.cold_size() == n - 500);
    WIX_CHECK(d.cold().find(t.present[20]) == 800 && d.hot().find(t.present[20]) == kNotFound);
    WIX_CHECK(!d.insert(t.entries[700].key, 900));
    WIX_CHECK(!d.insert(t.entries[20].key, 1));
    WIX_CHECK(d.size() == n);
    WIX_CHECK(d.check_invariants());

    // 핫 집합의 범위를 넘는 큰 번호는 콜드로 간다.
    WIX_CHECK(d.erase(t.present[0]));
    WIX_CHECK(d.insert(t.entries[0].key, 4000000000u));
    WIX_CHECK(d.cold().find(t.present[0]) == 4000000000u);
    WIX_CHECK(d.check_invariants());
  }

  // 검사기가 실제로 걸러 내는지: build의 약속(키는 서로 달라야 한다)을 일부러 어겨
  // 같은 키를 양쪽에 넣으면 I1 위반을 잡아야 한다. 항목을 열거할 수 있는 조합만.
  if constexpr (wix::OrderedDictionary<Hot> || wix::OrderedDictionary<Cold>) {
    HotCold<Hot, Cold> d(t.pool, ids_below(1));
    const std::vector<Entry> bad = {Entry{t.entries[5].key, 0}, Entry{t.entries[5].key, 1},
                                    Entry{t.entries[9].key, 2}};
    d.build(bad);
    WIX_CHECK(d.hot_size() == 1 && d.cold_size() == 2);
    WIX_CHECK(!d.check_invariants());
    const std::vector<Entry> good = {Entry{t.entries[5].key, 0}, Entry{t.entries[9].key, 2}};
    d.build(good);
    WIX_CHECK(d.check_invariants());
  }

  // stats는 두 구조의 합에 핫 집합 저장 공간을 더한 것이다.
  {
    HotCold<Hot, Cold> d(t.pool, ids_below(64 * 100));
    d.build(t.entries);
    const wix::Stats s = d.stats();
    const wix::Stats h = d.hot().stats();
    const wix::Stats c = d.cold().stats();
    WIX_CHECK(s.node_count == h.node_count + c.node_count);
    WIX_CHECK(s.memory_bytes >= h.memory_bytes + c.memory_bytes + 100 * sizeof(std::uint64_t));
    WIX_CHECK(s.memory_bytes >= n * sizeof(Entry));
  }
}

// 3단 조합: 조합기를 콜드 자리에 넣는다. 안쪽 조합기는 핫 집합 없이 만들어진다.
void test_nested() {
  TestData t;
  wix::test::make_test_data(t, 2000, 500, 31);
  HotCold<SortedVectorDict, HotCold<SortedVectorDict, MapDict>> d(t.pool, ids_below(100));
  d.build(t.entries);
  WIX_CHECK(d.hot_size() == 100 && d.cold_size() == 1900);
  WIX_CHECK(d.cold().hot_size() == 0 && d.cold().cold_size() == 1900);
  wix::test::verify_contents(d, t.pool, t.present, entry_ids(t), t.absent);
}

template <class Hot, class Cold>
void run_combo(const char* name, const TestData& small, const TestData& big) {
  std::printf("[%s] 양 끝(H5), 분할 크기(H2, H3), k 훑기, 핫 집합 다루기\n", name);
  test_extremes<Hot, Cold>(small);
  test_extremes<Hot, Cold>(big);
  test_split_sizes<Hot, Cold>(small);
  test_split_sizes<Hot, Cold>(big);
  test_sweep<Hot, Cold>(big);
  test_hot_set_handling<Hot, Cold>();
  if constexpr (wix::OrderedDictionary<HotCold<Hot, Cold>>) {
    std::printf("[%s] 병합 커서\n", name);
    test_merged_cursor<Hot, Cold>(small);
    test_merged_cursor<Hot, Cold>(big);
  }
}

}  // namespace

int main() {
  TestData small;
  wix::test::make_test_data(small, 300, 200, 5);
  TestData big;
  wix::test::make_test_data(big, 20000, 10000, 9);

  run_combo<SortedVectorDict, SortedVectorDict>("HotCold(정렬 배열, 정렬 배열)", small, big);
  run_combo<HashDict, HashDict>("HotCold(해시, 해시)", small, big);
  run_combo<HashDict, SortedVectorDict>("HotCold(해시, 정렬 배열)", small, big);
  run_combo<SortedVectorDict, MapDict>("HotCold(정렬 배열, 맵)", small, big);
  run_combo<MapDict, HashDict>("HotCold(맵, 해시)", small, big);
  run_combo<MapDict, MapDict>("HotCold(맵, 맵)", small, big);
  test_nested();

  // 표준 묶음. 핫 집합은 100만 미만의 3의 배수다. 조회 테스트의 번호(순위)와
  // 무작위 연산 테스트의 번호(0 이상 100만 미만)가 모두 양쪽으로 갈린다.
  std::vector<Id> mult3;
  for (Id i = 0; i < 1000000; i += 3) mult3.push_back(i);
  const std::vector<Id> none;

  wix::test::run_standard_suite<HotCold<SortedVectorDict, SortedVectorDict>>(
      "HotCold(정렬 배열, 정렬 배열) 3의 배수", mult3);
  wix::test::run_standard_suite<HotCold<HashDict, HashDict>>("HotCold(해시, 해시) 3의 배수",
                                                             mult3);
  wix::test::run_standard_suite<HotCold<HashDict, SortedVectorDict>>(
      "HotCold(해시, 정렬 배열) 3의 배수", mult3);
  wix::test::run_standard_suite<HotCold<SortedVectorDict, MapDict>>(
      "HotCold(정렬 배열, 맵) 3의 배수", mult3);
  wix::test::run_standard_suite<HotCold<MapDict, HashDict>>("HotCold(맵, 해시) 3의 배수",
                                                           mult3);
  wix::test::run_standard_suite<HotCold<SortedVectorDict, SortedVectorDict>>(
      "HotCold(정렬 배열, 정렬 배열) 빈 핫 집합", none);
  wix::test::run_standard_suite<HotCold<HashDict, HashDict>>(
      "HotCold(해시, 해시) 핫 집합 없이 생성");

  std::printf("test_hot_cold 통과\n");
  return 0;
}
