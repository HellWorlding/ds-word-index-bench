// 한 줄에 단어 하나씩 든 텍스트 파일을 문자열 저장소로 읽는다.
#pragma once

#include <cstddef>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "wix/core.hpp"

namespace wix {

// 파일의 각 줄을 pool에 넣고 참조를 줄 순서대로 돌려준다.
// 줄 끝의 '\r'은 뗀다. 빈 줄은 건너뛴다. 열 수 없으면 예외를 던진다.
inline std::vector<Ref> load_lines(const std::string& path, StringPool& pool) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error("파일을 열 수 없다: " + path);
  std::vector<Ref> refs;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    refs.push_back(pool.add(line));
  }
  return refs;
}

// 정렬된 사전 단어의 참조 목록으로 항목 목록을 만든다. 번호는 줄 순서다 (D12).
inline std::vector<Entry> make_entries(const std::vector<Ref>& sorted_words) {
  std::vector<Entry> entries;
  entries.reserve(sorted_words.size());
  for (std::size_t i = 0; i < sorted_words.size(); ++i) {
    entries.push_back(Entry{sorted_words[i], static_cast<Id>(i)});
  }
  return entries;
}

}  // namespace wix
