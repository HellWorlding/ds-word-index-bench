// 핫/콜드 조합기. 공통 ADT를 구현한 두 구조(핫, 콜드)를 감싸서 2단 사전을 만든다.
// 조합기 자신도 공통 ADT를 구현한다. 두 구조가 모두 정렬 구조면 조합기도 정렬 구조다.
// 설계: architect.md 4.3절. 요구사항: prd/05-requirements.md의 H1~H5. 결정: D25~D27.
//
// 핫 집합
//   핫 집합은 번호(Id)의 집합이다. 번호는 구조 밖에서 부여하므로(D12) 어떤 번호가
//   핫인지는 부르는 쪽이 정한다. 보통은 "빈도순 단어 목록의 상위 k개 중 사전에 있는
//   단어의 번호"다 (H3).
//   - 생성자에 준 핫 집합은 바로 적용된다 (구조가 비어 있으므로 어긋날 것이 없다).
//   - set_hot으로 준 핫 집합은 다음 build부터 적용된다. 그 전까지 insert는 예전 집합을 따른다.
//   - 목록에 같은 번호가 여러 번 있어도 되고, 사전에 없는 번호가 있어도 된다.
//     kNotFound는 번호가 아니므로 무시한다.
//   - 저장 방식은 비트맵이다. 번호 하나에 1비트, 크기는 (가장 큰 핫 번호 + 1)비트.
//     포함 여부 확인은 배열 접근 한 번이다. 번호가 순위(0..n-1)라는 전제에 맞춘 것이라
//     아주 큰 번호를 핫으로 주면 그만큼 메모리를 쓴다.
//
// 불변식
//   I1 (H2) 모든 단어는 핫과 콜드 중 정확히 한 곳에만 있다.
//   I2      핫에 있는 항목의 번호는 모두 현재 핫 집합에 속하고, 콜드에 있는 항목의 번호는
//           모두 속하지 않는다. "현재 핫 집합"은 마지막 build 때(한 번도 build하지 않았으면
//           생성 때) 적용된 집합이다. build와 insert가 둘 다 이 집합으로 갈 곳을 정하고,
//           집합은 build 때만 바뀌므로 나중에 insert한 임의의 번호에도 성립한다.
//   보장하지 않는 것: 핫 집합의 번호가 모두 핫에 들어 있다는 것(사전에 없는 번호일 수 있다),
//   hot_size()가 핫 집합의 크기 이하라는 것(insert는 서로 다른 단어에 같은 번호를 줄 수 있다).
//
// 조회 비용
//   핫에서 찾고, 없으면 콜드에서 찾는다. 실패한 조회는 양쪽을 다 뒤진다 (D27).
//   핫이 비어 있어도 핫 조회를 건너뛰지 않는다. 줄이는 장치는 두지 않는다.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "wix/core.hpp"
#include "wix/dictionary.hpp"

namespace wix {

// 두 정렬 구조의 커서를 병합한 커서. 두 구조의 항목을 전체 키 순으로 내놓는다.
// 두 구조에 같은 키가 없다는 것(I1)을 전제로 한다.
template <DictCursor HotCursor, DictCursor ColdCursor>
class MergedCursor {
 public:
  MergedCursor(const StringPool& pool, HotCursor hot, ColdCursor cold)
      : pool_(&pool), hot_(std::move(hot)), cold_(std::move(cold)) {
    pick();
  }

  [[nodiscard]] bool valid() const { return hot_.valid() || cold_.valid(); }
  [[nodiscard]] Ref key() const { return on_hot_ ? hot_.key() : cold_.key(); }
  [[nodiscard]] Id id() const { return on_hot_ ? hot_.id() : cold_.id(); }

  void next() {
    if (on_hot_) {
      hot_.next();
    } else {
      cold_.next();
    }
    pick();
  }

  // 지금 가리키는 항목이 핫 쪽 것인가. valid()일 때만 의미가 있다.
  [[nodiscard]] bool on_hot() const { return on_hot_; }

 private:
  // 두 커서 중 키가 작은 쪽을 현재 항목으로 정한다.
  void pick() {
    if (!hot_.valid()) {
      on_hot_ = false;
    } else if (!cold_.valid()) {
      on_hot_ = true;
    } else {
      on_hot_ = compare(pool_->view(hot_.key()), pool_->view(cold_.key())) <= 0;
    }
  }

  const StringPool* pool_;
  HotCursor hot_;
  ColdCursor cold_;
  bool on_hot_ = false;
};

template <Dictionary Hot, Dictionary Cold>
class HotCold {
 public:
  // 핫 집합 없이 만든다. 모든 항목이 콜드로 간다.
  explicit HotCold(const StringPool& pool) : pool_(&pool), hot_(pool), cold_(pool) {}

  // 핫 집합을 주고 만든다. 바로 적용된다.
  HotCold(const StringPool& pool, std::span<const Id> hot_ids)
      : pool_(&pool), hot_(pool), cold_(pool) {
    fill_bits(bits_, hot_ids);
  }

