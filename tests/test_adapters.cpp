// 공통 기반(비교 함수, 문자열 저장소)과 라이브러리 어댑터 세 개의 테스트.
#include <string>
#include <string_view>

#include "test_support.hpp"
#include "wix/hash_dict.hpp"
#include "wix/map_dict.hpp"
#include "wix/sorted_vector_dict.hpp"

namespace {

int sign(int x) { return (x > 0) - (x < 0); }

void test_compare() {
  using wix::compare;
  using wix::equal;
  WIX_CHECK(compare("", "") == 0);
  WIX_CHECK(compare("", "a") < 0);
  WIX_CHECK(compare("a", "") > 0);
  WIX_CHECK(compare("a", "a") == 0);
  WIX_CHECK(compare("a", "b") < 0);
  WIX_CHECK(compare("ab", "a") > 0);
  WIX_CHECK(compare("a", "ab") < 0);
  WIX_CHECK(compare("abc", "abd") < 0);
  WIX_CHECK(compare("b", "ab") > 0);
  WIX_CHECK(equal("", ""));
  WIX_CHECK(equal("abc", "abc"));
  WIX_CHECK(!equal("abc", "abd"));
  WIX_CHECK(!equal("abc", "ab"));

  // std::string의 순서와 같아야 한다.
  const std::vector<std::string> words = wix::test::make_words(300, 5);
  for (const std::string& a : words) {
    for (const std::string& b : words) {
      WIX_CHECK(sign(compare(a, b)) == sign(a.compare(b)));
      WIX_CHECK(equal(a, b) == (a == b));
    }
  }
}

void test_pool() {
  wix::StringPool pool;
  const wix::Ref a = pool.add("hello");
  const wix::Ref b = pool.add("");
  const wix::Ref c = pool.add("world");
  WIX_CHECK(pool.view(a) == "hello");
  WIX_CHECK(pool.view(b).empty());
  WIX_CHECK(pool.view(c) == "world");
  WIX_CHECK(pool.bytes() == 10);
}

void test_counters() {
  wix::reset_counters();
  (void)wix::compare("a", "b");
  (void)wix::equal("a", "b");
  (void)wix::hash("a");
  const wix::Counters c = wix::counters();
#ifdef WIX_COUNT
  WIX_CHECK(c.compares == 2);
  WIX_CHECK(c.hashes == 1);
#else
  WIX_CHECK(c.compares == 0);
  WIX_CHECK(c.hashes == 0);
#endif
}

void test_memory_stats() {
  wix::test::TestData t;
  wix::test::make_test_data(t, 1000, 0, 3);
  wix::MapDict m(t.pool);
  wix::HashDict h(t.pool);
  wix::SortedVectorDict v(t.pool);
  WIX_CHECK(m.stats().memory_bytes == 0);
  m.build(t.entries);
  h.build(t.entries);
  v.build(t.entries);
  // 원소당 최소한 항목 크기만큼은 써야 한다.
  WIX_CHECK(m.stats().memory_bytes >= 1000 * sizeof(wix::Entry));
  WIX_CHECK(h.stats().memory_bytes >= 1000 * sizeof(wix::Entry));
  WIX_CHECK(v.stats().memory_bytes >= 1000 * sizeof(wix::Entry));
}

}  // namespace

int main() {
  test_compare();
  test_pool();
  test_counters();
  test_memory_stats();
  wix::test::run_standard_suite<wix::MapDict>("MapDict");
  wix::test::run_standard_suite<wix::HashDict>("HashDict");
  wix::test::run_standard_suite<wix::SortedVectorDict>("SortedVectorDict");
  return 0;
}
