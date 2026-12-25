// 조회 측정 프로그램. 같은 소스에서 실행 파일 둘이 만들어진다 (D32).
//   wix_bench_time   시간 측정용
//   wix_bench_count  비교 횟수용 (WIX_COUNT 정의)
// 설계: architect.md 6.4절. 요구사항: prd/05-requirements.md의 M1~M7.
//
// 사전을 한 구조에 적재하고, 책의 토큰을 나온 순서대로 전부 조회한다.
// 측정 한 번의 결과를 CSV 한 줄로 낸다.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "structures.hpp"
#include "wix/core.hpp"
#include "wix/dictionary.hpp"
#include "wix/io.hpp"

#if __has_include("wix/hot_cold.hpp")
#include "wix/hot_cold.hpp"
#define WIX_BENCH_HAS_HOT_COLD 1
#endif

namespace {

using wix::Entry;
using wix::Id;
using wix::kNotFound;
using wix::Ref;
using wix::StringPool;

struct Options {
  std::string structure;
  std::string dict_path;
  std::string tokens_path;
  std::string hot_path;
  std::size_t k = 0;
  bool k_given = false;
  int runs = 21;    // D33
  int warmup = 3;   // D33
  std::string csv_path;
  std::string note;
};

struct Result {
  std::size_t hot_size = 0;
  std::size_t cold_size = 0;
  double build_ms = 0;
  double median_ns = 0;
  double min_ns = 0;
  double max_ns = 0;
  wix::Stats stats;
  wix::Counters counters;
  std::uint64_t found = 0;
  std::uint64_t checksum = 0;
};

[[noreturn]] void usage(const char* argv0, const std::string& error) {
  if (!error.empty()) std::fprintf(stderr, "오류: %s\n\n", error.c_str());
  std::fprintf(stderr,
               "쓰는 법: %s --structure 이름 --dict 사전파일 --tokens 토큰파일 [옵션]\n"
               "\n"
               "  --structure 이름   측정할 구조. --list로 목록을 본다\n"
               "  --dict 파일        정렬된 사전. 한 줄에 단어 하나. 줄 번호가 번호가 된다\n"
               "  --tokens 파일      조회할 토큰. 한 줄에 하나, 나온 순서대로\n"
               "  --hot 파일         빈도순 단어 목록 (핫/콜드 구조에만)\n"
               "  --k 수             핫 크기. hot 파일에서 사전에 있는 단어를 앞에서부터 k개 고른다\n"
               "  --runs 수          측정 반복 횟수 (기본 21)\n"
               "  --warmup 수        버리는 횟수 (기본 3)\n"
               "  --csv 파일         결과 한 줄을 이 파일 끝에 붙인다. 없으면 표준 출력\n"
               "  --note 글          결과 줄에 그대로 남기는 메모 (쉼표 불가)\n"
               "  --list             구조 이름 목록을 내고 끝낸다\n",
               argv0);
  std::exit(2);
}

Options parse(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const auto value = [&]() -> std::string {
      if (i + 1 >= argc) usage(argv[0], a + "에 값이 없다");
      return argv[++i];
    };
    if (a == "--structure") o.structure = value();
    else if (a == "--dict") o.dict_path = value();
    else if (a == "--tokens") o.tokens_path = value();
    else if (a == "--hot") o.hot_path = value();
    else if (a == "--k") { o.k = std::stoull(value()); o.k_given = true; }
    else if (a == "--runs") o.runs = std::stoi(value());
    else if (a == "--warmup") o.warmup = std::stoi(value());
    else if (a == "--csv") o.csv_path = value();
    else if (a == "--note") o.note = value();
    else if (a == "--list") {
      for (const std::string& n : wix::bench::single_names()) std::printf("%s\n", n.c_str());
#ifdef WIX_BENCH_HAS_HOT_COLD
      std::printf("hc:<핫>:<콜드>   핫:");
      for (const std::string& n : wix::bench::hot_names()) std::printf(" %s", n.c_str());
      std::printf("   콜드: 위의 모든 단일 구조\n");
#endif
      std::exit(0);
    } else if (a == "--help" || a == "-h") usage(argv[0], "");
    else usage(argv[0], "모르는 옵션: " + a);
  }
  if (o.structure.empty()) usage(argv[0], "--structure가 필요하다");
  if (o.dict_path.empty()) usage(argv[0], "--dict가 필요하다");
  if (o.tokens_path.empty()) usage(argv[0], "--tokens가 필요하다");
  if (o.runs < 1) usage(argv[0], "--runs는 1 이상이어야 한다");
  if (o.warmup < 0) usage(argv[0], "--warmup은 0 이상이어야 한다");
  if (o.note.find(',') != std::string::npos) usage(argv[0], "--note에 쉼표를 쓸 수 없다");
  return o;
}

