#!/usr/bin/env python3
"""실험 E1: 책 토큰의 분포와 핫 목록의 누적 점유율 c(k)를 계산한다.

전처리 산출 파일만 쓴다 (architect.md 6.2). 표준 라이브러리만 쓴다.

실행 (저장소 루트에서):
    tools/.venv/bin/python -I tools/e1_distribution.py \\
        --book data/processed/book-moby-dick.tokens.txt \\
        --dict data/processed/dict-50000.txt \\
        --hot  data/processed/hot-norvig.txt \\
        --out  results/e1-moby-dick-dict-50000-hot-norvig.csv

계산하는 값
- total_tokens    책의 토큰 수
- distinct_tokens 서로 다른 토큰 수
- miss_tokens, miss_ratio  사전에 없는 토큰의 수와 비율 (조회 실패)
- distinct_miss   사전에 없는 서로 다른 토큰 수
- entropy_bits    토큰 분포의 엔트로피 (비트). 실패 토큰도 포함한 전체 분포
- c(k)            핫 목록에서 "사전에 있는 단어"만 골라 앞에서 k개를 핫 집합으로 삼았을 때,
                  책의 전체 토큰 중 핫 집합에 든 토큰의 비율. 분모는 실패 토큰도 포함한다.
                  k 가 고를 수 있는 단어 수보다 크면 있는 만큼만 쓰고 k_used 에 실제 개수를 적는다.

출력 CSV 는 k 하나에 한 줄이다. 요약 값은 줄마다 되풀이해 적는다.
"""

import argparse
import collections
import csv
import math
import os
import sys

K_VALUES = [16, 64, 256, 1024, 4096, 16384]


def read_lines(path):
    with open(path, "r", encoding="ascii", newline="\n") as f:
        return f.read().split("\n")[:-1]


def stem(path):
    name = os.path.basename(path)
    for suffix in (".tokens.txt", ".txt"):
        if name.endswith(suffix):
            return name[: -len(suffix)]
    return name


def analyze(book_path, dict_path, hot_path):
    tokens = read_lines(book_path)
    dictionary = set(read_lines(dict_path))
    hot_all = read_lines(hot_path)

    counts = collections.Counter(tokens)
    total = len(tokens)
    if total == 0:
        raise SystemExit("책 토큰 파일이 비어 있다")
    miss_tokens = sum(c for w, c in counts.items() if w not in dictionary)
    distinct_miss = sum(1 for w in counts if w not in dictionary)
    entropy = -sum((c / total) * math.log2(c / total) for c in counts.values())

    # 핫 목록에서 사전에 있는 단어만, 목록 순서대로. 중복은 처음 것만 쓴다.
    seen = set()
    hot = []
    for w in hot_all:
        if w in dictionary and w not in seen:
            seen.add(w)
            hot.append(w)

    # prefix[i] = 핫 단어 앞 i개가 차지하는 책 토큰 수
    prefix = [0]
    for w in hot:
        prefix.append(prefix[-1] + counts.get(w, 0))

    summary = {
        "book": stem(book_path),
        "dict": stem(dict_path),
        "hot": stem(hot_path),
        "dict_size": len(dictionary),
        "hot_file_size": len(hot_all),
        "hot_in_dict": len(hot),
        "total_tokens": total,
        "distinct_tokens": len(counts),
        "miss_tokens": miss_tokens,
        "miss_ratio": f"{miss_tokens / total:.6f}",
        "distinct_miss": distinct_miss,
        "entropy_bits": f"{entropy:.6f}",
    }
    rows = []
    for k in K_VALUES + ["all"]:
        used = len(hot) if k == "all" else min(k, len(hot))
        covered = prefix[used]
        row = dict(summary)
        row.update({
            "k": k,
            "k_used": used,
            "covered_tokens": covered,
            "coverage": f"{covered / total:.6f}",
        })
        rows.append(row)
    return rows


def main():
    parser = argparse.ArgumentParser(description="E1: 토큰 분포와 누적 점유율 c(k)")
    parser.add_argument("--book", required=True, help="책 토큰 파일 (book-*.tokens.txt)")
    parser.add_argument("--dict", required=True, dest="dictionary", help="사전 파일 (dict-*.txt)")
    parser.add_argument("--hot", required=True, help="핫 목록 파일 (hot-*.txt)")
    parser.add_argument("--out", default=None,
                        help="출력 CSV 경로 (기본: results/e1-<책>-<사전>-<핫>.csv)")
    args = parser.parse_args()

    rows = analyze(args.book, args.dictionary, args.hot)
    out = args.out
    if out is None:
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        name = "e1-{}-{}-{}.csv".format(
            stem(args.book).removeprefix("book-"), stem(args.dictionary), stem(args.hot))
        out = os.path.join(root, "results", name)
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)

    first = rows[0]
    print(f"책 {first['book']}, 사전 {first['dict']}, 핫 {first['hot']}")
    print(f"  토큰 {first['total_tokens']:,}개, 서로 다른 토큰 {first['distinct_tokens']:,}개")
    print(f"  실패 토큰 {first['miss_tokens']:,}개 (비율 {first['miss_ratio']}), "
          f"서로 다른 실패 토큰 {first['distinct_miss']:,}개")
    print(f"  엔트로피 {first['entropy_bits']} 비트")
    print(f"  핫 목록 {first['hot_file_size']:,}개 중 사전에 있는 것 {first['hot_in_dict']:,}개")
    for row in rows:
        print(f"  c({row['k']}) = {row['coverage']}  (쓴 단어 {row['k_used']:,}개)")
    print(f"썼다: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
