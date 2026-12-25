// 인덱스 리스트: 정렬된 이중 연결 리스트 위에, 일정한 간격마다 노드를 가리키는
// 포인터 배열(idx)을 얹은 구조.
// 설계: architect.md 4.1절. 요구사항: prd/05-requirements.md의 L1~L6. 결정: D18~D21.
//
// 핵심 불변식 (L1)
//   idx[j]는 항상 j·g번째 노드(0부터 셈, 키 순)를 가리키고, idx의 길이는 ⌈n/g⌉이다.
//
// 위치 숫자는 어디에도 저장하지 않는다. 대신 포인터를 한 칸씩 옮긴다 (D18).
//   삽입: 새 노드가 k번째 자리에 들어가면, 연결한 뒤에 j·g ≥ k인 idx[j]를 전부
//         prev로 한 칸 옮긴다. 새 끝 위치(n-1)가 g의 배수면 꼬리를 idx에 추가한다.
//   삭제: k번째 노드를 지우면, 끊기 전에 j·g ≥ k인 idx[j]를 전부 next로 한 칸 옮긴다.
//         마지막 idx가 더미 노드가 되면 뺀다.
//
// "j·g ≥ k인 첫 j"는 위치를 세지 않고도 안다. 탐색이 끝났을 때 어느 구간에서
// 멈췄는지가 곧 그 값이다 (아래 locate 참고).
//
// 노드 포인터만으로 하는 O(1) 삽입·삭제는 지원하지 않는다 (D20).
#pragma once

#include <bit>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string_view>
#include <vector>

#include "wix/core.hpp"
#include "wix/dictionary.hpp"

namespace wix {

// 간격 정책: "원소 수 n → 이상적인 간격"을 정하는 값 (L5, D19).
// 실제 간격 g는 항상 2의 거듭제곱이다.
//
//   sqrt()       이상적인 간격 = √n. 최솟값 8. 기본 정책이다.
//   log_count()  인덱스가 log₂n개쯤 되도록, 이상적인 간격 = n / log₂n. 최솟값 8.
//   fixed(v)     항상 v에 가장 가까운 2의 거듭제곱 (최솟값 1). 재구축하지 않는다.
//
// 재구축 규칙 (출렁임을 막는 여유 구간)
//   t = max(최솟값, 이상적인 간격(n))이라 하자.
//   - 재구축 직후의 g는 t에 가장 가까운 2의 거듭제곱이다 (로그 눈금에서 가깝다는 뜻.
//     g/√2 ≤ t < g·√2).
//   - g > 2t 이거나 g < t/2 일 때만 재구축한다.
//   √n 정책에서는 "g² > 4n 이거나 g² < n/4"와 같다 (최솟값 8에 걸린 경우는 제외).
//   재구축 직후에는 g와 t의 비가 √2 안쪽이고 2배까지 벌어져야 다시 재구축하므로,
//   그 사이에 n이 일정 비율 이상 바뀌어야 한다. 그래서 재구축 비용 O(n)은 연산당
//   상각 O(1)이다. n이 작으면 t가 최솟값에 묶여 있어서 재구축이 일어나지 않는다.
class GapPolicy {
 public:
  enum class Kind { kSqrt, kLogCount, kFixed };

  [[nodiscard]] static GapPolicy sqrt() { return GapPolicy(Kind::kSqrt, 0); }
  [[nodiscard]] static GapPolicy log_count() { return GapPolicy(Kind::kLogCount, 0); }
  [[nodiscard]] static GapPolicy fixed(std::size_t gap) {
    return GapPolicy(Kind::kFixed, nearest_pow2(gap));
  }

  [[nodiscard]] Kind kind() const { return kind_; }

  [[nodiscard]] const char* name() const {
    switch (kind_) {
      case Kind::kSqrt: return "sqrt";
      case Kind::kLogCount: return "log_count";
      case Kind::kFixed: return "fixed";
    }
    return "?";
  }