// 정렬된 항목 목록에서 단어의 번호를 찾는다. 측정과 무관한 준비용이다.
Id reference_find(const StringPool& pool, const std::vector<Entry>& entries,
                  std::string_view word) {
  const auto it = std::lower_bound(entries.begin(), entries.end(), word,
                                   [&pool](const Entry& e, std::string_view w) {
                                     return pool.view(e.key) < w;
                                   });
  if (it == entries.end() || pool.view(it->key) != word) return kNotFound;
  return it->id;
}

// 책 전체를 한 번 돈다. 돌려받은 번호를 더해서 컴파일러가 조회를 지우지 못하게 한다 (M5).
template <class D>
std::uint64_t one_pass(const D& d, const std::vector<std::string_view>& tokens) {
  std::uint64_t sum = 0;
  for (const std::string_view t : tokens) sum += d.find(t);
  return sum;
}

template <class D>
void measure(const D& d, const std::vector<std::string_view>& tokens, const Options& o,
             Result& r) {
  // 측정과 무관한 한 번: 찾은 수와 검사합.
  for (const std::string_view t : tokens) {
    const Id id = d.find(t);
    if (id != kNotFound) {
      ++r.found;
      r.checksum += id;
    }
  }

#ifdef WIX_COUNT
  // 비교 횟수용: 계수기를 비우고 정확히 한 번 돈다.
  (void)o;
  wix::reset_counters();
  volatile std::uint64_t sink = one_pass(d, tokens);
  (void)sink;
  r.counters = wix::counters();
#else
  using Clock = std::chrono::steady_clock;
  volatile std::uint64_t sink = 0;
  for (int i = 0; i < o.warmup; ++i) sink = sink + one_pass(d, tokens);
  std::vector<double> ns;
  ns.reserve(static_cast<std::size_t>(o.runs));
  for (int i = 0; i < o.runs; ++i) {
    const auto t0 = Clock::now();
    const std::uint64_t s = one_pass(d, tokens);
    const auto t1 = Clock::now();
    sink = sink + s;
    const double total = std::chrono::duration<double, std::nano>(t1 - t0).count();
    ns.push_back(total / static_cast<double>(tokens.size()));
  }
  std::sort(ns.begin(), ns.end());
  r.median_ns = ns[ns.size() / 2];
  r.min_ns = ns.front();
  r.max_ns = ns.back();
#endif
  r.stats = d.stats();
}

