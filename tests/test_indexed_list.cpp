// 인덱스 리스트 테스트. 표준 묶음(V1~V3)을 간격 정책별로 돌리고,
// 이 구조에만 있는 성질(L5, L6, 간격 조절, 꼬리 빠른 경로)을 따로 확인한다.
#include <algorithm>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "wix/indexed_list.hpp"

namespace {

using wix::Entry;
using wix::GapPolicy;
using wix::Id;
using wix::IndexedList;
using wix::Ref;
using wix::StringPool;

// 리스트를 처음부터 끝까지 걸어서 (words, ids)와 같은지 본다.
void expect_sequence(const IndexedList& d, const StringPool& pool,
                     const std::vector<std::string>& words) {
  WIX_CHECK(d.check_invariants());
  WIX_CHECK(d.size() == words.size());
  auto cur = d.lower_bound(std::string_view{});
  for (const std::string& w : words) {
    WIX_CHECK(cur.valid());
    WIX_CHECK(pool.view(cur.key()) == w);
    cur.next();
  }
  WIX_CHECK(!cur.valid());
}

// 간격 정책 자체의 값 확인.
void test_gap_policy() {
  std::printf("[IndexedList] 간격 정책\n");
  // 고정: 가장 가까운 2의 거듭제곱, 최솟값 1.
  WIX_CHECK(GapPolicy::fixed(0).choose(100) == 1);
  WIX_CHECK(GapPolicy::fixed(1).choose(100) == 1);
  WIX_CHECK(GapPolicy::fixed(8).choose(0) == 8);
  WIX_CHECK(GapPolicy::fixed(10).choose(5) == 8);
  WIX_CHECK(GapPolicy::fixed(12).choose(5) == 16);
  WIX_CHECK(GapPolicy::fixed(100).choose(5) == 128);
  WIX_CHECK(!GapPolicy::fixed(64).out_of_band(0, 64));
  WIX_CHECK(!GapPolicy::fixed(64).out_of_band(1000000, 64));

  // √n: 최솟값 8, g² ≤ 2n < 4g².
  const GapPolicy s = GapPolicy::sqrt();
  WIX_CHECK(s.choose(0) == 8);
  WIX_CHECK(s.choose(127) == 8);
  WIX_CHECK(s.choose(128) == 16);
  WIX_CHECK(s.choose(511) == 16);
  WIX_CHECK(s.choose(512) == 32);
  WIX_CHECK(s.choose(50000) == 256);  // √50000 ≈ 223.6
  WIX_CHECK(s.choose(100000) == 256);
  // 재구축 조건은 g² > 4n 또는 g² < n/4 (최솟값에 걸리면 재구축하지 않는다).
  WIX_CHECK(!s.out_of_band(0, 8));
  WIX_CHECK(!s.out_of_band(0, 16));
  WIX_CHECK(!s.out_of_band(256, 8));
  WIX_CHECK(s.out_of_band(257, 8));
  WIX_CHECK(!s.out_of_band(256, 32));
  WIX_CHECK(s.out_of_band(255, 32));
  WIX_CHECK(!s.out_of_band(4096, 32));
  WIX_CHECK(s.out_of_band(4097, 32));

  // log n개: 간격 ≈ n / log₂n, 최솟값 8. 고른 직후에는 여유 구간 안이어야 한다.
  const GapPolicy l = GapPolicy::log_count();
  WIX_CHECK(l.choose(0) == 8);
  WIX_CHECK(l.choose(1) == 8);
  WIX_CHECK(l.choose(20000) == 1024);  // 20000 / 14.29 ≈ 1400
  for (std::size_t n = 0; n < 200000; n = n * 5 / 4 + 1) {
    for (const GapPolicy& p : {s, l}) {
      const std::size_t g = p.choose(n);
      WIX_CHECK(g >= 8 && (g & (g - 1)) == 0);
      WIX_CHECK(!p.out_of_band(n, g));
    }
  }
}

// L6: 삽입·삭제(그리고 그 사이의 재구축)가 일어나도 남아 있는 원소의 주소는 그대로다.
void test_address_stability(GapPolicy policy, const char* name) {
  std::printf("[IndexedList] 주소 안정성 (%s)\n", name);
  const std::size_t universe = 6000;
  const std::vector<std::string> words = wix::test::make_words(universe, 77);
  StringPool pool;
  std::vector<Ref> refs;
  for (const std::string& w : words) refs.push_back(pool.add(w));

  IndexedList d(pool, policy);
  std::map<std::string, const void*> addr;  // 지금 들어 있는 단어 → 처음 본 주소
  std::mt19937_64 rng(2026);

  const auto verify_all = [&] {
    WIX_CHECK(d.size() == addr.size());
    for (const auto& [w, a] : addr) {
      const auto c = d.lower_bound(w);
      WIX_CHECK(c.valid());
      WIX_CHECK(pool.view(c.key()) == w);
      WIX_CHECK(c.address() == a);
    }
    WIX_CHECK(d.check_invariants());
  };

  const auto do_insert = [&](std::size_t i) {
    const bool fresh = !addr.count(words[i]);
    WIX_CHECK(d.insert(refs[i], static_cast<Id>(i)) == fresh);
    if (fresh) addr[words[i]] = d.lower_bound(words[i]).address();
  };
  const auto do_erase = [&](std::size_t i) {
    WIX_CHECK(d.erase(words[i]) == (addr.erase(words[i]) == 1));
  };

  // 늘리는 구간: 재구축이 여러 번 일어난다.
  for (std::size_t op = 0; op < 8000; ++op) {
    const std::size_t i = rng() % universe;
    if (rng() % 10 < 8) {
      do_insert(i);
    } else {
      do_erase(i);
    }
    if (op % 1000 == 999) verify_all();
  }
  verify_all();
  const std::size_t rebuilds_after_growth = d.rebuild_count();
  if (policy.kind() != GapPolicy::Kind::kFixed) WIX_CHECK(rebuilds_after_growth > 0);

  // 줄이는 구간.
  for (std::size_t op = 0; op < 12000; ++op) {
    const std::size_t i = rng() % universe;
    if (rng() % 10 < 2) {
      do_insert(i);
    } else {
      do_erase(i);
    }
    if (op % 1000 == 999) verify_all();
  }
  verify_all();
  // 여덟에 하나만 남기고 지운다. 간격이 줄어드는 재구축이 반드시 일어난다.
  for (std::size_t i = 0; i < universe; ++i) {
    if (i % 8 != 0) do_erase(i);
  }
  verify_all();
  if (policy.kind() != GapPolicy::Kind::kFixed) {
    WIX_CHECK(d.rebuild_count() > rebuilds_after_growth);
  } else {
    WIX_CHECK(d.rebuild_count() == 0);
  }
}

// n이 0에서 n_max까지 늘었다가 다시 0으로 줄 때 간격이 따라 바뀌는지 본다.
// 재구축이 일어난 연산의 바로 앞과 바로 뒤에서 불변식을 확인한다.
// 돌려주는 값: (늘 때 재구축 횟수, 줄 때 재구축 횟수).
std::pair<std::size_t, std::size_t> grow_and_shrink(GapPolicy policy, std::size_t n_max,
                                                    const char* name) {
  std::printf("[IndexedList] 간격 변화 0 → %zu → 0 (%s)\n", n_max, name);
  wix::test::TestData t;
  wix::test::make_test_data(t, n_max, 0, 99);
  std::vector<std::size_t> order(n_max);
  for (std::size_t i = 0; i < n_max; ++i) order[i] = i;
  std::mt19937_64 rng(4242);
  std::shuffle(order.begin(), order.end(), rng);

  IndexedList d(t.pool, policy);
  WIX_CHECK(d.gap() == policy.choose(0));

  // 연산 하나를 하고 재구축이 있었으면 검사한다. 재구축 직전 상태는 되돌릴 수 없으므로
  // "다음 연산에서 재구축이 일어날 것인가"를 정책으로 미리 계산해 그 앞에서도 검사한다.
  const auto step = [&](bool is_insert, std::size_t i, std::size_t op) {
    const std::size_t n_next = is_insert ? d.size() + 1 : d.size() - 1;
    const bool will_rebuild = policy.out_of_band(n_next, d.gap());
    if (will_rebuild) WIX_CHECK(d.check_invariants());
    const std::size_t before = d.rebuild_count();
    const std::size_t old_gap = d.gap();
    if (is_insert) {
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    } else {
      WIX_CHECK(d.erase(t.present[i]));
    }
    WIX_CHECK(d.size() == n_next);
    WIX_CHECK((d.rebuild_count() != before) == will_rebuild);
    if (will_rebuild) {
      WIX_CHECK(d.rebuild_count() == before + 1);
      WIX_CHECK(d.gap() != old_gap);
      WIX_CHECK(d.gap() == policy.choose(d.size()));
      WIX_CHECK(d.check_invariants());
    } else {
      WIX_CHECK(d.gap() == old_gap);
    }
    WIX_CHECK(!policy.out_of_band(d.size(), d.gap()));
    WIX_CHECK(d.index_size() == (d.size() + d.gap() - 1) / d.gap());
    if (op % 2000 == 0) WIX_CHECK(d.check_invariants());
  };

  for (std::size_t op = 0; op < n_max; ++op) step(true, order[op], op);
  WIX_CHECK(d.check_invariants());
  const std::size_t grow = d.rebuild_count();
  const std::size_t gap_at_max = d.gap();

  // 다 넣은 상태에서 모든 단어가 제 번호로 찾아지는지 본다.
  for (std::size_t i = 0; i < n_max; i += 7) WIX_CHECK(d.find(t.present[i]) == t.entries[i].id);

  std::shuffle(order.begin(), order.end(), rng);
  for (std::size_t op = 0; op < n_max; ++op) step(false, order[op], op);
  WIX_CHECK(d.size() == 0);
  WIX_CHECK(d.index_size() == 0);
  WIX_CHECK(d.check_invariants());
  const std::size_t shrink = d.rebuild_count() - grow;
  std::printf("    최대 n에서 간격 %zu, 늘 때 재구축 %zu회, 줄 때 %zu회, 끝난 뒤 간격 %zu\n",
              gap_at_max, grow, shrink, d.gap());
  return {grow, shrink};
}

void test_gap_changes() {
  // √n: 8 → 16(n=257) → 32(1025) → 64(4097) → 128(16385) → 256(65537),
  // 줄 때는 128(n=16383) → 64(4095) → 32(1023) → 16(255). 16은 최솟값의 여유 구간 안이라 남는다.
  const auto [grow, shrink] = grow_and_shrink(GapPolicy::sqrt(), 100000, "sqrt");
  WIX_CHECK(grow == 5);
  WIX_CHECK(shrink == 4);

  // log n개: 간격이 n에 거의 비례해 커진다. 재구축 횟수는 log n 수준이어야 한다.
  const auto [lgrow, lshrink] = grow_and_shrink(GapPolicy::log_count(), 30000, "log_count");
  WIX_CHECK(lgrow >= 3 && lgrow <= 16);
  WIX_CHECK(lshrink >= 3 && lshrink <= 16);

  const auto [fgrow, fshrink] = grow_and_shrink(GapPolicy::fixed(64), 20000, "fixed 64");
  WIX_CHECK(fgrow == 0 && fshrink == 0);
}

// n이 재구축 경계 근처에서 오르내려도 재구축이 반복되지 않아야 한다.
void test_no_thrashing() {
  std::printf("[IndexedList] 경계에서 출렁이지 않음\n");
  wix::test::TestData t;
  wix::test::make_test_data(t, 5000, 0, 5);

  // 작은 n: 최솟값의 제곱(64) 근처와 그 아래에서는 재구축이 아예 없다.
  {
    IndexedList d(t.pool);
    for (int round = 0; round < 50; ++round) {
      for (std::size_t i = 0; i < 200; ++i) WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      for (std::size_t i = 0; i < 200; ++i) WIX_CHECK(d.erase(t.present[i]));
    }
    WIX_CHECK(d.rebuild_count() == 0);
    WIX_CHECK(d.gap() == 8);
    WIX_CHECK(d.check_invariants());
  }

  // 늘어나는 경계: g=16은 n=1025에서 32로 바뀐다. 그 뒤 1024와 1025 사이를 오가도 그대로다.
  {
    IndexedList d(t.pool);
    const std::vector<Entry> first(t.entries.begin(), t.entries.begin() + 1024);
    d.build(first);
    WIX_CHECK(d.gap() == 32);  // build는 가장 가까운 값을 바로 고른다.
    d.build(std::span<const Entry>(first.data(), 300));
    WIX_CHECK(d.gap() == 16);
    for (std::size_t i = 300; i < 1024; ++i) WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    WIX_CHECK(d.gap() == 16);
    WIX_CHECK(d.rebuild_count() == 0);
    for (int round = 0; round < 2000; ++round) {
      const std::size_t i = 1024 + static_cast<std::size_t>(round % 3);
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      WIX_CHECK(d.size() == 1025);
      WIX_CHECK(d.gap() == 32);
      WIX_CHECK(d.erase(t.present[i]));
      WIX_CHECK(d.gap() == 32);
      if (round % 100 == 0) WIX_CHECK(d.check_invariants());
    }
    WIX_CHECK(d.rebuild_count() == 1);
    WIX_CHECK(d.check_invariants());
  }

  // 줄어드는 경계: g=64는 n=1023에서 32로 바뀐다 (64² > 4·1023).
  {
    IndexedList d(t.pool);
    d.build(std::span<const Entry>(t.entries.data(), 3000));
    WIX_CHECK(d.gap() == 64);
    for (std::size_t i = 2999; i >= 1024; --i) WIX_CHECK(d.erase(t.present[i]));
    WIX_CHECK(d.size() == 1024);
    WIX_CHECK(d.gap() == 64);
    WIX_CHECK(d.rebuild_count() == 0);
    for (int round = 0; round < 2000; ++round) {
      const std::size_t i = static_cast<std::size_t>(round * 7 % 1024);
      WIX_CHECK(d.erase(t.present[i]));
      WIX_CHECK(d.size() == 1023);
      WIX_CHECK(d.gap() == 32);
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      WIX_CHECK(d.gap() == 32);
      if (round % 100 == 0) WIX_CHECK(d.check_invariants());
    }
    WIX_CHECK(d.rebuild_count() == 1);
    WIX_CHECK(d.check_invariants());
  }
}

// 꼬리 빠른 경로. 정렬된 단어 목록에서 몇 개를 빼 두고 적재한 뒤, 뺀 단어를 넣는다.
//   "조금 늦은" 키: 꼬리에서 g칸 안에 들어간다 (뒤로 걷다가 찾는다).
//   "많이 늦은" 키: g칸 밖이라 이분 탐색으로 넘어간다.
void test_tail_paths(GapPolicy policy, const char* name) {
  std::printf("[IndexedList] 꼬리 빠른 경로 (%s)\n", name);
  const std::size_t n = 3000;
  wix::test::TestData t;
  wix::test::make_test_data(t, n, 0, 31);

  IndexedList probe(t.pool, policy);
  probe.build(t.entries);
  const std::size_t g = probe.gap();

  // 꼬리에서의 거리(1이면 마지막 원소 바로 앞 자리)로 빼 둘 단어를 고른다.
  std::vector<std::size_t> dist = {1, 2, 3, g - 1, g, g + 1, g + 2, 2 * g - 1, 2 * g,
                                   2 * g + 1, 3 * g, n / 2, n - 2, n - 1};
  if (g > 2) dist.push_back(g / 2);
  std::sort(dist.begin(), dist.end());
  dist.erase(std::unique(dist.begin(), dist.end()), dist.end());
  while (!dist.empty() && (dist.back() >= n || dist.back() == 0)) dist.pop_back();
  while (!dist.empty() && dist.front() == 0) dist.erase(dist.begin());

  // 여러 순서로 넣어 본다: 꼬리에 가까운 것부터, 먼 것부터, 그리고 하나씩만.
  for (int mode = 0; mode < 3; ++mode) {
    std::vector<bool> held(n, false);
    for (std::size_t dd : dist) held[n - 1 - dd] = true;
    std::vector<Entry> base;
    std::vector<std::string> expect;
    for (std::size_t i = 0; i < n; ++i) {
      if (!held[i]) {
        base.push_back(t.entries[i]);
        expect.push_back(t.present[i]);
      }
    }
    std::vector<std::size_t> order = dist;
    if (mode == 1) std::reverse(order.begin(), order.end());

    IndexedList d(t.pool, policy);
    d.build(base);
    for (std::size_t dd : order) {
      if (mode == 2) {
        // 매번 처음 상태에서 하나만 넣는다. 꼬리에서의 거리가 정확히 유지된다.
        d.build(base);
      }
      const std::size_t i = n - 1 - dd;
      WIX_CHECK(d.find(t.present[i]) == wix::kNotFound);
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      WIX_CHECK(d.check_invariants());
      WIX_CHECK(d.find(t.present[i]) == t.entries[i].id);
      // 같은 키를 다시 넣으면 거절하고 아무것도 바꾸지 않는다.
      const std::size_t size_before = d.size();
      WIX_CHECK(!d.insert(t.entries[i].key, 12345));
      WIX_CHECK(d.size() == size_before);
      WIX_CHECK(d.find(t.present[i]) == t.entries[i].id);
      WIX_CHECK(d.check_invariants());
      if (mode != 2) {
        expect.insert(std::lower_bound(expect.begin(), expect.end(), t.present[i]), t.present[i]);
        expect_sequence(d, t.pool, expect);
      }
    }
    if (mode != 2) {
      expect_sequence(d, t.pool, t.present);
      for (std::size_t i = 0; i < n; ++i) WIX_CHECK(d.find(t.present[i]) == t.entries[i].id);
    }
  }

  // 이미 있는 키: 꼬리 자신, 꼬리 근처, g칸 경계, 멀리 있는 것, 맨 앞.
  {
    IndexedList d(t.pool, policy);
    d.build(t.entries);
    for (std::size_t dd : {std::size_t{0}, std::size_t{1}, g - 1, g, g + 1, n / 2, n - 1}) {
      if (dd >= n) continue;
      const std::size_t i = n - 1 - dd;
      WIX_CHECK(!d.insert(t.entries[i].key, 999));
      WIX_CHECK(d.find(t.present[i]) == t.entries[i].id);
    }
    expect_sequence(d, t.pool, t.present);
  }

  // 오름차순으로만 넣기 (전부 꼬리에 붙는다), 그리고 "끝에서 둘째 자리"에만 넣기.
  {
    IndexedList d(t.pool, policy);
    for (std::size_t i = 0; i < n; ++i) {
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      if (i % 64 == 0) WIX_CHECK(d.check_invariants());
    }
    expect_sequence(d, t.pool, t.present);

    IndexedList e(t.pool, policy);
    WIX_CHECK(e.insert(t.entries[n - 1].key, t.entries[n - 1].id));
    for (std::size_t i = 0; i + 1 < n; ++i) {
      WIX_CHECK(e.insert(t.entries[i].key, t.entries[i].id));  // 항상 꼬리 바로 앞
      if (i % 64 == 0) WIX_CHECK(e.check_invariants());
    }
    expect_sequence(e, t.pool, t.present);
  }
}

// idx가 가리키는 노드, 맨 앞, 맨 뒤를 골라 지우고 넣는다. 작은 간격에서 경계가 자주 걸린다.
void test_boundary_erase(GapPolicy policy, const char* name) {
  std::printf("[IndexedList] 경계 위치 삭제와 삽입 (%s)\n", name);
  const std::size_t n = 200;
  wix::test::TestData t;
  wix::test::make_test_data(t, n, 0, 8);
  IndexedList d(t.pool, policy);
  d.build(t.entries);
  const std::size_t g = d.gap();

  for (std::size_t k = 0; k < n; ++k) {
    // k번째를 지웠다 넣는다. k가 g의 배수, 그 앞뒤, 0, n-1인 경우가 모두 지나간다.
    WIX_CHECK(d.erase(t.present[k]));
    WIX_CHECK(d.check_invariants());
    WIX_CHECK(d.find(t.present[k]) == wix::kNotFound);
    WIX_CHECK(!d.erase(t.present[k]));
    WIX_CHECK(d.insert(t.entries[k].key, t.entries[k].id));
    WIX_CHECK(d.check_invariants());
  }
  expect_sequence(d, t.pool, t.present);

  // idx가 가리키는 노드만 앞에서부터 계속 지운다.
  std::vector<std::string> expect = t.present;
  while (expect.size() > g) {
    const std::size_t k = (expect.size() - 1) / g * g;  // 마지막 idx가 가리키는 위치
    WIX_CHECK(d.erase(expect[k]));
    expect.erase(expect.begin() + static_cast<long>(k));
    WIX_CHECK(d.check_invariants());
    WIX_CHECK(d.erase(expect[0]));
    expect.erase(expect.begin());
    WIX_CHECK(d.check_invariants());
  }
  expect_sequence(d, t.pool, expect);

  // 꼬리만 계속 지워 빈 상태까지.
  while (!expect.empty()) {
    WIX_CHECK(d.erase(expect.back()));
    expect.pop_back();
    WIX_CHECK(d.check_invariants());
  }
  WIX_CHECK(d.size() == 0 && d.index_size() == 0);
  WIX_CHECK(d.find("a") == wix::kNotFound);
  WIX_CHECK(!d.lower_bound("a").valid());
  WIX_CHECK(!d.erase("a"));
}

// stats()가 노드 수와 메모리를 제대로 보고하는가.
void test_stats() {
  std::printf("[IndexedList] stats\n");
  wix::test::TestData t;
  wix::test::make_test_data(t, 1000, 0, 3);
  IndexedList d(t.pool);
  const std::size_t node_bytes = d.stats().memory_bytes;  // 더미 하나
  WIX_CHECK(node_bytes >= 2 * sizeof(void*) + sizeof(Entry));
  WIX_CHECK(d.stats().node_count == 0);
  d.build(t.entries);
  WIX_CHECK(d.stats().node_count == 1000);
  WIX_CHECK(d.gap() == 32);
  WIX_CHECK(d.index_size() == 32);
  WIX_CHECK(d.stats().memory_bytes == 1001 * node_bytes + 32 * sizeof(void*));
}

}  // namespace

