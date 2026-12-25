// 모든 구조에 똑같이 적용하는 테스트 틀.
// 설계: architect.md 7절. 요구사항: prd/05-requirements.md의 V1~V3.
//
// 쓰는 법 (tests/test_<이름>.cpp):
//
//   #include "test_support.hpp"
//   #include "wix/my_dict.hpp"
//   int main() {
//     wix::test::run_standard_suite<wix::MyDict>("MyDict");
//     return 0;
//   }
//
// 생성자에 pool 말고 인자가 더 있으면 뒤에 붙인다:
//   wix::test::run_standard_suite<wix::MyDict>("MyDict(8)", 8);
//
// 기준은 구조와 무관한 std::map<std::string, Id>와 정렬된 std::vector<std::string>이다.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "wix/core.hpp"
#include "wix/dictionary.hpp"
#include "wix/io.hpp"

#define WIX_CHECK(cond)                                                                  \
  do {                                                                                   \
    if (!(cond)) {                                                                       \
      std::fprintf(stderr, "%s:%d: 검사 실패: %s\n", __FILE__, __LINE__, #cond);         \
      std::exit(1);                                                                      \
    }                                                                                    \
  } while (0)

namespace wix::test {

// 서로 다른 무작위 소문자 단어 n개. 같은 seed면 항상 같은 결과다.
inline std::vector<std::string> make_words(std::size_t n, std::uint64_t seed,
                                           std::size_t max_len = 10) {
  std::mt19937_64 rng(seed);
  std::set<std::string> seen;
  std::vector<std::string> words;
  words.reserve(n);
  while (words.size() < n) {
    const std::size_t len = 1 + rng() % max_len;
    std::string w(len, 'a');
    // 글자 종류를 줄여서 공통 접두사가 긴 단어가 많이 나오게 한다.
    for (char& c : w) c = static_cast<char>('a' + rng() % 6);
    if (seen.insert(w).second) words.push_back(std::move(w));
  }
  return words;
}

struct TestData {
  StringPool pool;
  std::vector<Entry> entries;        // 키 순으로 정렬. 번호는 순위.
  std::vector<std::string> present;  // entries와 같은 순서의 단어
  std::vector<std::string> absent;   // 사전에 없는 단어
};

inline void fill_test_data(TestData& t, std::vector<std::string> present,
                           std::vector<std::string> absent) {
  std::sort(present.begin(), present.end());
  t.present = std::move(present);
  t.absent = std::move(absent);
  for (std::size_t i = 0; i < t.present.size(); ++i) {
    t.entries.push_back(Entry{t.pool.add(t.present[i]), static_cast<Id>(i)});
  }
}

// 무작위 단어로 만든 사전.
inline void make_test_data(TestData& t, std::size_t n_present, std::size_t n_absent,
                           std::uint64_t seed) {
  std::vector<std::string> all = make_words(n_present + n_absent, seed);
  std::vector<std::string> present(all.begin(), all.begin() + static_cast<long>(n_present));
  std::vector<std::string> absent(all.begin() + static_cast<long>(n_present), all.end());
  fill_test_data(t, std::move(present), std::move(absent));
}

// 전처리가 만든 실제 사전 파일. 없으면 빈 문자열.
inline std::string real_dict_path() {
#ifdef WIX_SOURCE_DIR
  const std::string path = std::string(WIX_SOURCE_DIR) + "/data/processed/dict-50000.txt";
  if (std::filesystem::exists(path)) return path;
#endif
  return {};
}

// 실제 사전 파일로 만든 사전. 없는 단어는 사전에 없는 무작위 단어다.
inline void load_test_data(TestData& t, const std::string& path, std::size_t n_absent,
                           std::uint64_t seed) {
  StringPool tmp;
  std::vector<std::string> present;
  for (Ref r : load_lines(path, tmp)) present.emplace_back(tmp.view(r));
  const std::set<std::string> in_dict(present.begin(), present.end());
  std::vector<std::string> absent;
  for (const std::string& w : make_words(n_absent * 2, seed, 12)) {
    if (absent.size() == n_absent) break;
    if (!in_dict.count(w)) absent.push_back(w);
  }
  fill_test_data(t, std::move(present), std::move(absent));
}

template <class D>
void check_invariants_if_any(const D& d) {
  if constexpr (HasInvariantCheck<D>) {
    WIX_CHECK(d.check_invariants());
  } else {
    (void)d;
  }
}

// d의 내용이 (words, ids)와 정확히 같은지 확인한다. words는 정렬되어 있어야 한다.
template <Dictionary D>
void verify_contents(const D& d, const StringPool& pool, const std::vector<std::string>& words,
                     const std::vector<Id>& ids, const std::vector<std::string>& absent) {
  WIX_CHECK(d.size() == words.size());
  for (std::size_t i = 0; i < words.size(); ++i) WIX_CHECK(d.find(words[i]) == ids[i]);
  for (const std::string& w : absent) WIX_CHECK(d.find(w) == kNotFound);
  check_invariants_if_any(d);

  if constexpr (OrderedDictionary<D>) {
    // 맨 앞부터 끝까지 순회하면 모든 원소가 키 순으로 나와야 한다.
    auto cur = d.lower_bound(std::string_view{});
    for (std::size_t i = 0; i < words.size(); ++i) {
      WIX_CHECK(cur.valid());
      WIX_CHECK(pool.view(cur.key()) == words[i]);
      WIX_CHECK(cur.id() == ids[i]);
      cur.next();
    }
    WIX_CHECK(!cur.valid());

    // 있는 단어와 없는 단어로 lower_bound를 확인한다.
    const auto probe = [&](const std::string& w) {
      const auto it = std::lower_bound(words.begin(), words.end(), w);
      const auto c = d.lower_bound(w);
      if (it == words.end()) {
        WIX_CHECK(!c.valid());
      } else {
        WIX_CHECK(c.valid());
        WIX_CHECK(pool.view(c.key()) == *it);
        WIX_CHECK(c.id() == ids[static_cast<std::size_t>(it - words.begin())]);
      }
    };
    const std::size_t step = words.size() / 1000 + 1;
    for (std::size_t i = 0; i < words.size(); i += step) probe(words[i]);
    const std::size_t astep = absent.size() / 1000 + 1;
    for (std::size_t i = 0; i < absent.size(); i += astep) probe(absent[i]);
    probe(std::string(20, 'z'));  // 모든 키보다 뒤
  }
}

// V1: 일괄 적재와 조회. 정렬된 입력, 섞인 입력, 다시 적재, 빈 적재를 본다.
template <Dictionary D, class... Args>
void test_lookup(const TestData& t, const Args&... args) {
  std::vector<Id> ids;
  for (const Entry& e : t.entries) ids.push_back(e.id);

  D d(t.pool, args...);
  WIX_CHECK(d.size() == 0);
  WIX_CHECK(d.find("a") == kNotFound);
  check_invariants_if_any(d);

  d.build(t.entries);
  verify_contents(d, t.pool, t.present, ids, t.absent);

  // 정렬 안 된 입력도 받아야 한다.
  std::vector<Entry> shuffled = t.entries;
  std::mt19937_64 rng(12345);
  std::shuffle(shuffled.begin(), shuffled.end(), rng);
  d.build(shuffled);
  verify_contents(d, t.pool, t.present, ids, t.absent);

  // build는 기존 내용을 버려야 한다.
  const std::size_t half = t.entries.size() / 2;
  const std::vector<Entry> first(t.entries.begin(), t.entries.begin() + static_cast<long>(half));
  d.build(first);
  WIX_CHECK(d.size() == half);
  if (half < t.present.size()) WIX_CHECK(d.find(t.present[half]) == kNotFound);
  check_invariants_if_any(d);

  d.build(std::span<const Entry>{});
  WIX_CHECK(d.size() == 0);
  check_invariants_if_any(d);
}

// V2, V3: 무작위 삽입·삭제·조회를 기준 구현과 매 단계 비교한다.
// 불변식은 check_every번에 한 번 확인한다 (1이면 매 연산 뒤).
template <Dictionary D, class... Args>
void test_random_ops(std::size_t n_ops, std::size_t universe, std::uint64_t seed,
                     std::size_t check_every, const Args&... args) {
  const std::vector<std::string> words = make_words(universe, seed);
  StringPool pool;
  std::vector<Ref> refs;
  for (const std::string& w : words) refs.push_back(pool.add(w));

  std::mt19937_64 rng(seed ^ 0x9e3779b97f4a7c15ULL);
  std::map<std::string, Id> ref;
  D d(pool, args...);

  const auto full_check = [&] {
    std::vector<std::string> ws;
    std::vector<Id> ids;
    std::vector<std::string> absent;
    for (const auto& [w, id] : ref) {
      ws.push_back(w);
      ids.push_back(id);
    }
    for (const std::string& w : words) {
      if (!ref.count(w)) absent.push_back(w);
    }
    verify_contents(d, pool, ws, ids, absent);
  };

  // 일부를 build로 넣고 시작한다. 일괄 적재 뒤의 수정도 확인하기 위해서다.
  {
    std::vector<Entry> initial;
    for (std::size_t i = 0; i < universe; i += 3) {
      const Id id = static_cast<Id>(rng() % 1000000);
      ref.emplace(words[i], id);
      initial.push_back(Entry{refs[i], id});
    }
    d.build(initial);
    full_check();
  }

  for (std::size_t op = 0; op < n_ops; ++op) {
    const std::size_t i = rng() % universe;
    const std::size_t kind = rng() % 100;
    if (kind < 45) {
      const Id id = static_cast<Id>(rng() % 1000000);
      const bool expected = ref.emplace(words[i], id).second;
      WIX_CHECK(d.insert(refs[i], id) == expected);
    } else if (kind < 75) {
      const bool expected = ref.erase(words[i]) == 1;
      WIX_CHECK(d.erase(words[i]) == expected);
    } else {
      const auto it = ref.find(words[i]);
      WIX_CHECK(d.find(words[i]) == (it == ref.end() ? kNotFound : it->second));
    }
    WIX_CHECK(d.size() == ref.size());
    if (check_every != 0 && op % check_every == 0) check_invariants_if_any(d);
    if (op % 5000 == 4999) full_check();
  }
  full_check();

  // 아래 단계들도 check_every 간격으로만 불변식을 확인한다.
  // 불변식 검사가 O(n)인 구조에서 큰 범위를 매번 확인하면 테스트가 분 단위로 길어진다.
  // 매 연산 뒤 확인은 check_every가 1인 작은 범위 실행이 맡는다.
  std::size_t step = 0;
  const auto step_check = [&] {
    if (check_every != 0 && step++ % check_every == 0) check_invariants_if_any(d);
  };

  // 전부 지워서 빈 상태까지 간다.
  for (std::size_t i = 0; i < universe; ++i) {
    const bool expected = ref.erase(words[i]) == 1;
    WIX_CHECK(d.erase(words[i]) == expected);
    step_check();
  }
  WIX_CHECK(d.size() == 0);
  full_check();

  // 오름차순으로 전부 넣는다 (끝에 붙이는 경로).
  std::vector<std::size_t> order(universe);
  for (std::size_t i = 0; i < universe; ++i) order[i] = i;
  std::sort(order.begin(), order.end(),
            [&](std::size_t a, std::size_t b) { return words[a] < words[b]; });
  for (std::size_t i : order) {
    ref.emplace(words[i], static_cast<Id>(i));
    WIX_CHECK(d.insert(refs[i], static_cast<Id>(i)));
    step_check();
  }
  full_check();

  // 뒤에서부터 전부 지우고, 내림차순으로 전부 넣는다 (맨 앞에 넣는 경로).
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    ref.erase(words[*it]);
    WIX_CHECK(d.erase(words[*it]));
    step_check();
  }
  WIX_CHECK(d.size() == 0);
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    ref.emplace(words[*it], static_cast<Id>(*it));
    WIX_CHECK(d.insert(refs[*it], static_cast<Id>(*it)));
    step_check();
  }
  full_check();
}

