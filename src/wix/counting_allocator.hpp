// 표준 컨테이너가 할당한 바이트 수를 세는 할당자. 어댑터의 메모리 사용량 측정용.
#pragma once

#include <cstddef>
#include <memory>

namespace wix {

template <class T>
class CountingAllocator {
 public:
  using value_type = T;

  explicit CountingAllocator(std::size_t* bytes) noexcept : bytes_(bytes) {}

  template <class U>
  CountingAllocator(const CountingAllocator<U>& other) noexcept : bytes_(other.counter()) {}

  [[nodiscard]] T* allocate(std::size_t n) {
    *bytes_ += n * sizeof(T);
    return std::allocator<T>{}.allocate(n);
  }

  void deallocate(T* p, std::size_t n) noexcept {
    *bytes_ -= n * sizeof(T);
    std::allocator<T>{}.deallocate(p, n);
  }

  [[nodiscard]] std::size_t* counter() const noexcept { return bytes_; }

  template <class U>
  bool operator==(const CountingAllocator<U>& other) const noexcept {
    return bytes_ == other.counter();
  }

 private:
  std::size_t* bytes_;
};

}  // namespace wix
