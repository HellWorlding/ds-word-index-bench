// B+ 트리. 직접 구현한 정렬 구조다.
// 설계: architect.md 4.2절. 요구사항: prd/05-requirements.md의 B1~B5. 결정: D22~D24.
//
// 모양
//   - 내부 노드는 길 안내용 키 참조와 자식 포인터만 갖는다.
//   - 리프는 (키 참조, 번호)를 갖고, 다음 리프를 가리키는 연결 하나(next)를 갖는다.
//   - MaxKeys는 노드 하나(리프든 내부든)에 들어가는 키의 최대 개수다.
//     내부 노드의 자식 수는 최대 MaxKeys + 1이다.
//
// 절반 이상 차 있다는 것 (B2)
//   - 리프:       키 수가 ceil(MaxKeys / 2) 이상
//   - 내부 노드:  키 수가 floor(MaxKeys / 2) 이상 (자식 수로는 floor(MaxKeys / 2) + 1 이상)
//   - 루트는 예외다. 루트가 리프면 키 1개 이상, 내부 노드면 키 1개(자식 2개) 이상.
//   - 빈 트리는 루트가 없다 (height() == 0).
//
// MaxKeys의 최솟값은 2다.
//   1이면 내부 노드의 최소 키 수가 0이 되어 자식이 하나뿐인 노드가 허용되고,
//   높이가 log n으로 묶이지 않는다. 2부터는 분할과 병합이 모두 맞아떨어진다:
//     리프 분할:  MaxKeys + 1개를 ceil, floor로 나누면 둘 다 ceil(MaxKeys / 2) 이상
//     리프 병합:  (최소 - 1) + 최소 = 2 * ceil(MaxKeys / 2) - 1 <= MaxKeys
//     내부 분할:  MaxKeys + 1개 중 가운데 하나를 올리고 ceil(MaxKeys / 2), floor(MaxKeys / 2)
//     내부 병합:  (최소 - 1) + 최소 + 내려온 키 1 = 2 * floor(MaxKeys / 2) <= MaxKeys
//   홀수 값도 된다.
//
// 길 안내 키의 규칙
//   내부 노드의 keys[i]는 children[i]와 children[i + 1]을 가른다:
//       children[i]의 모든 키  <  keys[i]  <=  children[i + 1]의 모든 키
//   내려갈 때는 "word 이하인 키의 수"번째 자식으로 간다.
//   keys[i]는 분할이나 적재 때의 오른쪽 부분 트리의 최소 키를 복사한 것이고,
//   그 뒤로 그 키가 지워져도 위 부등식만 지켜지면 그대로 둔다. 그래서 길 안내 키가
//   지금 트리에 없는 단어일 수 있다 (문자열 저장소는 지워지지 않으므로 참조는 유효하다).
//   이 규칙 덕분에 맨 오른쪽 리프 끝에 붙이는 삽입은 부모의 키를 고칠 필요가 없다.
//
// 노드 안 탐색
//   기본은 이분 탐색이다. LinearSearch가 true면 앞에서부터 훑는다 (E4의 변형, D23).
//   어느 쪽이든 키 비교는 wix::compare만 쓴다.
//
// 꼬리 빠른 경로
//   맨 오른쪽 리프를 기억해 둔다. 새 키가 지금의 최대 키보다 크고 그 리프에 자리가 있으면
//   루트부터 내려가지 않고 비교 한 번으로 끝에 붙인다. 그 리프가 꽉 차 있으면 보통 경로로
//   내려가서 분할한다.
#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string_view>
#include <vector>

#include "wix/core.hpp"
#include "wix/dictionary.hpp"

namespace wix {

template <std::size_t MaxKeys = 32, bool LinearSearch = false>
class BPlusTree {
  static_assert(MaxKeys >= 2, "MaxKeys는 2 이상이어야 한다 (파일 머리의 설명 참고)");
  static_assert(MaxKeys <= 65535, "MaxKeys가 너무 크다");