  // 이 정책에서 간격이 가질 수 있는 가장 작은 값.
  [[nodiscard]] std::size_t min_gap() const { return kind_ == Kind::kFixed ? fixed_ : kMinGap; }

  // 최솟값으로 자르기 전의 이상적인 간격.
  [[nodiscard]] double ideal(std::size_t n) const {
    switch (kind_) {
      case Kind::kSqrt:
        return std::sqrt(static_cast<double>(n));
      case Kind::kLogCount:
        return n < 2 ? 0.0 : static_cast<double>(n) / std::log2(static_cast<double>(n));
      case Kind::kFixed:
        return static_cast<double>(fixed_);
    }
    return 0.0;
  }

  // 재구축할 때 고르는 간격: t에 가장 가까운 2의 거듭제곱.
  [[nodiscard]] std::size_t choose(std::size_t n) const {
    switch (kind_) {
      case Kind::kFixed:
        return fixed_;
      case Kind::kSqrt: {
        // g/√2 ≤ √n < g·√2  ⟺  g² ≤ 2n < 4g². 정수로만 계산한다.
        std::size_t g = kMinGap;
        while (4 * g * g <= 2 * n) g *= 2;
        return g;
      }
      case Kind::kLogCount: {
        const double t = target(n);
        const auto k = static_cast<unsigned>(std::floor(std::log2(t) + 0.5));
        const std::size_t g = std::size_t{1} << k;
        return g < kMinGap ? kMinGap : g;
      }
    }
    return kMinGap;
  }

  // 지금 간격 g가 여유 구간을 벗어났는가. 참이면 재구축해야 한다.
  [[nodiscard]] bool out_of_band(std::size_t n, std::size_t g) const {
    switch (kind_) {
      case Kind::kFixed:
        return false;
      case Kind::kSqrt:
        // g > 2·max(8, √n)  ⟺  g > 16 그리고 g² > 4n
        // g < max(8, √n)/2  ⟺  g² < n/4   (g ≥ 8이므로 g < 4인 경우는 없다)
        return (g > 2 * kMinGap && g * g > 4 * n) || 4 * g * g < n;
      case Kind::kLogCount: {
        const double t = target(n);
        const double gd = static_cast<double>(g);
        return gd > 2.0 * t || gd < t / 2.0;
      }
    }
    return false;
  }

 private:
  static constexpr std::size_t kMinGap = 8;

  GapPolicy(Kind kind, std::size_t fixed) : kind_(kind), fixed_(fixed) {}

  // 최솟값으로 자른 이상적인 간격.
  [[nodiscard]] double target(std::size_t n) const {
    const double t = ideal(n);
    const double lo = static_cast<double>(min_gap());
    return t < lo ? lo : t;
  }

  // v에 가장 가까운 2의 거듭제곱. 딱 가운데면 큰 쪽. 0은 1로 본다.
  [[nodiscard]] static std::size_t nearest_pow2(std::size_t v) {
    if (v <= 1) return 1;
    const std::size_t lo = std::bit_floor(v);
    const std::size_t hi = lo * 2;
    return (v - lo) < (hi - v) ? lo : hi;
  }

  Kind kind_;
  std::size_t fixed_;  // kFixed일 때만 쓴다. 이미 2의 거듭제곱이다.
};

class IndexedList {
  struct Node {
    Node* prev = nullptr;
    Node* next = nullptr;
    Ref key;
    Id id = kNotFound;
  };

 public:
  class Cursor {
   public:
    Cursor(const Node* p, const Node* end) : p_(p), end_(end) {}
    [[nodiscard]] bool valid() const { return p_ != end_; }
    [[nodiscard]] Ref key() const { return p_->key; }
    [[nodiscard]] Id id() const { return p_->id; }
    void next() { p_ = p_->next; }
    // 원소가 놓인 노드의 주소. 삽입·삭제가 일어나도 다른 원소의 주소는 그대로다 (L6).
    [[nodiscard]] const void* address() const { return p_; }

