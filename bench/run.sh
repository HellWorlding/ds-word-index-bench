#!/bin/sh
# 실험을 한 번에 돌리는 스크립트. 설계: architect.md 6절.
#
# 쓰는 법 (저장소 루트에서):
#   sh bench/run.sh e1        분포 (파이썬 스크립트, C++ 구조 없이 계산)
#   sh bench/run.sh e2        단일 구조 비교
#   sh bench/run.sh e3        핫 크기 (구조 조합, 사전 크기, 책)
#   sh bench/run.sh e4        구조 내부 값 (B+ 트리 노드 크기, 리스트 간격)
#   sh bench/run.sh e6        핫 집합 출처
#   sh bench/run.sh all       위를 차례로 전부
#   sh bench/run.sh smoke     아주 짧은 시험 실행 (결과는 data/tmp/에 쓴다)
#
# 결과는 results/<실험>-<날짜시각>.csv에, 실험 조건은 같은 이름의 .conditions.txt에 남는다.
# 측정 전에 Release로 다시 빌드하고 전체 테스트를 돌린다. 테스트가 실패하면 측정하지 않는다 (V4).
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

BUILD=build/release
DATA=data/processed
DICT=$DATA/dict-50000.txt
BOOK=$DATA/book-moby-dick.tokens.txt
BOOK2=$DATA/book-pride-and-prejudice.tokens.txt
HOT=$DATA/hot-norvig.txt
STAMP=$(date +%Y%m%d-%H%M%S)
OUTDIR=results
RUNS=21
WARMUP=3

# 핫 크기 (D38). 1000000은 "그 출처에서 고를 수 있는 전부"를 뜻한다. 실제 크기는 hot_size 열에 남는다.
KS="0 16 64 256 1024 4096 16384 1000000"
KS_BIG="0 16 64 256 1024 4096 16384 65536 1000000"
# 구조 조합 (D29)
COMBOS="hc:sorted_vector:sorted_vector hc:sorted_vector:bplus32 hc:hash:hash hc:hash:bplus32"

need_data() {
  for f in "$DICT" "$BOOK" "$BOOK2" "$HOT"; do
    if [ ! -f "$f" ]; then
      echo "데이터가 없다: $f" >&2
      echo "먼저 데이터를 준비한다: sh tools/setup_env.sh && tools/.venv/bin/python -I tools/prepare_data.py" >&2
      exit 1
    fi
  done
}

prepare() {
  need_data
  cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release > /dev/null
  cmake --build "$BUILD" -j 4 > /dev/null
  echo "테스트를 돌린다..."
  if ! ctest --test-dir "$BUILD" -j 4 > "$BUILD/ctest.log" 2>&1; then
    echo "테스트가 실패했다. 측정하지 않는다. 기록: $BUILD/ctest.log" >&2
    exit 1
  fi
  mkdir -p "$OUTDIR"
}

# 실험 조건을 남긴다 (M7).
conditions() {
  out=$1
  {
    echo "실험: $2"
    echo "시각: $(date '+%Y-%m-%d %H:%M:%S %z')"
    echo "기계: $(sysctl -n machdep.cpu.brand_string 2>/dev/null || uname -m)"
    echo "메모리: $(sysctl -n hw.memsize 2>/dev/null || echo 모름) 바이트"
    echo "운영체제: $(uname -sr)"
    echo "컴파일러: $(c++ --version 2>/dev/null | head -1)"
    echo "빌드: Release (-O2), C++20"
    echo "코드 상태: $(git rev-parse HEAD 2>/dev/null || echo 모름)"
    if [ -n "$(git status --porcelain 2>/dev/null)" ]; then
      echo "작업 폴더: 커밋되지 않은 변경이 있다"
      git status --porcelain
    else
      echo "작업 폴더: 깨끗함"
    fi
    echo "반복: 버림 ${WARMUP}회, 측정 ${RUNS}회"
    echo "데이터 기록: $DATA/MANIFEST.txt (SHA-256 $(shasum -a 256 "$DATA/MANIFEST.txt" 2>/dev/null | cut -d' ' -f1))"
  } > "$out"
}

# 한 설정을 시간용과 횟수용으로 한 번씩 잰다. 인자: CSV, 나머지는 측정 프로그램 옵션.
measure() {
  csv=$1
  shift
  "$BUILD/wix_bench_time" --csv "$csv" --runs "$RUNS" --warmup "$WARMUP" "$@"
  "$BUILD/wix_bench_count" --csv "$csv" "$@"
  printf '.'
}

run_e1() {
  need_data
  mkdir -p "$OUTDIR"
  py=tools/.venv/bin/python
  if [ ! -x "$py" ]; then
    echo "파이썬 환경이 없다. 먼저: sh tools/setup_env.sh" >&2
    exit 1
  fi
  for book in moby-dick pride-and-prejudice; do
    for dict in dict-10000 dict-50000 dict-96304 dict-370105; do
      for hot in hot-norvig hot-subtitles "hot-oracle-$book"; do
        "$py" -I tools/e1_distribution.py \
          --book "$DATA/book-$book.tokens.txt" --dict "$DATA/$dict.txt" --hot "$DATA/$hot.txt" \
          --out "$OUTDIR/e1-$STAMP-$book-$dict-$hot.csv" > /dev/null
        printf '.'
      done
    done
  done
  echo
  echo "E1 결과: $OUTDIR/e1-$STAMP-*.csv"
}