  static constexpr std::uint32_t kMax = static_cast<std::uint32_t>(MaxKeys);
  static constexpr std::uint32_t kLeafMin = (kMax + 1) / 2;  // ceil(MaxKeys / 2)
  static constexpr std::uint32_t kInternalMin = kMax / 2;    // floor(MaxKeys / 2), 키 수 기준
  // 내부 노드의 자식이 2개 이상이므로 높이는 33을 넘지 못한다 (원소 수가 32비트 번호 범위).
  static constexpr std::size_t kMaxDepth = 64;

  struct Node {
    std::uint32_t count = 0;  // 들어 있는 키의 수
  };

  struct Leaf : Node {
    Ref keys[MaxKeys];
    Id ids[MaxKeys];
    Leaf* next = nullptr;
  };

  struct Internal : Node {
    Ref keys[MaxKeys];
    Node* children[MaxKeys + 1];
  };

  // 루트에서 리프까지 내려가며 지나온 내부 노드와 고른 자식 번호.
  struct Path {
    Internal* node[kMaxDepth];
    std::uint32_t idx[kMaxDepth];
  };

 public:
  class Cursor {
   public:
    Cursor() = default;
    [[nodiscard]] bool valid() const { return leaf_ != nullptr; }
    [[nodiscard]] Ref key() const { return leaf_->keys[idx_]; }
    [[nodiscard]] Id id() const { return leaf_->ids[idx_]; }
    void next() {
      if (++idx_ == leaf_->count) {
        leaf_ = leaf_->next;
        idx_ = 0;
      }
    }

   private:
    friend class BPlusTree;
    Cursor(const Leaf* leaf, std::uint32_t idx) : leaf_(leaf), idx_(idx) {}
    const Leaf* leaf_ = nullptr;
    std::uint32_t idx_ = 0;
  };

  explicit BPlusTree(const StringPool& pool) : pool_(&pool) {}
  BPlusTree(const BPlusTree&) = delete;
  BPlusTree& operator=(const BPlusTree&) = delete;
  ~BPlusTree() { clear(); }

  // 기존 내용을 버리고 entries로 다시 채운다 (B5).
  // 리프를 왼쪽부터 꽉 채우고, 그 위층을 아래에서 위로 쌓는다.
  // 각 층의 마지막 노드가 절반에 못 미치면 바로 앞 노드와 반씩 나눈다.
  void build(std::span<const Entry> entries) {
    clear();
    if (entries.empty()) return;
    if (is_sorted_entries(*pool_, entries)) {
      bulk_load(entries);
    } else {
      std::vector<Entry> sorted(entries.begin(), entries.end());
      sort_entries(*pool_, sorted);
      bulk_load(sorted);
    }
  }

  [[nodiscard]] Id find(std::string_view word) const {
    if (root_ == nullptr) return kNotFound;
    const Leaf* leaf = descend(word);
    bool found = false;
    const std::uint32_t pos = leaf_lower(leaf, word, found);
    return found ? leaf->ids[pos] : kNotFound;
  }