template <class D>
double timed_build(D& d, const std::vector<Entry>& entries) {
  using Clock = std::chrono::steady_clock;
  const auto t0 = Clock::now();
  d.build(entries);
  const auto t1 = Clock::now();
  return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

std::string now_utc() {
  const std::time_t t = std::time(nullptr);
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
  return buf;
}

std::string base_name(const std::string& path) {
  return path.empty() ? std::string() : std::filesystem::path(path).filename().string();
}

const char* const kHeader =
    "time_utc,mode,structure,dict,n,tokens,n_tokens,hot,k,hot_size,cold_size,runs,warmup,"
    "median_ns,min_ns,max_ns,build_ms,memory_bytes,node_count,compares_per_lookup,"
    "hashes_per_lookup,hot_hits,cold_hits,misses,found,checksum,compiler,note";

void write_row(std::ostream& out, const Options& o, std::size_t n, std::size_t n_tokens,
               const Result& r) {
#ifdef WIX_COUNT
  const char* mode = "count";
#else
  const char* mode = "time";
#endif
  const double nt = static_cast<double>(n_tokens);
  char buf[1024];
  std::snprintf(buf, sizeof buf,
                "%s,%s,%s,%s,%zu,%s,%zu,%s,%zu,%zu,%zu,%d,%d,%.3f,%.3f,%.3f,%.3f,%zu,%zu,"
                "%.4f,%.4f,%llu,%llu,%llu,%llu,%llu,%s,%s",
                now_utc().c_str(), mode, o.structure.c_str(), base_name(o.dict_path).c_str(), n,
                base_name(o.tokens_path).c_str(), n_tokens, base_name(o.hot_path).c_str(), o.k,
                r.hot_size, r.cold_size, o.runs, o.warmup, r.median_ns, r.min_ns, r.max_ns,
                r.build_ms, r.stats.memory_bytes, r.stats.node_count,
                static_cast<double>(r.counters.compares) / nt,
                static_cast<double>(r.counters.hashes) / nt,
                static_cast<unsigned long long>(r.counters.hot_hits),
                static_cast<unsigned long long>(r.counters.cold_hits),
                static_cast<unsigned long long>(r.counters.misses),
                static_cast<unsigned long long>(r.found),
                static_cast<unsigned long long>(r.checksum),
#if defined(__clang__)
                "clang-" __clang_version__,
#else
                __VERSION__,
#endif
                o.note.c_str());
  out << buf << '\n';
}

int run(const Options& o) {
  // 1. 사전
  StringPool dict_pool;
  const std::vector<Ref> words = wix::load_lines(o.dict_path, dict_pool);
  const std::vector<Entry> entries = wix::make_entries(words);
  if (!wix::is_sorted_entries(dict_pool, entries)) {
    throw std::runtime_error("사전 파일이 바이트 순으로 정렬되어 있지 않거나 중복이 있다: " +
                             o.dict_path);
  }

  // 2. 토큰. 측정 전에 전부 메모리에 올린다 (M1).
  StringPool token_pool;
  const std::vector<Ref> token_refs = wix::load_lines(o.tokens_path, token_pool);
  if (token_refs.empty()) throw std::runtime_error("토큰 파일이 비어 있다: " + o.tokens_path);
  std::vector<std::string_view> tokens;
  tokens.reserve(token_refs.size());
  for (const Ref r : token_refs) tokens.push_back(token_pool.view(r));

  // 3. 핫 집합: hot 파일에서 사전에 있는 단어를 앞에서부터 k개 (H3).
  const bool is_hc = o.structure.rfind("hc:", 0) == 0;
  std::vector<Id> hot_ids;
  if (is_hc) {
    if (!o.k_given) throw std::runtime_error("핫/콜드 구조에는 --k가 필요하다");
    if (o.k > 0) {
      if (o.hot_path.empty()) throw std::runtime_error("k가 0보다 크면 --hot이 필요하다");
      StringPool hot_pool;
      for (const Ref r : wix::load_lines(o.hot_path, hot_pool)) {
        if (hot_ids.size() == o.k) break;
        const Id id = reference_find(dict_pool, entries, hot_pool.view(r));
        if (id != kNotFound) hot_ids.push_back(id);
      }
    }
  } else if (o.k_given || !o.hot_path.empty()) {
    throw std::runtime_error("--hot과 --k는 hc: 구조에만 쓴다");
  }

  // 4. 적재하고 측정한다.
  Result r;
  bool known = false;
  if (!is_hc) {
    known = wix::bench::dispatch_single(o.structure, [&](auto tag) {
      using D = typename decltype(tag)::type;
      D d(dict_pool);
      r.build_ms = timed_build(d, entries);
      r.cold_size = d.size();
      measure(d, tokens, o, r);
    });
  } else {
#ifdef WIX_BENCH_HAS_HOT_COLD
    const std::size_t sep = o.structure.find(':', 3);
    if (sep == std::string::npos) throw std::runtime_error("형식은 hc:<핫>:<콜드>다");
    const std::string hot_name = o.structure.substr(3, sep - 3);
    const std::string cold_name = o.structure.substr(sep + 1);
    bool cold_known = false;
    known = wix::bench::dispatch_hot(hot_name, [&](auto hot_tag) {
      cold_known = wix::bench::dispatch_single(cold_name, [&](auto cold_tag) {
        using H = typename decltype(hot_tag)::type;
        using C = typename decltype(cold_tag)::type;
        wix::HotCold<H, C> d(dict_pool, std::span<const Id>(hot_ids));
        r.build_ms = timed_build(d, entries);
        r.hot_size = d.hot_size();
        r.cold_size = d.cold_size();
        measure(d, tokens, o, r);
      });
    });
    known = known && cold_known;
#else
    throw std::runtime_error("이 빌드에는 핫/콜드 조합기가 없다");
#endif
  }
  if (!known) throw std::runtime_error("모르는 구조 이름: " + o.structure + " (--list 참고)");

  // 5. 결과 한 줄.
  if (o.csv_path.empty()) {
    std::cout << kHeader << '\n';
    write_row(std::cout, o, entries.size(), tokens.size(), r);
  } else {
    const bool fresh = !std::filesystem::exists(o.csv_path) ||
                       std::filesystem::file_size(o.csv_path) == 0;
    std::ofstream out(o.csv_path, std::ios::app);
    if (!out) throw std::runtime_error("결과 파일을 열 수 없다: " + o.csv_path);
    if (fresh) out << kHeader << '\n';
    write_row(out, o, entries.size(), tokens.size(), r);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const Options o = parse(argc, argv);
  try {
    return run(o);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "오류: %s\n", e.what());
    return 1;
  }
}