   private:
    const Node* p_;
    const Node* end_;
  };

  explicit IndexedList(const StringPool& pool, GapPolicy policy = GapPolicy::sqrt())
      : pool_(&pool), policy_(policy), head_(new Node), gap_(policy.choose(0)) {
    head_->prev = head_;
    head_->next = head_;
  }

  IndexedList(const IndexedList&) = delete;
  IndexedList& operator=(const IndexedList&) = delete;

  ~IndexedList() {
    free_nodes();
    delete head_;
  }

  // 기존 내용을 버리고 다시 채운다. 정렬된 입력이면 O(n)이다.
  void build(std::span<const Entry> entries) {
    free_nodes();

    std::vector<Entry> sorted;
    if (!is_sorted_entries(*pool_, entries)) {
      sorted.assign(entries.begin(), entries.end());
      sort_entries(*pool_, sorted);
      entries = sorted;
    }

    const std::size_t n = entries.size();
    gap_ = policy_.choose(n);
    const std::size_t mask = gap_ - 1;
    std::vector<Node*> idx;
    idx.reserve((n + gap_ - 1) / gap_);

    // 노드를 순서대로 잇고, g칸마다 idx에 넣는다. 한 번만 훑는다.
    Node* tail = head_;
    for (std::size_t i = 0; i < n; ++i) {
      Node* node = new Node{tail, head_, entries[i].key, entries[i].id};
      tail->next = node;
      head_->prev = node;
      tail = node;
      if ((i & mask) == 0) idx.push_back(node);
    }
    idx_.swap(idx);
    n_ = n;
  }

  // idx에서 이분 탐색으로 구간을 찾고, 그 구간 하나만 걷는다 (L3).
  [[nodiscard]] Id find(std::string_view word) const {
    const Located loc = locate(word);
    return loc.exact ? loc.node->id : kNotFound;
  }

  bool insert(Ref key, Id id) {
    const std::string_view word = pool_->view(key);
    Node* after = head_;               // 새 노드는 이 노드 바로 뒤에 들어간다.
    std::size_t from = idx_.size();    // j ≥ from인 idx[j]를 한 칸씩 옮긴다.

    if (n_ != 0) {
      Node* const tail = head_->prev;
      const int c = compare(word, pool_->view(tail->key));
      if (c == 0) return false;
      if (c > 0) {
        // 꼬리 빠른 경로: 마지막 원소보다 크면 바로 붙인다. 옮길 idx가 없다.
        after = tail;
      } else {
        // 꼬리에서 앞으로 g칸까지 걸어 본다. cur는 "키가 word보다 크다"가 확인된 노드다.
        // cur를 지나칠 때 그것이 idx가 가리키는 노드면 from을 하나 줄인다.
        // 이렇게 하면 위치를 세지 않고도 옮길 범위를 안다.
        Node* cur = tail;
        bool found = false;
        for (std::size_t step = 0; step < gap_; ++step) {
          if (from > 0 && idx_[from - 1] == cur) --from;
          cur = cur->prev;
          if (cur == head_) {
            found = true;  // 맨 앞에 넣는다.
            break;
          }
          const int cc = compare(word, pool_->view(cur->key));
          if (cc == 0) return false;
          if (cc > 0) {
            found = true;
            break;
          }
        }
        if (found) {
          after = cur;
        } else {
          // g칸 안에서 못 찾았다. 이분 탐색으로 바꾼다.
          const Located loc = locate(word);
          if (loc.exact) return false;
          after = loc.node->prev;
          from = loc.shift_from;
        }
      }
    }

    // 연결한다.
    Node* node = new Node{after, after->next, key, id};
    after->next->prev = node;
    after->next = node;
    ++n_;

    // 삽입 위치 이후의 idx를 prev로 한 칸씩. 새 노드 자리가 딱 j·g면 idx[j]가
    // 원래 가리키던 노드의 prev가 새 노드이므로 같은 규칙으로 처리된다.
    for (std::size_t j = from; j < idx_.size(); ++j) idx_[j] = idx_[j]->prev;

    // 새 끝 위치가 g의 배수면 꼬리를 추가한다.
    if (((n_ - 1) & (gap_ - 1)) == 0) idx_.push_back(head_->prev);

    maybe_rebuild();
    return true;
  }