  bool insert(Ref key, Id id) {
    const std::string_view word = pool_->view(key);
    if (root_ == nullptr) {
      Leaf* leaf = new_leaf();
      leaf->keys[0] = key;
      leaf->ids[0] = id;
      leaf->count = 1;
      root_ = leaf;
      rightmost_ = leaf;
      height_ = 1;
      size_ = 1;
      return true;
    }

    // 꼬리 빠른 경로: 지금의 최대 키보다 크고 맨 오른쪽 리프에 자리가 있으면 끝에 붙인다.
    // 길 안내 키는 "오른쪽 부분 트리의 모든 키 이상"이기만 하면 되므로 고칠 것이 없다.
    {
      Leaf* r = rightmost_;
      const int c = compare(pool_->view(r->keys[r->count - 1]), word);
      if (c == 0) return false;
      if (c < 0 && r->count < kMax) {
        r->keys[r->count] = key;
        r->ids[r->count] = id;
        ++r->count;
        ++size_;
        return true;
      }
    }

    Path path;
    Leaf* leaf = descend(word, path);
    bool found = false;
    const std::uint32_t pos = leaf_lower(leaf, word, found);
    if (found) return false;
    ++size_;

    if (leaf->count < kMax) {
      for (std::uint32_t i = leaf->count; i > pos; --i) {
        leaf->keys[i] = leaf->keys[i - 1];
        leaf->ids[i] = leaf->ids[i - 1];
      }
      leaf->keys[pos] = key;
      leaf->ids[pos] = id;
      ++leaf->count;
      return true;
    }

    // 리프 분할: MaxKeys + 1개를 왼쪽 ceil, 오른쪽 floor로 나눈다.
    Ref sep;
    Node* new_child = nullptr;
    {
      Ref tk[MaxKeys + 1];
      Id ti[MaxKeys + 1];
      for (std::uint32_t i = 0; i < pos; ++i) {
        tk[i] = leaf->keys[i];
        ti[i] = leaf->ids[i];
      }
      tk[pos] = key;
      ti[pos] = id;
      for (std::uint32_t i = pos; i < kMax; ++i) {
        tk[i + 1] = leaf->keys[i];
        ti[i + 1] = leaf->ids[i];
      }
      const std::uint32_t left_n = (kMax + 2) / 2;
      const std::uint32_t right_n = kMax + 1 - left_n;
      Leaf* right = new_leaf();
      for (std::uint32_t i = 0; i < left_n; ++i) {
        leaf->keys[i] = tk[i];
        leaf->ids[i] = ti[i];
      }
      for (std::uint32_t i = 0; i < right_n; ++i) {
        right->keys[i] = tk[left_n + i];
        right->ids[i] = ti[left_n + i];
      }
      leaf->count = left_n;
      right->count = right_n;
      right->next = leaf->next;
      leaf->next = right;
      if (rightmost_ == leaf) rightmost_ = right;
      sep = right->keys[0];
      new_child = right;
    }

    // 가르는 키와 새 노드를 부모에 넣는다. 부모가 꽉 차 있으면 부모도 나누고 위로 올라간다.
    for (std::size_t level = height_ - 1; level-- > 0;) {
      Internal* p = path.node[level];
      const std::uint32_t i = path.idx[level];
      if (p->count < kMax) {
        for (std::uint32_t k = p->count; k > i; --k) {
          p->keys[k] = p->keys[k - 1];
          p->children[k + 1] = p->children[k];
        }
        p->keys[i] = sep;
        p->children[i + 1] = new_child;
        ++p->count;
        return true;
      }

      // 내부 노드 분할: 키 MaxKeys + 1개 중 가운데 하나는 위로 올라간다.
      Ref tk[MaxKeys + 1];
      Node* tc[MaxKeys + 2];
      for (std::uint32_t k = 0; k < i; ++k) tk[k] = p->keys[k];
      tk[i] = sep;
      for (std::uint32_t k = i; k < kMax; ++k) tk[k + 1] = p->keys[k];
      for (std::uint32_t k = 0; k <= i; ++k) tc[k] = p->children[k];
      tc[i + 1] = new_child;
      for (std::uint32_t k = i + 1; k <= kMax; ++k) tc[k + 1] = p->children[k];

      const std::uint32_t left_n = (kMax + 1) / 2;  // ceil(MaxKeys / 2)
      const std::uint32_t right_n = kMax - left_n;  // floor(MaxKeys / 2)
      Internal* right = new_internal();
      for (std::uint32_t k = 0; k < left_n; ++k) p->keys[k] = tk[k];
      for (std::uint32_t k = 0; k <= left_n; ++k) p->children[k] = tc[k];
      for (std::uint32_t k = 0; k < right_n; ++k) right->keys[k] = tk[left_n + 1 + k];
      for (std::uint32_t k = 0; k <= right_n; ++k) right->children[k] = tc[left_n + 1 + k];
      p->count = left_n;
      right->count = right_n;
      sep = tk[left_n];
      new_child = right;
    }

    // 루트까지 나뉘었다. 새 루트를 만든다.
    Internal* new_root = new_internal();
    new_root->keys[0] = sep;
    new_root->children[0] = root_;
    new_root->children[1] = new_child;
    new_root->count = 1;
    root_ = new_root;
    ++height_;
    assert(height_ <= kMaxDepth);
    return true;
  }

