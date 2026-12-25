// B+ 트리 테스트. 표준 묶음(V1~V3)과, 표준 묶음이 보지 않는 것들:
// 높이의 증가와 감소, 일괄 적재의 노드 채움, 메모리 계산, 꼬리 빠른 경로, 길 안내 키가
// 지워진 뒤의 조회, 커서.
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "wix/bplus_tree.hpp"

namespace {

using wix::BPlusTree;
using wix::Entry;
using wix::Id;
using wix::kNotFound;
using wix::test::TestData;

// 표준 묶음보다 작은 묶음. 표준 묶음은 2만 단어에서 매 연산 뒤 불변식을 확인하는 구간이 길어
// 모든 변형에 돌리기에는 느리다. 조회 대조(V1)는 그대로 하고 무작위 연산의 범위만 줄인다.
template <class D>
void run_reduced_suite(const char* name) {
  std::printf("[%s] 줄인 묶음\n", name);
  for (std::size_t n : {0u, 1u, 2u, 3u, 5u, 9u, 33u, 129u, 130u, 1000u, 5000u}) {
    TestData t;
    wix::test::make_test_data(t, n, 200, 2000 + n);
    wix::test::test_lookup<D>(t);
  }
  {
    TestData t;
    wix::test::make_test_data(t, 20000, 10000, 7);
    wix::test::test_lookup<D>(t);
  }
  const std::string path = wix::test::real_dict_path();
  if (!path.empty()) {
    TestData t;
    wix::test::load_test_data(t, path, 10000, 11);
    wix::test::test_lookup<D>(t);
  }
  wix::test::test_random_ops<D>(100000, 400, 52, 1);
  wix::test::test_random_ops<D>(30000, 3000, 53, 101);
  std::printf("[%s] 통과\n", name);
}

template <class D>
void check_memory(const D& d) {
  const wix::Stats s = d.stats();
  WIX_CHECK(s.node_count == d.leaf_count() + d.internal_count());
  WIX_CHECK(s.memory_bytes ==
            d.leaf_count() * D::leaf_bytes() + d.internal_count() * D::internal_bytes());
}

// n개를 꽉 채워 적재했을 때의 층별 노드 수를 계산한다.
struct Shape {
  std::size_t height = 0;
  std::size_t leaves = 0;
  std::size_t internals = 0;
};

Shape packed_shape(std::size_t n, std::size_t max_keys) {
  Shape s;
  if (n == 0) return s;
  s.leaves = (n + max_keys - 1) / max_keys;
  s.height = 1;
  for (std::size_t c = s.leaves; c > 1;) {
    c = (c + max_keys) / (max_keys + 1);  // ceil(c / (max_keys + 1))
    s.internals += c;
    ++s.height;
  }
  return s;
}

// 일괄 적재: 노드를 꽉 채우므로 노드 수와 높이가 가능한 최솟값이어야 한다.
// 마지막 노드를 고치는 경계(n이 MaxKeys의 배수 앞뒤)를 촘촘히 본다.
template <std::size_t M>
void test_bulk_load_fill() {
  using D = BPlusTree<M>;
  TestData t;
  wix::test::make_test_data(t, 3000, 0, 77 + M);
  std::vector<std::size_t> sizes;
  for (std::size_t n = 0; n <= 4 * (M + 1) * (M + 1) + 3 && n <= 3000; ++n) sizes.push_back(n);
  for (std::size_t n : {1000u, 2047u, 2048u, 2049u, 3000u}) sizes.push_back(n);

  D d(t.pool);
  for (std::size_t n : sizes) {
    d.build(std::span<const Entry>(t.entries.data(), n));
    WIX_CHECK(d.size() == n);
    WIX_CHECK(d.check_invariants());
    const Shape s = packed_shape(n, M);
    WIX_CHECK(d.height() == s.height);
    WIX_CHECK(d.leaf_count() == s.leaves);
    WIX_CHECK(d.internal_count() == s.internals);
    check_memory(d);
    if (n > 0) {
      WIX_CHECK(d.find(t.present[0]) == 0);
      WIX_CHECK(d.find(t.present[n - 1]) == static_cast<Id>(n - 1));
    }
    if (n < t.present.size()) WIX_CHECK(d.find(t.present[n]) == kNotFound);
  }

  // 적재한 뒤에 바로 넣고 지워도 불변식이 유지되어야 한다 (꽉 찬 노드에서의 분할).
  d.build(std::span<const Entry>(t.entries.data(), 1500));
  for (std::size_t i = 1500; i < 3000; ++i) {
    WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    WIX_CHECK(d.check_invariants());
  }
  for (std::size_t i = 0; i < 3000; i += 2) {
    WIX_CHECK(d.erase(t.present[i]));
    WIX_CHECK(d.check_invariants());
  }
  for (std::size_t i = 0; i < 3000; ++i) {
    WIX_CHECK(d.find(t.present[i]) == (i % 2 == 0 ? kNotFound : static_cast<Id>(i)));
  }
}

// 원소 수 n에서 가능한 높이의 범위. 노드가 가장 찼을 때와 가장 비었을 때로 계산한다.
template <class D>
void check_height_bounds(const D& d) {
  const std::size_t n = d.size();
  const std::size_t h = d.height();
  if (n == 0) {
    WIX_CHECK(h == 0);
    return;
  }
  WIX_CHECK(h >= 1);
  // 높이 h인 트리가 담을 수 있는 최대 원소 수: MaxKeys * (MaxKeys + 1)^(h - 1)
  long double cap = static_cast<long double>(D::max_keys());
  for (std::size_t i = 1; i < h; ++i) cap *= static_cast<long double>(D::max_keys() + 1);
  WIX_CHECK(static_cast<long double>(n) <= cap);
  // 높이 h >= 2인 트리의 최소 원소 수: 2 * (내부 최소 자식 수)^(h - 2) * (리프 최소 키 수)
  if (h >= 2) {
    long double low = 2.0L * static_cast<long double>(D::min_leaf_keys());
    for (std::size_t i = 2; i < h; ++i) {
      low *= static_cast<long double>(D::min_internal_keys() + 1);
    }
    WIX_CHECK(static_cast<long double>(n) >= low);
  }
}

// 높이: 넣는 동안 줄지 않고 한 번에 1씩만 늘며, 지우는 동안 늘지 않고 0까지 내려간다.
template <std::size_t M>
void test_height(bool ascending) {
  using D = BPlusTree<M>;
  const std::size_t n = 6000;
  TestData t;
  wix::test::make_test_data(t, n, 0, 91 + M);
  std::vector<std::size_t> order(n);
  for (std::size_t i = 0; i < n; ++i) order[i] = i;
  if (!ascending) {
    std::mt19937_64 rng(5);
    std::shuffle(order.begin(), order.end(), rng);
  }

  D d(t.pool);
  WIX_CHECK(d.height() == 0);
  WIX_CHECK(d.stats().memory_bytes == 0);
  WIX_CHECK(d.stats().node_count == 0);
  std::size_t prev = 0;
  for (std::size_t i : order) {
    WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    WIX_CHECK(d.height() == prev || d.height() == prev + 1);
    prev = d.height();
    check_height_bounds(d);
    check_memory(d);
  }
  WIX_CHECK(d.check_invariants());
  WIX_CHECK(d.height() >= 3);  // 6000개면 MaxKeys 64에서도 3층은 된다
  // 리프당 키가 최소 절반이므로 리프 수에 상한이 있다.
  WIX_CHECK(d.leaf_count() <= n / D::min_leaf_keys());
  WIX_CHECK(d.leaf_count() >= (n + M - 1) / M);

  std::mt19937_64 rng(6);
  std::shuffle(order.begin(), order.end(), rng);
  for (std::size_t i : order) {
    WIX_CHECK(d.erase(t.present[i]));
    WIX_CHECK(d.height() == prev || d.height() + 1 == prev);
    prev = d.height();
    check_height_bounds(d);
    check_memory(d);
  }
  WIX_CHECK(d.height() == 0);
  WIX_CHECK(d.size() == 0);
  WIX_CHECK(d.stats().memory_bytes == 0);
  WIX_CHECK(d.stats().node_count == 0);
  WIX_CHECK(d.check_invariants());

  // 비운 뒤에 다시 쓸 수 있어야 한다.
  WIX_CHECK(d.insert(t.entries[3].key, 3));
  WIX_CHECK(!d.insert(t.entries[3].key, 4));
  WIX_CHECK(d.find(t.present[3]) == 3);
  WIX_CHECK(d.height() == 1);
  WIX_CHECK(d.check_invariants());
}

// 꼬리 빠른 경로: 오름차순 삽입과, 최대 키 근처에서의 삽입·삭제를 섞는다.
// 맨 오른쪽 리프가 합쳐지거나 나뉘어도 기억해 둔 포인터가 맞아야 한다 (불변식 검사가 본다).
template <std::size_t M>
void test_tail_path() {
  using D = BPlusTree<M>;
  const std::size_t n = 4000;
  TestData t;
  wix::test::make_test_data(t, n, 0, 123 + M);
  D d(t.pool);

  // 오름차순으로 넣으면 리프는 (마지막을 빼고) 분할 직후의 크기 그대로 남는다.
  for (std::size_t i = 0; i < n; ++i) {
    WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    WIX_CHECK(!d.insert(t.entries[i].key, 999));  // 최대 키와 같은 키는 빠른 경로에서 거절
    WIX_CHECK(d.check_invariants());
  }
  WIX_CHECK(d.size() == n);
  for (std::size_t i = 0; i < n; ++i) WIX_CHECK(d.find(t.present[i]) == static_cast<Id>(i));
  {
    auto c = d.lower_bound("");
    for (std::size_t i = 0; i < n; ++i) {
      WIX_CHECK(c.valid() && c.id() == static_cast<Id>(i));
      c.next();
    }
    WIX_CHECK(!c.valid());
  }

  // 꼬리에서 지우고 다시 붙이기를 되풀이한다. 지우는 양을 바꿔 가며 맨 오른쪽 리프의
  // 빌리기와 병합, 루트 축소를 거친다.
  std::size_t live = n;
  std::mt19937_64 rng(9);
  for (int round = 0; round < 60; ++round) {
    const std::size_t drop = 1 + rng() % (round % 10 == 9 ? live + 1 : 3 * M + 2);
    for (std::size_t k = 0; k < drop && live > 0; ++k) {
      --live;
      WIX_CHECK(d.erase(t.present[live]));
      WIX_CHECK(d.check_invariants());
    }
    // 가운데도 조금 지웠다가 되돌린다 (보통 경로와 섞기).
    if (live > 10) {
      const std::size_t mid = rng() % live;
      WIX_CHECK(d.erase(t.present[mid]));
      WIX_CHECK(d.check_invariants());
      WIX_CHECK(d.insert(t.entries[mid].key, t.entries[mid].id));
      WIX_CHECK(d.check_invariants());
    }
    const std::size_t add = 1 + rng() % (4 * M + 3);
    for (std::size_t k = 0; k < add && live < n; ++k) {
      WIX_CHECK(d.insert(t.entries[live].key, t.entries[live].id));
      ++live;
      WIX_CHECK(d.check_invariants());
    }
    WIX_CHECK(d.size() == live);
  }
  for (std::size_t i = 0; i < n; ++i) {
    WIX_CHECK(d.find(t.present[i]) == (i < live ? static_cast<Id>(i) : kNotFound));
  }

  // 일괄 적재 뒤에도 꼬리 경로가 이어져야 한다 (마지막 리프가 꽉 찬 경우 포함).
  for (std::size_t base : {M, 2 * M, 2 * M + 1, 5 * M - 1, 1000 + M}) {
    d.build(std::span<const Entry>(t.entries.data(), base));
    for (std::size_t i = base; i < base + 3 * M + 5; ++i) {
      WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
      WIX_CHECK(d.check_invariants());
    }
    WIX_CHECK(d.find(t.present[base + 3 * M + 4]) == static_cast<Id>(base + 3 * M + 4));
    WIX_CHECK(d.find(t.present[base + 3 * M + 5]) == kNotFound);
  }
}

// 길 안내 키로 쓰이던 단어를 지워도 조회와 lower_bound가 맞아야 한다.
// 각 리프의 첫 키(= 길 안내 키로 복사된 키)만 골라 지운 뒤 확인한다.
template <std::size_t M, bool Linear>
void test_stale_routing_keys() {
  using D = BPlusTree<M, Linear>;
  const std::size_t n = 3000;
  TestData t;
  wix::test::make_test_data(t, n, 0, 31 + M);
  D d(t.pool);
  d.build(t.entries);

  std::vector<bool> alive(n, true);
  for (std::size_t i = M; i < n; i += M) {  // 꽉 채운 적재에서 리프의 첫 키들
    WIX_CHECK(d.erase(t.present[i]));
    alive[i] = false;
    WIX_CHECK(d.check_invariants());
  }
  for (std::size_t i = 0; i < n; ++i) {
    WIX_CHECK(d.find(t.present[i]) == (alive[i] ? static_cast<Id>(i) : kNotFound));
    // 지워진 단어로 lower_bound를 하면 그다음 살아 있는 단어가 나와야 한다.
    std::size_t j = i;
    while (j < n && !alive[j]) ++j;
    const auto c = d.lower_bound(t.present[i]);
    if (j == n) {
      WIX_CHECK(!c.valid());
    } else {
      WIX_CHECK(c.valid());
      WIX_CHECK(c.id() == static_cast<Id>(j));
      WIX_CHECK(t.pool.view(c.key()) == t.present[j]);
    }
  }
  // 지운 단어를 다시 넣을 수 있어야 한다.
  for (std::size_t i = M; i < n; i += M) {
    WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    WIX_CHECK(d.check_invariants());
  }
  for (std::size_t i = 0; i < n; ++i) WIX_CHECK(d.find(t.present[i]) == static_cast<Id>(i));
}

// 빈 트리와 원소 하나짜리 트리.
template <std::size_t M>
void test_tiny() {
  using D = BPlusTree<M>;
  TestData t;
  wix::test::make_test_data(t, 3, 0, 1);
  D d(t.pool);
  WIX_CHECK(!d.erase("a"));
  WIX_CHECK(!d.lower_bound("").valid());
  WIX_CHECK(!d.lower_bound("zzz").valid());
  WIX_CHECK(d.height() == 0);
  WIX_CHECK(d.insert(t.entries[1].key, 1));
  WIX_CHECK(d.height() == 1);
  WIX_CHECK(d.stats().node_count == 1);
  WIX_CHECK(d.stats().memory_bytes == D::leaf_bytes());
  WIX_CHECK(d.lower_bound("").valid());
  WIX_CHECK(d.lower_bound(t.present[1]).id() == 1);
  WIX_CHECK(!d.lower_bound(t.present[2]).valid());
  WIX_CHECK(d.insert(t.entries[0].key, 0));  // 최대 키보다 작은 키: 보통 경로
  WIX_CHECK(d.insert(t.entries[2].key, 2));  // 최대 키보다 큰 키: 꼬리 경로
  WIX_CHECK(d.check_invariants());
  WIX_CHECK(d.erase(t.present[2]));
  WIX_CHECK(d.erase(t.present[0]));
  WIX_CHECK(d.erase(t.present[1]));
  WIX_CHECK(!d.erase(t.present[1]));
  WIX_CHECK(d.height() == 0);
  WIX_CHECK(d.stats().node_count == 0);
  WIX_CHECK(d.check_invariants());
}

template <std::size_t M>
void run_targeted(const char* name) {
  std::printf("[%s] 구조별 테스트\n", name);
  test_tiny<M>();
  test_bulk_load_fill<M>();
  test_height<M>(true);
  test_height<M>(false);
  test_tail_path<M>();
  test_stale_routing_keys<M, false>();
  test_stale_routing_keys<M, true>();
}

}  // namespace

