#define WIX_COUNT
// B+ 트리의 비교 횟수 테스트. 이 파일에서만 계수기를 켠다 (첫 줄의 WIX_COUNT).
//   - 이분 탐색 변형: find 한 번의 비교 횟수가 높이 * ceil(log2(MaxKeys + 1)) 이하
//   - 선형 탐색 변형: 큰 MaxKeys에서 이분 탐색보다 비교가 많다
//   - 꼬리 빠른 경로: 맨 오른쪽 리프에 자리가 있으면 삽입 한 번에 비교 한 번
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "wix/bplus_tree.hpp"

namespace {

using wix::BPlusTree;
using wix::Id;
using wix::kNotFound;
using wix::test::TestData;

constexpr std::size_t kWords = 20000;
constexpr std::size_t kAbsent = 5000;

// ceil(log2(x)), x >= 1.
std::size_t ceil_log2(std::size_t x) {
  std::size_t bits = 0;
  while ((std::size_t{1} << bits) < x) ++bits;
  return bits;
}

struct FindCost {
  std::uint64_t total = 0;  // 모든 조회의 비교 횟수 합
  std::uint64_t worst = 0;  // 조회 한 번의 최대 비교 횟수
};

template <class D>
FindCost measure_finds(const D& d, const TestData& t) {
  FindCost cost;
  const auto one = [&](const std::string& w, Id expected) {
    wix::reset_counters();
    const Id got = d.find(w);
    const std::uint64_t c = wix::counters().compares;
    WIX_CHECK(got == expected);
    cost.total += c;
    cost.worst = std::max(cost.worst, c);
  };
  for (std::size_t i = 0; i < t.present.size(); ++i) one(t.present[i], static_cast<Id>(i));
  for (const std::string& w : t.absent) one(w, kNotFound);
  return cost;
}

// 이분 탐색 변형의 상한. 일괄 적재한 트리와, 무작위 순서로 하나씩 넣은 트리 둘 다 본다.
template <std::size_t M>
FindCost test_binary_bound(const TestData& t) {
  using D = BPlusTree<M>;
  const std::size_t per_node = ceil_log2(M + 1);
  FindCost built_cost;

  {
    D d(t.pool);
    d.build(t.entries);
    WIX_CHECK(d.check_invariants());
    const std::uint64_t bound = d.height() * per_node;
    built_cost = measure_finds(d, t);
    std::printf("  MaxKeys %3zu 이분 (적재): 높이 %zu, 조회당 평균 %.2f, 최대 %llu, 상한 %llu\n", M,
                d.height(), static_cast<double>(built_cost.total) /
                                static_cast<double>(t.present.size() + t.absent.size()),
                static_cast<unsigned long long>(built_cost.worst),
                static_cast<unsigned long long>(bound));
    WIX_CHECK(built_cost.total > 0);  // C6: 비교가 공통 비교 함수를 거친다
    WIX_CHECK(built_cost.worst <= bound);
    // 조회는 적어도 층마다 한 번은 비교한다.
    WIX_CHECK(built_cost.total >= (t.present.size() + t.absent.size()) * d.height());
  }

  {
    D d(t.pool);
    std::vector<std::size_t> order(t.entries.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::mt19937_64 rng(17);
    std::shuffle(order.begin(), order.end(), rng);
    for (std::size_t i : order) WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    WIX_CHECK(d.check_invariants());
    const std::uint64_t bound = d.height() * per_node;
    const FindCost cost = measure_finds(d, t);
    std::printf("  MaxKeys %3zu 이분 (삽입): 높이 %zu, 최대 %llu, 상한 %llu\n", M, d.height(),
                static_cast<unsigned long long>(cost.worst),
                static_cast<unsigned long long>(bound));
    WIX_CHECK(cost.worst <= bound);
  }
  return built_cost;
}

// 선형 탐색 변형: 조회 한 번에 층마다 최대 MaxKeys번. 큰 MaxKeys에서 이분 탐색보다 많아야 한다.
template <std::size_t M>
void test_linear_vs_binary(const TestData& t, const FindCost& binary) {
  using D = BPlusTree<M, true>;
  D d(t.pool);
  d.build(t.entries);
  WIX_CHECK(d.check_invariants());
  const FindCost linear = measure_finds(d, t);
  std::printf("  MaxKeys %3zu 선형 (적재): 합계 %llu (이분 %llu), 최대 %llu\n", M,
              static_cast<unsigned long long>(linear.total),
              static_cast<unsigned long long>(binary.total),
              static_cast<unsigned long long>(linear.worst));
  WIX_CHECK(linear.worst <= d.height() * M);
  WIX_CHECK(linear.total > binary.total);
}

// 꼬리 빠른 경로를 비교 횟수로 확인한다.
template <std::size_t M>
void test_tail_counts(const TestData& t) {
  using D = BPlusTree<M>;
  const std::size_t per_node = ceil_log2(M + 1);
  D d(t.pool);

  // 오름차순 삽입. 맨 오른쪽 리프에 자리가 있으면 비교 1번, 꽉 찼으면 1 + 내려가는 비용.
  // 분할 뒤 오른쪽 리프에는 floor((M + 1) / 2)개가 있으므로 다음 분할까지
  // M - floor((M + 1) / 2) = floor(M / 2)번은 빠른 경로를 탄다.
  std::uint64_t total = 0;
  std::uint64_t fast = 0;
  std::uint64_t slow = 0;
  for (std::size_t i = 0; i < t.entries.size(); ++i) {
    const std::size_t height_before = d.height();
    wix::reset_counters();
    WIX_CHECK(d.insert(t.entries[i].key, t.entries[i].id));
    const std::uint64_t c = wix::counters().compares;
    total += c;
    if (i == 0) {
      WIX_CHECK(c == 0);  // 빈 트리에 넣을 때는 비교가 없다
    } else if (c == 1) {
      ++fast;
    } else {
      ++slow;
      WIX_CHECK(c <= 1 + height_before * per_node);
    }
  }
  WIX_CHECK(d.check_invariants());
  const std::uint64_t n = t.entries.size();
  WIX_CHECK(fast + slow + 1 == n);
  // 느린 경로는 (M / 2 + 1)번에 한 번꼴이다.
  WIX_CHECK(slow <= n / (M / 2 + 1) + 1);
  std::printf("  MaxKeys %3zu 오름차순 삽입: 빠른 경로 %llu, 느린 경로 %llu, 삽입당 평균 %.2f\n", M,
              static_cast<unsigned long long>(fast), static_cast<unsigned long long>(slow),
              static_cast<double>(total) / static_cast<double>(n));

  // 최대 키와 같은 키를 다시 넣으면 비교 한 번으로 거절한다.
  wix::reset_counters();
  WIX_CHECK(!d.insert(t.entries.back().key, 0));
  WIX_CHECK(wix::counters().compares == 1);

  // 일괄 적재 뒤에도 꼬리 경로가 살아 있어야 한다. 마지막 리프에 자리가 있게 만든다.
  const std::size_t base = 10 * M + (M + 1) / 2;  // 마지막 리프가 절반만 찬다
  d.build(std::span<const wix::Entry>(t.entries.data(), base));
  wix::reset_counters();
  WIX_CHECK(d.insert(t.entries[base].key, t.entries[base].id));
  WIX_CHECK(wix::counters().compares == 1);
  WIX_CHECK(d.check_invariants());
}

}  // namespace

int main() {
  // 계수기가 실제로 켜져 있는지 먼저 본다.
  wix::reset_counters();
  (void)wix::compare("a", "b");
  WIX_CHECK(wix::counters().compares == 1);

  TestData t;
  wix::test::make_test_data(t, kWords, kAbsent, 2024);

  std::printf("[BPlusTree 비교 횟수] 무작위 %zu 단어, 없는 단어 %zu\n", kWords, kAbsent);
  test_binary_bound<2>(t);
  test_binary_bound<3>(t);
  test_binary_bound<4>(t);
  test_binary_bound<5>(t);
  test_binary_bound<8>(t);
  test_binary_bound<16>(t);
  const FindCost b32 = test_binary_bound<32>(t);
  const FindCost b64 = test_binary_bound<64>(t);
  const FindCost b128 = test_binary_bound<128>(t);

  test_linear_vs_binary<32>(t, b32);
  test_linear_vs_binary<64>(t, b64);
  test_linear_vs_binary<128>(t, b128);

  test_tail_counts<4>(t);
  test_tail_counts<5>(t);
  test_tail_counts<32>(t);
  test_tail_counts<128>(t);

  const std::string path = wix::test::real_dict_path();
  if (!path.empty()) {
    TestData real;
    wix::test::load_test_data(real, path, kAbsent, 11);
    std::printf("[BPlusTree 비교 횟수] 실제 사전 %zu 단어\n", real.present.size());
    const FindCost r32 = test_binary_bound<32>(real);
    test_linear_vs_binary<32>(real, r32);
    const FindCost r128 = test_binary_bound<128>(real);
    test_linear_vs_binary<128>(real, r128);
  } else {
    std::printf("[BPlusTree 비교 횟수] 실제 사전 파일이 없어 건너뜀\n");
  }

  std::printf("[BPlusTree 비교 횟수] 통과\n");
  return 0;
}