  bool erase(std::string_view word) {
    if (root_ == nullptr) return false;
    Path path;
    Leaf* leaf = descend(word, path);
    bool found = false;
    const std::uint32_t pos = leaf_lower(leaf, word, found);
    if (!found) return false;

    for (std::uint32_t i = pos + 1; i < leaf->count; ++i) {
      leaf->keys[i - 1] = leaf->keys[i];
      leaf->ids[i - 1] = leaf->ids[i];
    }
    --leaf->count;
    --size_;

    if (height_ == 1) {
      // 리프가 루트다. 비면 트리를 비운다.
      if (leaf->count == 0) {
        free_leaf(leaf);
        root_ = nullptr;
        rightmost_ = nullptr;
        height_ = 0;
      }
      return true;
    }
    if (leaf->count >= kLeafMin) return true;

    // 리프가 절반에 못 미친다. 형제에게서 빌리거나, 안 되면 합친다.
    Internal* p = path.node[height_ - 2];
    {
      const std::uint32_t i = path.idx[height_ - 2];
      Leaf* left = i > 0 ? static_cast<Leaf*>(p->children[i - 1]) : nullptr;
      Leaf* right = i < p->count ? static_cast<Leaf*>(p->children[i + 1]) : nullptr;
      if (left != nullptr && left->count > kLeafMin) {
        for (std::uint32_t k = leaf->count; k > 0; --k) {
          leaf->keys[k] = leaf->keys[k - 1];
          leaf->ids[k] = leaf->ids[k - 1];
        }
        leaf->keys[0] = left->keys[left->count - 1];
        leaf->ids[0] = left->ids[left->count - 1];
        ++leaf->count;
        --left->count;
        p->keys[i - 1] = leaf->keys[0];
        return true;
      }
      if (right != nullptr && right->count > kLeafMin) {
        leaf->keys[leaf->count] = right->keys[0];
        leaf->ids[leaf->count] = right->ids[0];
        ++leaf->count;
        for (std::uint32_t k = 1; k < right->count; ++k) {
          right->keys[k - 1] = right->keys[k];
          right->ids[k - 1] = right->ids[k];
        }
        --right->count;
        p->keys[i] = right->keys[0];
        return true;
      }
      if (left != nullptr) {
        merge_leaves(left, leaf);
        remove_from_internal(p, i - 1);
      } else {
        merge_leaves(leaf, right);
        remove_from_internal(p, i);
      }
    }

    // 합치면서 부모의 키가 하나 줄었다. 부모가 모자라면 같은 일을 위로 되풀이한다.
    Internal* node = p;
    for (std::size_t level = height_ - 2;; --level) {
      if (level == 0) {
        // node가 루트다. 자식이 하나만 남았으면 루트를 없애고 높이를 줄인다.
        if (node->count == 0) {
          root_ = node->children[0];
          free_internal(node);
          --height_;
        }
        break;
      }
      if (node->count >= kInternalMin) break;

      Internal* pp = path.node[level - 1];
      const std::uint32_t j = path.idx[level - 1];
      Internal* left = j > 0 ? static_cast<Internal*>(pp->children[j - 1]) : nullptr;
      Internal* right = j < pp->count ? static_cast<Internal*>(pp->children[j + 1]) : nullptr;
      if (left != nullptr && left->count > kInternalMin) {
        // 왼쪽 형제의 마지막 자식을 부모의 키를 거쳐 돌려 받는다.
        node->children[node->count + 1] = node->children[node->count];
        for (std::uint32_t k = node->count; k > 0; --k) {
          node->keys[k] = node->keys[k - 1];
          node->children[k] = node->children[k - 1];
        }
        node->keys[0] = pp->keys[j - 1];
        node->children[0] = left->children[left->count];
        pp->keys[j - 1] = left->keys[left->count - 1];
        --left->count;
        ++node->count;
        break;
      }
      if (right != nullptr && right->count > kInternalMin) {
        node->keys[node->count] = pp->keys[j];
        node->children[node->count + 1] = right->children[0];
        ++node->count;
        pp->keys[j] = right->keys[0];
        for (std::uint32_t k = 1; k < right->count; ++k) right->keys[k - 1] = right->keys[k];
        for (std::uint32_t k = 1; k <= right->count; ++k) {
          right->children[k - 1] = right->children[k];
        }
        --right->count;
        break;
      }
      if (left != nullptr) {
        merge_internals(left, pp->keys[j - 1], node);
        remove_from_internal(pp, j - 1);
      } else {
        merge_internals(node, pp->keys[j], right);
        remove_from_internal(pp, j);
      }
      node = pp;
    }
    return true;
  }