  bool erase(std::string_view word) {
    const Located loc = locate(word);
    if (!loc.exact) return false;
    Node* const node = loc.node;

    // 끊기 전에, 삭제 위치 이후의 idx를 next로 한 칸씩. 지우는 노드를 가리키던
    // idx[j]도 같은 규칙으로 다음 노드로 넘어간다.
    for (std::size_t j = loc.shift_from; j < idx_.size(); ++j) idx_[j] = idx_[j]->next;
    if (!idx_.empty() && idx_.back() == head_) idx_.pop_back();

    node->prev->next = node->next;
    node->next->prev = node->prev;
    delete node;
    --n_;

    maybe_rebuild();
    return true;
  }

  [[nodiscard]] Cursor lower_bound(std::string_view word) const {
    return Cursor(locate(word).node, head_);
  }

  [[nodiscard]] std::size_t size() const { return n_; }

  // 노드(더미 포함)와 idx 배열이 쓰는 바이트.
  [[nodiscard]] Stats stats() const {
    return Stats{(n_ + 1) * sizeof(Node) + idx_.capacity() * sizeof(Node*), n_};
  }

  [[nodiscard]] std::size_t gap() const { return gap_; }
  [[nodiscard]] std::size_t index_size() const { return idx_.size(); }
  [[nodiscard]] const GapPolicy& policy() const { return policy_; }
  // 간격이 바뀌어 전체를 다시 훑은 횟수. build는 세지 않는다.
  [[nodiscard]] std::size_t rebuild_count() const { return rebuild_count_; }

  // 불변식을 전수 확인한다. 어기면 이유를 stderr에 적고 false를 돌려준다.
  [[nodiscard]] bool check_invariants() const {
    const auto fail = [](const char* why, std::size_t at) {
      std::fprintf(stderr, "IndexedList 불변식 위반: %s (위치 %zu)\n", why, at);
      return false;
    };

    // 간격: 2의 거듭제곱이고 정책의 여유 구간 안에 있어야 한다.
    if (gap_ == 0 || !std::has_single_bit(gap_)) return fail("간격이 2의 거듭제곱이 아니다", gap_);
    if (gap_ < policy_.min_gap()) return fail("간격이 최솟값보다 작다", gap_);
    if (policy_.kind() == GapPolicy::Kind::kFixed && gap_ != policy_.choose(n_)) {
      return fail("고정 간격이 바뀌었다", gap_);
    }
    if (policy_.out_of_band(n_, gap_)) return fail("간격이 여유 구간을 벗어났다", gap_);

    if (idx_.size() != (n_ + gap_ - 1) / gap_) return fail("idx 길이가 ceil(n/g)가 아니다", idx_.size());

    // 더미에서 출발해 한 바퀴 돈다. 양방향 연결, 개수, 순서, idx를 함께 본다.
    if (head_->next == nullptr || head_->prev == nullptr) return fail("더미의 연결이 비었다", 0);
    if (head_->next->prev != head_) return fail("next와 prev가 어긋난다", 0);
    const std::size_t mask = gap_ - 1;
    const Node* p = head_->next;
    std::size_t i = 0;
    for (; p != head_; p = p->next, ++i) {
      if (i >= n_) return fail("노드가 n개보다 많다", i);
      if (p->next == nullptr || p->next->prev != p) return fail("next와 prev가 어긋난다", i);
      if (p->prev == nullptr || p->prev->next != p) return fail("prev와 next가 어긋난다", i);
      if (i > 0 && compare(pool_->view(p->prev->key), pool_->view(p->key)) >= 0) {
        return fail("키가 순서대로가 아니다", i);
      }
      if ((i & mask) == 0 && idx_[i / gap_] != p) return fail("idx[j]가 j*g번째 노드가 아니다", i);
    }
    if (i != n_) return fail("노드가 n개보다 적다", i);
    if (head_->prev->next != head_) return fail("꼬리가 더미로 돌아오지 않는다", n_);
    return true;
  }

