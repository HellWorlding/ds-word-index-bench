// 측정 프로그램이 이름으로 고를 수 있는 구조의 목록.
// 새 구조를 측정에 넣으려면 여기에 한 줄을 추가한다.
//
// 이름 규칙
//   map, hash, sorted_vector          라이브러리 어댑터
//   bplus<M>                          B+ 트리, 노드당 최대 키 M개, 노드 안 이분 탐색
//   bplus<M>_linear                   같은 트리, 노드 안 선형 탐색
//   ilist_sqrt                        인덱스 리스트, 간격 √n
//   ilist_log                         인덱스 리스트, 인덱스 약 log2(n)개
//   ilist_fixed<G>                    인덱스 리스트, 고정 간격 G
//   hc:<핫>:<콜드>                    핫/콜드 조합기. 예: hc:sorted_vector:bplus32
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "wix/bplus_tree.hpp"
#include "wix/core.hpp"
#include "wix/hash_dict.hpp"
#include "wix/indexed_list.hpp"
#include "wix/map_dict.hpp"
#include "wix/sorted_vector_dict.hpp"

namespace wix::bench {

// 모든 단일 구조는 pool 하나만으로 만들 수 있어야 한다 (핫/콜드 조합기가 그렇게 만든다).
// 인덱스 리스트는 간격 정책을 생성자 인자로 받으므로, 정책별로 얇은 파생 타입을 둔다.
struct IListSqrt : IndexedList {
  explicit IListSqrt(const StringPool& pool) : IndexedList(pool, GapPolicy::sqrt()) {}
};
struct IListLog : IndexedList {
  explicit IListLog(const StringPool& pool) : IndexedList(pool, GapPolicy::log_count()) {}
};
template <std::size_t G>
struct IListFixed : IndexedList {
  explicit IListFixed(const StringPool& pool) : IndexedList(pool, GapPolicy::fixed(G)) {}
};

// 이름에 맞는 단일 구조 타입으로 f(std::type_identity<D>{})를 부른다.
// 모르는 이름이면 false.
#define WIX_BENCH_CASE(text, ...) \
  if (name == (text)) return f(std::type_identity<__VA_ARGS__>{}), true

template <class F>
bool dispatch_single(std::string_view name, F&& f) {
  WIX_BENCH_CASE("map", MapDict);
  WIX_BENCH_CASE("hash", HashDict);
  WIX_BENCH_CASE("sorted_vector", SortedVectorDict);

  WIX_BENCH_CASE("bplus4", BPlusTree<4>);
  WIX_BENCH_CASE("bplus8", BPlusTree<8>);
  WIX_BENCH_CASE("bplus16", BPlusTree<16>);
  WIX_BENCH_CASE("bplus32", BPlusTree<32>);
  WIX_BENCH_CASE("bplus64", BPlusTree<64>);
  WIX_BENCH_CASE("bplus128", BPlusTree<128>);
  WIX_BENCH_CASE("bplus4_linear", BPlusTree<4, true>);
  WIX_BENCH_CASE("bplus8_linear", BPlusTree<8, true>);
  WIX_BENCH_CASE("bplus16_linear", BPlusTree<16, true>);
  WIX_BENCH_CASE("bplus32_linear", BPlusTree<32, true>);
  WIX_BENCH_CASE("bplus64_linear", BPlusTree<64, true>);
  WIX_BENCH_CASE("bplus128_linear", BPlusTree<128, true>);

  WIX_BENCH_CASE("ilist_sqrt", IListSqrt);
  WIX_BENCH_CASE("ilist_log", IListLog);
  WIX_BENCH_CASE("ilist_fixed1", IListFixed<1>);
  WIX_BENCH_CASE("ilist_fixed8", IListFixed<8>);
  WIX_BENCH_CASE("ilist_fixed16", IListFixed<16>);
  WIX_BENCH_CASE("ilist_fixed32", IListFixed<32>);
  WIX_BENCH_CASE("ilist_fixed64", IListFixed<64>);
  WIX_BENCH_CASE("ilist_fixed128", IListFixed<128>);
  WIX_BENCH_CASE("ilist_fixed256", IListFixed<256>);
  return false;
}

// 핫 쪽에 쓸 수 있는 구조. (핫 수) × (단일 구조 수)만큼 조합이 컴파일되므로 따로 둔다.
template <class F>
bool dispatch_hot(std::string_view name, F&& f) {
  WIX_BENCH_CASE("map", MapDict);
  WIX_BENCH_CASE("hash", HashDict);
  WIX_BENCH_CASE("sorted_vector", SortedVectorDict);
  WIX_BENCH_CASE("bplus32", BPlusTree<32>);
  return false;
}

#undef WIX_BENCH_CASE

inline std::vector<std::string> single_names() {
  return {"map",           "hash",           "sorted_vector",  "bplus4",         "bplus8",
          "bplus16",       "bplus32",        "bplus64",        "bplus128",       "bplus4_linear",
          "bplus8_linear", "bplus16_linear", "bplus32_linear", "bplus64_linear", "bplus128_linear",
          "ilist_sqrt",    "ilist_log",      "ilist_fixed1",   "ilist_fixed8",   "ilist_fixed16",
          "ilist_fixed32", "ilist_fixed64",  "ilist_fixed128", "ilist_fixed256"};
}
inline std::vector<std::string> hot_names() { return {"map", "hash", "sorted_vector", "bplus32"}; }

}  // namespace wix::bench