  [[nodiscard]] std::size_t size() const { return size_; }

  // memory_bytes는 지금 살아 있는 모든 노드의 바이트 수, node_count는 노드 수다.
  [[nodiscard]] Stats stats() const {
    return Stats{leaf_count_ * sizeof(Leaf) + internal_count_ * sizeof(Internal),
                 leaf_count_ + internal_count_};
  }

  // 루트에서 리프까지의 노드 수. 빈 트리는 0, 리프 하나뿐이면 1.
  [[nodiscard]] std::size_t height() const { return height_; }

  // 측정과 테스트를 위한 세부 수치.
  [[nodiscard]] std::size_t leaf_count() const { return leaf_count_; }
  [[nodiscard]] std::size_t internal_count() const { return internal_count_; }
  [[nodiscard]] static constexpr std::size_t leaf_bytes() { return sizeof(Leaf); }
  [[nodiscard]] static constexpr std::size_t internal_bytes() { return sizeof(Internal); }
  [[nodiscard]] static constexpr std::size_t max_keys() { return MaxKeys; }
  [[nodiscard]] static constexpr std::size_t min_leaf_keys() { return kLeafMin; }
  [[nodiscard]] static constexpr std::size_t min_internal_keys() { return kInternalMin; }

  // word 이상인 첫 원소. 리프 연결을 따라 다음으로 간다.
  [[nodiscard]] Cursor lower_bound(std::string_view word) const {
    if (root_ == nullptr) return Cursor{};
    const Leaf* leaf = descend(word);
    bool found = false;
    const std::uint32_t pos = leaf_lower(leaf, word, found);
    // 이 리프의 모든 키가 word보다 작으면 답은 다음 리프의 첫 원소다.
    if (pos == leaf->count) return Cursor{leaf->next, 0};
    return Cursor{leaf, pos};
  }

  // 불변식을 전수 확인한다. 어긴 것이 있으면 이유를 stderr에 적고 false를 돌려준다.
  //   B1  모든 리프의 깊이가 같다 (height()와도 같다)
  //   B2  루트를 뺀 모든 노드가 절반 이상 차 있다. 루트는 키 1개 이상
  //   B3  맨 왼쪽 리프부터 연결을 따라가면 키가 엄격히 커지고, 원소 수가 size()와 같다
  //   길 안내 키: children[i]의 모든 키 < keys[i] <= children[i + 1]의 모든 키
  //   리프 연결의 순서가 트리를 왼쪽부터 순회한 순서와 같다
  //   기억해 둔 맨 오른쪽 리프가 실제 맨 오른쪽 리프다
  //   노드 수 계수가 실제 노드 수와 같다
  // 키 비교에 wix::compare를 쓰므로 비교 횟수 빌드에서는 계수기가 올라간다.
  [[nodiscard]] bool check_invariants() const {
    if (root_ == nullptr) {
      if (size_ != 0) return fail("빈 트리인데 size가 0이 아니다");
      if (height_ != 0) return fail("빈 트리인데 height가 0이 아니다");
      if (rightmost_ != nullptr) return fail("빈 트리인데 맨 오른쪽 리프가 남아 있다");
      if (leaf_count_ != 0 || internal_count_ != 0) return fail("빈 트리인데 노드 수가 남았다");
      return true;
    }
    if (height_ == 0) return fail("루트가 있는데 height가 0이다");

    std::vector<const Leaf*> leaves;
    std::size_t internals = 0;
    if (!check_node(root_, 1, nullptr, nullptr, leaves, internals)) return false;
    if (leaves.size() != leaf_count_) return fail("리프 수 계수가 실제와 다르다");
    if (internals != internal_count_) return fail("내부 노드 수 계수가 실제와 다르다");

    // 리프 연결이 순회 순서와 같은가.
    for (std::size_t i = 0; i + 1 < leaves.size(); ++i) {
      if (leaves[i]->next != leaves[i + 1]) return fail("리프 연결이 순회 순서와 다르다");
    }
    if (leaves.back()->next != nullptr) return fail("마지막 리프의 next가 비어 있지 않다");
    if (rightmost_ != leaves.back()) return fail("기억해 둔 맨 오른쪽 리프가 틀렸다");

    // 맨 왼쪽 리프부터 연결만 따라가며 순서와 개수를 본다.
    // 리프 안의 순서는 check_node가 이미 봤으므로 여기서는 리프 사이의 경계만 비교한다.
    std::size_t total = 0;
    const Leaf* prev = nullptr;
    for (const Leaf* leaf = leaves.front(); leaf != nullptr; leaf = leaf->next) {
      if (prev != nullptr &&
          compare(pool_->view(prev->keys[prev->count - 1]), pool_->view(leaf->keys[0])) >= 0) {
        return fail("리프 연결을 따라간 키가 엄격한 오름차순이 아니다");
      }
      prev = leaf;
      total += leaf->count;
      if (total > size_) return fail("리프 연결의 원소 수가 size보다 많다");
    }
    if (total != size_) return fail("리프 연결의 원소 수가 size와 다르다");
    return true;
  }

