// 측정 프로그램이 이름으로 고를 수 있는 구조의 목록.
// 새 구조를 측정에 넣으려면 여기에 한 줄을 추가한다.
//
// 이름 규칙
//   map, hash, sorted_vector          라이브러리 어댑터
//   hc:<핫>:<콜드>                    핫/콜드 조합기. 예: hc:sorted_vector:hash
#pragma once

#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "wix/core.hpp"
#include "wix/hash_dict.hpp"
#include "wix/map_dict.hpp"
#include "wix/sorted_vector_dict.hpp"

namespace wix::bench {

// 모든 단일 구조는 pool 하나만으로 만들 수 있어야 한다.
// 생성자 인자가 더 필요한 구조는 여기서 얇은 파생 타입으로 감싼다.

// 이름에 맞는 단일 구조 타입으로 f(std::type_identity<D>{})를 부른다.
// 모르는 이름이면 false.
template <class F>
bool dispatch_single(std::string_view name, F&& f) {
  if (name == "map") return f(std::type_identity<MapDict>{}), true;
  if (name == "hash") return f(std::type_identity<HashDict>{}), true;
  if (name == "sorted_vector") return f(std::type_identity<SortedVectorDict>{}), true;
  return false;
}

// 핫 쪽에 쓸 수 있는 구조. 조합 수가 컴파일 시간을 좌우하므로 따로 둔다.
template <class F>
bool dispatch_hot(std::string_view name, F&& f) {
  if (name == "map") return f(std::type_identity<MapDict>{}), true;
  if (name == "hash") return f(std::type_identity<HashDict>{}), true;
  if (name == "sorted_vector") return f(std::type_identity<SortedVectorDict>{}), true;
  return false;
}

inline std::vector<std::string> single_names() { return {"map", "hash", "sorted_vector"}; }
inline std::vector<std::string> hot_names() { return {"map", "hash", "sorted_vector"}; }

}  // namespace wix::bench