  HotCold(const HotCold&) = delete;
  HotCold& operator=(const HotCold&) = delete;

  // 핫 집합을 바꾼다. 다음 build부터 적용된다. 지금 들어 있는 항목은 옮기지 않는다.
  void set_hot(std::span<const Id> hot_ids) {
    fill_bits(pending_, hot_ids);
    has_pending_ = true;
  }

  // id가 현재 핫 집합에 속하는가. set_hot으로 준 집합은 build 전까지 반영되지 않는다.
  [[nodiscard]] bool is_hot(Id id) const noexcept {
    const std::size_t word = static_cast<std::size_t>(id >> 6);
    return word < bits_.size() && ((bits_[word] >> (id & 63u)) & 1u) != 0;
  }

  // 기존 내용을 버리고 entries를 핫과 콜드로 나눠 담는다.
  // 순서를 유지하며 나누므로 정렬된 입력은 양쪽 모두에 정렬된 채로 들어간다.
  void build(std::span<const Entry> entries) {
    if (has_pending_) {
      bits_ = std::move(pending_);
      pending_ = {};
      has_pending_ = false;
    }
    std::vector<Entry> hot_entries;
    std::vector<Entry> cold_entries;
    std::size_t n_hot = 0;
    for (const Entry& e : entries) n_hot += is_hot(e.id) ? 1u : 0u;
    hot_entries.reserve(n_hot);
    cold_entries.reserve(entries.size() - n_hot);
    for (const Entry& e : entries) (is_hot(e.id) ? hot_entries : cold_entries).push_back(e);
    hot_.build(hot_entries);
    cold_.build(cold_entries);
  }

  // 핫에서 찾고, 없으면 콜드에서 찾는다. 계수 빌드에서는 조회마다
  // hot_hits, cold_hits, misses 중 정확히 하나가 오른다 (H4).
  [[nodiscard]] Id find(std::string_view word) const {
    Id id = hot_.find(word);
    if (id != kNotFound) {
      WIX_COUNT_INC(hot_hits);
      return id;
    }
    id = cold_.find(word);
    if (id != kNotFound) {
      WIX_COUNT_INC(cold_hits);
      return id;
    }
    WIX_COUNT_INC(misses);
    return kNotFound;
  }

  // 번호가 핫 집합에 속하면 핫에, 아니면 콜드에 넣는다.
  // 같은 키가 어느 쪽에든 이미 있으면 아무것도 바꾸지 않고 false (I1 유지).
  bool insert(Ref key, Id id) {
    // 넣을 쪽의 중복은 그 구조의 insert가 걸러 주므로, 반대쪽만 미리 확인한다.
    if (is_hot(id)) {
      if (cold_.find(pool_->view(key)) != kNotFound) return false;
      return hot_.insert(key, id);
    }
    if (hot_.find(pool_->view(key)) != kNotFound) return false;
    return cold_.insert(key, id);
  }

  // 들어 있는 쪽에서 지운다.
  bool erase(std::string_view word) { return hot_.erase(word) || cold_.erase(word); }

  [[nodiscard]] std::size_t size() const { return hot_.size() + cold_.size(); }
  [[nodiscard]] std::size_t hot_size() const { return hot_.size(); }
  [[nodiscard]] std::size_t cold_size() const { return cold_.size(); }

  // 두 구조의 합에 핫 집합 비트맵(적용된 것과 대기 중인 것)의 크기를 더한다.
  [[nodiscard]] Stats stats() const {
    const Stats h = hot_.stats();
    const Stats c = cold_.stats();
    const std::size_t set_bytes =
        (bits_.capacity() + pending_.capacity()) * sizeof(std::uint64_t);
    return Stats{h.memory_bytes + c.memory_bytes + set_bytes, h.node_count + c.node_count};
  }

  [[nodiscard]] const Hot& hot() const noexcept { return hot_; }
  [[nodiscard]] const Cold& cold() const noexcept { return cold_; }

  // word 이상인 첫 항목. 두 구조의 커서를 병합해 전체 키 순으로 순회한다.
  // 두 구조가 모두 정렬 구조일 때만 있다.
  [[nodiscard]] auto lower_bound(std::string_view word) const
    requires OrderedDictionary<Hot> && OrderedDictionary<Cold>
  {
    return MergedCursor(*pool_, hot_.lower_bound(word), cold_.lower_bound(word));
  }