 private:
  // --- 노드 안 탐색 ---------------------------------------------------------

  // keys[0..n) 중 word 이하인 키의 수. 내부 노드에서 내려갈 자식 번호다.
  [[nodiscard]] std::uint32_t route(const Internal* node, std::string_view word) const {
    const std::uint32_t n = node->count;
    if constexpr (LinearSearch) {
      std::uint32_t i = 0;
      while (i < n && compare(pool_->view(node->keys[i]), word) <= 0) ++i;
      return i;
    } else {
      std::uint32_t lo = 0;
      std::uint32_t hi = n;
      while (lo < hi) {
        const std::uint32_t mid = lo + (hi - lo) / 2;
        const int c = compare(pool_->view(node->keys[mid]), word);
        if (c == 0) return mid + 1;  // 한 노드 안의 키는 서로 다르다
        if (c < 0) {
          lo = mid + 1;
        } else {
          hi = mid;
        }
      }
      return lo;
    }
  }

  // 리프에서 word 이상인 첫 키의 위치. 같은 키가 있으면 found가 true가 된다.
  [[nodiscard]] std::uint32_t leaf_lower(const Leaf* leaf, std::string_view word,
                                         bool& found) const {
    const std::uint32_t n = leaf->count;
    if constexpr (LinearSearch) {
      for (std::uint32_t i = 0; i < n; ++i) {
        const int c = compare(pool_->view(leaf->keys[i]), word);
        if (c >= 0) {
          found = c == 0;
          return i;
        }
      }
      return n;
    } else {
      std::uint32_t lo = 0;
      std::uint32_t hi = n;
      while (lo < hi) {
        const std::uint32_t mid = lo + (hi - lo) / 2;
        const int c = compare(pool_->view(leaf->keys[mid]), word);
        if (c == 0) {
          found = true;
          return mid;
        }
        if (c < 0) {
          lo = mid + 1;
        } else {
          hi = mid;
        }
      }
      return lo;
    }
  }

  // 루트에서 word가 있을 리프까지 내려간다. 루트가 있어야 한다.
  [[nodiscard]] const Leaf* descend(std::string_view word) const {
    const Node* node = root_;
    for (std::size_t level = 1; level < height_; ++level) {
      const Internal* in = static_cast<const Internal*>(node);
      node = in->children[route(in, word)];
    }
    return static_cast<const Leaf*>(node);
  }

  // 위와 같되 지나온 길을 path에 적는다.
  [[nodiscard]] Leaf* descend(std::string_view word, Path& path) {
    Node* node = root_;
    for (std::size_t level = 0; level + 1 < height_; ++level) {
      Internal* in = static_cast<Internal*>(node);
      const std::uint32_t i = route(in, word);
      path.node[level] = in;
      path.idx[level] = i;
      node = in->children[i];
    }
    return static_cast<Leaf*>(node);
  }

  // --- 삭제 보조 -------------------------------------------------------------