 private:
  // 탐색 결과.
  //   node        word 이상인 첫 노드. 없으면 더미.
  //   exact       node의 키가 word와 같은가.
  //   shift_from  node의 위치를 k라 할 때 j·g ≥ k인 첫 j. 삽입·삭제 때 여기부터
  //               idx를 옮긴다. (node가 더미면 k = n으로 보고, 값은 idx의 길이다.)
  struct Located {
    Node* node;
    bool exact;
    std::size_t shift_from;
  };

  [[nodiscard]] Located locate(std::string_view word) const {
    // 1) idx에서 "키가 word보다 큰 첫 항목" u를 이분 탐색으로 찾는다.
    //    도중에 같은 키를 만나면 바로 끝낸다.
    std::size_t lo = 0;
    std::size_t hi = idx_.size();
    while (lo < hi) {
      const std::size_t mid = lo + (hi - lo) / 2;
      const int c = compare(pool_->view(idx_[mid]->key), word);
      if (c == 0) return Located{idx_[mid], true, mid};
      if (c < 0) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    const std::size_t u = lo;

    // word가 첫 원소보다 작거나 리스트가 비었다. 맨 앞 노드(비었으면 더미)가 답이다.
    if (u == 0) return Located{head_->next, false, 0};

    // 2) 구간 u-1의 안쪽만 걷는다. idx[u-1]의 키 < word < idx[u]의 키이므로
    //    답은 (u-1)·g 초과, u·g 이하 위치에 있다. 어느 쪽이든 shift_from은 u다.
    Node* const end = u < idx_.size() ? idx_[u] : head_;
    Node* p = idx_[u - 1]->next;
    while (p != end) {
      const int c = compare(pool_->view(p->key), word);
      if (c == 0) return Located{p, true, u};
      if (c > 0) break;
      p = p->next;
    }
    return Located{p, false, u};
  }

  // 간격이 여유 구간을 벗어났으면 새 간격을 고르고 idx를 다시 채운다.
  void maybe_rebuild() {
    if (!policy_.out_of_band(n_, gap_)) return;
    gap_ = policy_.choose(n_);
    const std::size_t mask = gap_ - 1;
    std::vector<Node*> idx;
    idx.reserve((n_ + gap_ - 1) / gap_);
    std::size_t i = 0;
    for (Node* p = head_->next; p != head_; p = p->next, ++i) {
      if ((i & mask) == 0) idx.push_back(p);
    }
    idx_.swap(idx);
    ++rebuild_count_;
  }

  // 더미만 남기고 모든 노드를 지운다.
  void free_nodes() {
    Node* p = head_->next;
    while (p != head_) {
      Node* const next = p->next;
      delete p;
      p = next;
    }
    head_->prev = head_;
    head_->next = head_;
    idx_.clear();
    n_ = 0;
  }

  const StringPool* pool_;
  GapPolicy policy_;
  Node* head_;               // 더미 노드. head_->next가 첫 원소, head_->prev가 꼬리다 (D21).
  std::vector<Node*> idx_;   // idx_[j]는 j·gap_번째 노드.
  std::size_t gap_;          // 간격 g. 2의 거듭제곱.
  std::size_t n_ = 0;
  std::size_t rebuild_count_ = 0;
};

static_assert(OrderedDictionary<IndexedList>);
static_assert(HasInvariantCheck<IndexedList>);

}  // namespace wix