int main() {
  run_targeted<2>("BPlusTree<2>");
  run_targeted<3>("BPlusTree<3>");
  run_targeted<4>("BPlusTree<4>");
  run_targeted<5>("BPlusTree<5>");
  run_targeted<8>("BPlusTree<8>");
  run_targeted<16>("BPlusTree<16>");
  run_targeted<32>("BPlusTree<32>");
  run_targeted<64>("BPlusTree<64>");

  // 전체 표준 묶음: 분할과 병합이 가장 잦은 최솟값, 기본값, 선형 탐색 변형(홀수).
  wix::test::run_standard_suite<BPlusTree<2>>("BPlusTree<2>");
  wix::test::run_standard_suite<BPlusTree<32>>("BPlusTree<32>");
  wix::test::run_standard_suite<BPlusTree<5, true>>("BPlusTree<5, linear>");

  // 나머지는 줄인 묶음.
  run_reduced_suite<BPlusTree<3>>("BPlusTree<3>");
  run_reduced_suite<BPlusTree<4>>("BPlusTree<4>");
  run_reduced_suite<BPlusTree<5>>("BPlusTree<5>");
  run_reduced_suite<BPlusTree<7>>("BPlusTree<7>");
  run_reduced_suite<BPlusTree<8>>("BPlusTree<8>");
  run_reduced_suite<BPlusTree<16>>("BPlusTree<16>");
  run_reduced_suite<BPlusTree<64>>("BPlusTree<64>");
  run_reduced_suite<BPlusTree<128>>("BPlusTree<128>");
  run_reduced_suite<BPlusTree<2, true>>("BPlusTree<2, linear>");
  run_reduced_suite<BPlusTree<32, true>>("BPlusTree<32, linear>");
  run_reduced_suite<BPlusTree<128, true>>("BPlusTree<128, linear>");
  return 0;
}