  // right의 내용을 left 뒤에 붙이고 right를 없앤다. 둘은 이웃한 리프다.
  void merge_leaves(Leaf* left, Leaf* right) {
    for (std::uint32_t k = 0; k < right->count; ++k) {
      left->keys[left->count + k] = right->keys[k];
      left->ids[left->count + k] = right->ids[k];
    }
    left->count += right->count;
    left->next = right->next;
    if (rightmost_ == right) rightmost_ = left;
    free_leaf(right);
  }

  // left, 부모에서 내려온 키 sep, right를 left 하나로 합치고 right를 없앤다.
  void merge_internals(Internal* left, Ref sep, Internal* right) {
    const std::uint32_t base = left->count + 1;
    left->keys[left->count] = sep;
    for (std::uint32_t k = 0; k < right->count; ++k) left->keys[base + k] = right->keys[k];
    for (std::uint32_t k = 0; k <= right->count; ++k) {
      left->children[base + k] = right->children[k];
    }
    left->count = base + right->count;
    free_internal(right);
  }

  // 내부 노드에서 keys[k]와 children[k + 1]을 뺀다.
  static void remove_from_internal(Internal* node, std::uint32_t k) {
    for (std::uint32_t i = k + 1; i < node->count; ++i) {
      node->keys[i - 1] = node->keys[i];
      node->children[i] = node->children[i + 1];
    }
    --node->count;
  }

  // --- 일괄 적재 -------------------------------------------------------------

  // 남은 remaining개를 한 노드에 cap개까지 담을 때 다음 노드에 넣을 개수.
  // 꽉 채우되, 그러면 마지막 노드가 min보다 작아질 때는 남은 것을 둘로 반씩 나눈다.
  [[nodiscard]] static std::size_t next_group(std::size_t remaining, std::size_t cap,
                                              std::size_t min) {
    if (remaining <= cap) return remaining;
    if (remaining - cap >= min) return cap;
    return (remaining + 1) / 2;
  }

  // sorted는 키 순으로 정렬되어 있고 비어 있지 않다. 트리는 비어 있어야 한다.
  void bulk_load(std::span<const Entry> sorted) {
    struct Item {
      Node* node;
      Ref min_key;  // 이 노드 아래에 있는 가장 작은 키
    };
    std::vector<Item> level;
    level.reserve(sorted.size() / kMax + 1);

    Leaf* prev = nullptr;
    for (std::size_t at = 0; at < sorted.size();) {
      const std::size_t n = next_group(sorted.size() - at, kMax, kLeafMin);
      Leaf* leaf = new_leaf();
      for (std::size_t k = 0; k < n; ++k) {
        leaf->keys[k] = sorted[at + k].key;
        leaf->ids[k] = sorted[at + k].id;
      }
      leaf->count = static_cast<std::uint32_t>(n);
      if (prev != nullptr) prev->next = leaf;
      prev = leaf;
      level.push_back(Item{leaf, leaf->keys[0]});
      at += n;
    }
    rightmost_ = prev;
    height_ = 1;

    std::vector<Item> upper;
    while (level.size() > 1) {
      upper.clear();
      for (std::size_t at = 0; at < level.size();) {
        // 자식 수 기준: 최대 MaxKeys + 1, 최소 floor(MaxKeys / 2) + 1.
        const std::size_t n = next_group(level.size() - at, kMax + 1, kInternalMin + 1);
        Internal* in = new_internal();
        in->children[0] = level[at].node;
        for (std::size_t k = 1; k < n; ++k) {
          in->keys[k - 1] = level[at + k].min_key;
          in->children[k] = level[at + k].node;
        }
        in->count = static_cast<std::uint32_t>(n - 1);
        upper.push_back(Item{in, level[at].min_key});
        at += n;
      }
      level.swap(upper);
      ++height_;
    }
    assert(height_ <= kMaxDepth);
    root_ = level[0].node;
    size_ = sorted.size();
  }

  // --- 할당과 해제 -----------------------------------------------------------

  [[nodiscard]] Leaf* new_leaf() {
    ++leaf_count_;
    return new Leaf;
  }
  [[nodiscard]] Internal* new_internal() {
    ++internal_count_;
    return new Internal;
  }
  void free_leaf(Leaf* leaf) {
    --leaf_count_;
    delete leaf;
  }
  void free_internal(Internal* node) {
    --internal_count_;
    delete node;
  }