run_e2() {
  prepare
  csv=$OUTDIR/e2-$STAMP.csv
  conditions "$OUTDIR/e2-$STAMP.conditions.txt" "E2 단일 구조"
  for s in map hash sorted_vector bplus32 ilist_sqrt; do
    measure "$csv" --structure "$s" --dict "$DICT" --tokens "$BOOK" --note e2
  done
  echo
  echo "E2 결과: $csv"
}

run_e3() {
  prepare
  csv=$OUTDIR/e3-$STAMP.csv
  conditions "$OUTDIR/e3-$STAMP.conditions.txt" "E3 핫 크기"
  # 기본 사전, 주 책
  for c in $COMBOS; do
    for k in $KS; do
      measure "$csv" --structure "$c" --dict "$DICT" --tokens "$BOOK" --hot "$HOT" --k "$k" --note e3-main
    done
  done
  # 기본 사전, 보조 책
  for c in $COMBOS; do
    for k in $KS; do
      measure "$csv" --structure "$c" --dict "$DICT" --tokens "$BOOK2" --hot "$HOT" --k "$k" --note e3-book2
    done
  done
  # 사전 크기 변형 (D37)
  for dict in dict-10000 dict-96304 dict-370105; do
    for c in $COMBOS; do
      for k in $KS_BIG; do
        measure "$csv" --structure "$c" --dict "$DATA/$dict.txt" --tokens "$BOOK" --hot "$HOT" --k "$k" --note e3-dictsize
      done
    done
  done
  echo
  echo "E3 결과: $csv"
}

run_e4() {
  prepare
  csv=$OUTDIR/e4-$STAMP.csv
  conditions "$OUTDIR/e4-$STAMP.conditions.txt" "E4 구조 내부 값"
  for m in 4 8 16 32 64 128; do
    measure "$csv" --structure "bplus$m" --dict "$DICT" --tokens "$BOOK" --note e4-bplus
    measure "$csv" --structure "bplus${m}_linear" --dict "$DICT" --tokens "$BOOK" --note e4-bplus
  done
  for s in ilist_sqrt ilist_log ilist_fixed1 ilist_fixed8 ilist_fixed16 ilist_fixed32 ilist_fixed64 ilist_fixed128 ilist_fixed256; do
    measure "$csv" --structure "$s" --dict "$DICT" --tokens "$BOOK" --note e4-ilist
  done
  echo
  echo "E4 결과: $csv"
}

run_e6() {
  prepare
  csv=$OUTDIR/e6-$STAMP.csv
  conditions "$OUTDIR/e6-$STAMP.conditions.txt" "E6 핫 집합 출처"
  for hot in hot-norvig hot-subtitles hot-oracle-moby-dick; do
    for k in $KS; do
      measure "$csv" --structure hc:sorted_vector:sorted_vector --dict "$DICT" --tokens "$BOOK" \
        --hot "$DATA/$hot.txt" --k "$k" --note e6
    done
  done
  echo
  echo "E6 결과: $csv"
}

# 측정 흐름이 끝까지 도는지만 확인한다. 결과는 실험 기록이 아니다.
run_smoke() {
  prepare
  OUTDIR=data/tmp
  mkdir -p "$OUTDIR"
  RUNS=3
  WARMUP=1
  csv=$OUTDIR/smoke-$STAMP.csv
  conditions "$OUTDIR/smoke-$STAMP.conditions.txt" "시험 실행"
  for s in map hash sorted_vector bplus32 bplus8_linear ilist_sqrt ilist_fixed8; do
    measure "$csv" --structure "$s" --dict "$DICT" --tokens "$BOOK" --note smoke
  done
  for c in $COMBOS; do
    for k in 0 1024 1000000; do
      measure "$csv" --structure "$c" --dict "$DICT" --tokens "$BOOK" --hot "$HOT" --k "$k" --note smoke
    done
  done
  echo
  # 모든 구조가 같은 번호를 돌려줬는지 확인한다 (M5).
  sums=$(tail -n +2 "$csv" | awk -F, '{print $(NF-2)}' | sort -u | wc -l | tr -d ' ')
  if [ "$sums" != "1" ]; then
    echo "검사합이 구조마다 다르다. $csv 를 확인한다." >&2
    exit 1
  fi
  echo "시험 실행 통과: $(($(wc -l < "$csv") - 1))줄, 검사합 일치. 결과: $csv"
}

case "${1:-}" in
  e1) run_e1 ;;
  e2) run_e2 ;;
  e3) run_e3 ;;
  e4) run_e4 ;;
  e6) run_e6 ;;
  all) run_e1; run_e2; run_e4; run_e3; run_e6 ;;
  smoke) run_smoke ;;
  *)
    sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
    ;;
esac