  // 불변식을 전수 확인한다. 확인할 수 있는 범위는 두 구조의 종류에 따라 다르다.
  //   - 항상: 각 구조가 자기 check_invariants를 갖고 있으면 그것.
  //   - 정렬 구조인 쪽마다: 끝까지 순회해서 키가 엄격히 증가하는지, 항목 수가 size()와
  //     같은지, 모든 번호가 I2에 맞는지(핫이면 핫 집합에 속함, 콜드면 속하지 않음).
  //   - I1: 둘 다 정렬 구조면 병합해 걸으며 같은 키가 없는지 본다. 한쪽만 정렬 구조면
  //     그쪽을 순회하며 다른 쪽에 같은 키가 없는지 find로 본다.
  //   - 둘 다 정렬 구조가 아니면(예: 해시, 해시) 항목을 열거할 방법이 없어 I1과 I2는
  //     확인하지 못한다. 그 조합은 기준 구현과의 대조 테스트로만 검증된다.
  [[nodiscard]] bool check_invariants() const {
    if constexpr (HasInvariantCheck<Hot>) {
      if (!hot_.check_invariants()) return false;
    }
    if constexpr (HasInvariantCheck<Cold>) {
      if (!cold_.check_invariants()) return false;
    }
    if constexpr (OrderedDictionary<Hot> && OrderedDictionary<Cold>) {
      return merged_ok();
    } else if constexpr (OrderedDictionary<Hot>) {
      return tier_ok(hot_, true, cold_);
    } else if constexpr (OrderedDictionary<Cold>) {
      return tier_ok(cold_, false, hot_);
    } else {
      return true;
    }
  }

 private:
  // 한쪽만 정렬 구조일 때. 그쪽을 끝까지 순회하며 키 순서, 항목 수, 번호의 소속(I2),
  // 그리고 같은 키가 다른 쪽에 없는지(I1)를 확인한다.
  template <OrderedDictionary T, Dictionary Other>
  [[nodiscard]] bool tier_ok(const T& tier, bool want_hot, const Other& other) const {
    std::size_t count = 0;
    Ref prev{};
    for (auto cur = tier.lower_bound(std::string_view{}); cur.valid(); cur.next()) {
      const Ref key = cur.key();
      if (count != 0 && compare(pool_->view(prev), pool_->view(key)) >= 0) return false;
      if (is_hot(cur.id()) != want_hot) return false;
      if (other.find(pool_->view(key)) != kNotFound) return false;
      prev = key;
      ++count;
    }
    return count == tier.size();
  }

  // 둘 다 정렬 구조일 때. 두 커서를 병합하며 한 번만 걷는다.
  // 병합해서 나오는 키가 엄격히 증가하면 각 구조가 정렬되어 있고 같은 키도 없다(I1).
  // 직전 항목이 반대쪽에서 나왔다면 "직전 키 < 지금 키"는 직전 단계의 머리 비교에서
  // 이미 확인된 것이므로(지금 키는 그때도 이쪽 커서의 머리였다) 다시 비교하지 않는다.
  [[nodiscard]] bool merged_ok() const
    requires OrderedDictionary<Hot> && OrderedDictionary<Cold>
  {
    auto h = hot_.lower_bound(std::string_view{});
    auto c = cold_.lower_bound(std::string_view{});
    std::size_t n_hot = 0;
    std::size_t n_cold = 0;
    Ref prev{};
    bool prev_hot = false;
    while (h.valid() || c.valid()) {
      bool take_hot = false;
      if (!c.valid()) {
        take_hot = true;
      } else if (h.valid()) {
        const int r = compare(pool_->view(h.key()), pool_->view(c.key()));
        if (r == 0) return false;
        take_hot = r < 0;
      }
      const Ref key = take_hot ? h.key() : c.key();
      const Id id = take_hot ? h.id() : c.id();
      if (n_hot + n_cold != 0 && prev_hot == take_hot &&
          compare(pool_->view(prev), pool_->view(key)) >= 0) {
        return false;
      }
      if (is_hot(id) != take_hot) return false;
      if (take_hot) {
        ++n_hot;
        h.next();
      } else {
        ++n_cold;
        c.next();
      }
      prev = key;
      prev_hot = take_hot;
    }
    return n_hot == hot_.size() && n_cold == cold_.size();
  }

  // ids를 비트맵으로 바꾼다. 중복은 자연히 합쳐진다.
  static void fill_bits(std::vector<std::uint64_t>& bits, std::span<const Id> ids) {
    Id max_id = 0;
    bool any = false;
    for (Id id : ids) {
      if (id == kNotFound) continue;
      if (!any || id > max_id) max_id = id;
      any = true;
    }
    bits.assign(any ? static_cast<std::size_t>(max_id >> 6) + 1 : 0, 0);
    for (Id id : ids) {
      if (id == kNotFound) continue;
      bits[static_cast<std::size_t>(id >> 6)] |= std::uint64_t{1} << (id & 63u);
    }
  }

  const StringPool* pool_;
  Hot hot_;
  Cold cold_;
  std::vector<std::uint64_t> bits_;     // 현재 핫 집합
  std::vector<std::uint64_t> pending_;  // set_hot으로 받아 둔, 다음 build에 적용할 집합
  bool has_pending_ = false;
};

}  // namespace wix