  // node 아래를 전부 해제한다. depth는 node의 깊이(루트가 1)다.
  void free_subtree(Node* node, std::size_t depth) {
    if (depth == height_) {
      free_leaf(static_cast<Leaf*>(node));
      return;
    }
    Internal* in = static_cast<Internal*>(node);
    for (std::uint32_t i = 0; i <= in->count; ++i) free_subtree(in->children[i], depth + 1);
    free_internal(in);
  }

  void clear() {
    if (root_ != nullptr) free_subtree(root_, 1);
    root_ = nullptr;
    rightmost_ = nullptr;
    height_ = 0;
    size_ = 0;
  }

  // --- 불변식 검사 보조 ------------------------------------------------------

  static bool fail(const char* why) {
    std::fprintf(stderr, "BPlusTree<%zu> 불변식 위반: %s\n", MaxKeys, why);
    return false;
  }

  // node 아래를 확인한다. 이 부분 트리의 모든 키는 lo 이상, hi 미만이어야 한다
  // (nullptr이면 그쪽 제한이 없다). 만난 리프를 왼쪽부터 leaves에 모은다.
  bool check_node(const Node* node, std::size_t depth, const Ref* lo, const Ref* hi,
                  std::vector<const Leaf*>& leaves, std::size_t& internals) const {
    if (node == nullptr) return fail("자식 포인터가 비어 있다");
    const bool is_root = depth == 1;
    const bool is_leaf = depth == height_;
    if (node->count > kMax) return fail("노드의 키 수가 MaxKeys를 넘는다");

    const Ref* keys = is_leaf ? static_cast<const Leaf*>(node)->keys
                              : static_cast<const Internal*>(node)->keys;
    if (is_root) {
      if (node->count < 1) return fail("루트의 키가 하나도 없다");
    } else if (is_leaf) {
      if (node->count < kLeafMin) return fail("리프가 절반에 못 미친다");
    } else {
      if (node->count < kInternalMin) return fail("내부 노드가 절반에 못 미친다");
    }

    for (std::uint32_t i = 1; i < node->count; ++i) {
      if (compare(pool_->view(keys[i - 1]), pool_->view(keys[i])) >= 0) {
        return fail("노드 안의 키가 엄격한 오름차순이 아니다");
      }
    }
    if (lo != nullptr && compare(pool_->view(keys[0]), pool_->view(*lo)) < 0) {
      return fail("키가 왼쪽 길 안내 키보다 작다");
    }
    if (hi != nullptr && compare(pool_->view(keys[node->count - 1]), pool_->view(*hi)) >= 0) {
      return fail("키가 오른쪽 길 안내 키 이상이다");
    }

    if (is_leaf) {
      leaves.push_back(static_cast<const Leaf*>(node));
      return true;
    }
    ++internals;
    const Internal* in = static_cast<const Internal*>(node);
    for (std::uint32_t i = 0; i <= in->count; ++i) {
      const Ref* child_lo = i == 0 ? lo : &in->keys[i - 1];
      const Ref* child_hi = i == in->count ? hi : &in->keys[i];
      if (!check_node(in->children[i], depth + 1, child_lo, child_hi, leaves, internals)) {
        return false;
      }
    }
    return true;
  }

  const StringPool* pool_;
  Node* root_ = nullptr;
  Leaf* rightmost_ = nullptr;  // 맨 오른쪽 리프. 꼬리 빠른 경로용
  std::size_t height_ = 0;
  std::size_t size_ = 0;
  std::size_t leaf_count_ = 0;
  std::size_t internal_count_ = 0;
};

static_assert(OrderedDictionary<BPlusTree<>>);
static_assert(HasInvariantCheck<BPlusTree<>>);
static_assert(OrderedDictionary<BPlusTree<2>>);
static_assert(HasInvariantCheck<BPlusTree<2>>);
static_assert(OrderedDictionary<BPlusTree<5, true>>);
static_assert(HasInvariantCheck<BPlusTree<128, true>>);

}  // namespace wix