int main() {
  test_gap_policy();
  test_stats();

  for (const auto& [policy, name] :
       std::vector<std::pair<GapPolicy, const char*>>{{GapPolicy::sqrt(), "sqrt"},
                                                      {GapPolicy::log_count(), "log_count"},
                                                      {GapPolicy::fixed(1), "fixed 1"},
                                                      {GapPolicy::fixed(2), "fixed 2"},
                                                      {GapPolicy::fixed(8), "fixed 8"},
                                                      {GapPolicy::fixed(64), "fixed 64"}}) {
    test_boundary_erase(policy, name);
    test_tail_paths(policy, name);
    test_address_stability(policy, name);
  }
  test_gap_changes();
  test_no_thrashing();

  // 간격 2와 4는 표준 묶음에 없으므로 작은 범위의 무작위 연산으로 따로 본다.
  wix::test::test_random_ops<IndexedList>(20000, 100, 17, 1, GapPolicy::fixed(2));
  wix::test::test_random_ops<IndexedList>(20000, 100, 18, 1, GapPolicy::fixed(4));

  wix::test::run_standard_suite<IndexedList>("IndexedList(sqrt)");
  wix::test::run_standard_suite<IndexedList>("IndexedList(log_count)", GapPolicy::log_count());
  wix::test::run_standard_suite<IndexedList>("IndexedList(fixed 1)", GapPolicy::fixed(1));
  wix::test::run_standard_suite<IndexedList>("IndexedList(fixed 8)", GapPolicy::fixed(8));
  wix::test::run_standard_suite<IndexedList>("IndexedList(fixed 64)", GapPolicy::fixed(64));
  return 0;
}