// 모든 구조가 통과해야 하는 표준 묶음.
template <Dictionary D, class... Args>
void run_standard_suite(const char* name, const Args&... args) {
  std::printf("[%s] 적재와 조회 (작은 사전)\n", name);
  for (std::size_t n : {0u, 1u, 2u, 7u, 8u, 9u, 63u, 64u, 65u, 1000u}) {
    TestData t;
    make_test_data(t, n, 200, 1000 + n);
    test_lookup<D>(t, args...);
  }

  std::printf("[%s] 적재와 조회 (무작위 2만 단어, 없는 단어 1만)\n", name);
  {
    TestData t;
    make_test_data(t, 20000, 10000, 7);
    test_lookup<D>(t, args...);
  }

  const std::string path = real_dict_path();
  if (!path.empty()) {
    std::printf("[%s] 적재와 조회 (실제 사전 %s)\n", name, path.c_str());
    TestData t;
    load_test_data(t, path, 10000, 11);
    test_lookup<D>(t, args...);
  } else {
    std::printf("[%s] 실제 사전 파일이 없어 건너뜀 (data/processed/dict-50000.txt)\n", name);
  }

  std::printf("[%s] 무작위 연산 10만 회, 불변식은 매 연산 뒤 확인\n", name);
  test_random_ops<D>(100000, 600, 42, 1, args...);

  std::printf("[%s] 무작위 연산 10만 회 (큰 범위)\n", name);
  test_random_ops<D>(100000, 20000, 43, 997, args...);

  std::printf("[%s] 통과\n", name);
}

}  // namespace wix::test
