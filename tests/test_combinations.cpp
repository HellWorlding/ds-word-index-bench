// 직접 구현한 구조끼리의 조합 테스트.
// 각 구조의 테스트는 어댑터만 써서 조합기를 확인하므로, 실험에 쓰는 조합(D29)과
// 직접 구현한 구조를 핫이나 콜드로 넣은 경우는 여기서 따로 확인한다.
#include <vector>

#include "test_support.hpp"
#include "wix/bplus_tree.hpp"
#include "wix/hash_dict.hpp"
#include "wix/hot_cold.hpp"
#include "wix/indexed_list.hpp"
#include "wix/sorted_vector_dict.hpp"

namespace {

// 표준 묶음의 두 테스트(번호가 순위인 것, 번호가 무작위인 것) 모두에서
// 핫과 콜드에 원소가 골고루 가도록 3의 배수를 핫으로 둔다.
std::vector<wix::Id> multiples_of_three() {
  std::vector<wix::Id> ids;
  for (wix::Id id = 0; id < 1000000; id += 3) ids.push_back(id);
  return ids;
}

}  // namespace

int main() {
  using wix::BPlusTree;
  using wix::HashDict;
  using wix::HotCold;
  using wix::IndexedList;
  using wix::SortedVectorDict;
  const std::vector<wix::Id> hot = multiples_of_three();
  const std::span<const wix::Id> hot_ids(hot);

  // 실험 E3의 조합 (D29).
  wix::test::run_standard_suite<HotCold<SortedVectorDict, BPlusTree<32>>>(
      "HotCold<SortedVector, BPlus32>", hot_ids);
  wix::test::run_standard_suite<HotCold<HashDict, BPlusTree<32>>>("HotCold<Hash, BPlus32>",
                                                                  hot_ids);

  // 직접 구현한 구조를 양쪽에 넣은 경우. 작은 노드는 분할과 병합이 잦다.
  wix::test::run_standard_suite<HotCold<BPlusTree<4>, IndexedList>>(
      "HotCold<BPlus4, IndexedList>", hot_ids);
  wix::test::run_standard_suite<HotCold<IndexedList, BPlusTree<8>>>(
      "HotCold<IndexedList, BPlus8>", hot_ids);
  return 0;
}
