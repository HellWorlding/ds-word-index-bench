#!/usr/bin/env python3
"""데이터 준비: 원본을 내려받고 사전, 책 토큰, 핫 목록을 만든다.

규칙은 prd/04-data.md 를 따른다.

실행 (저장소 루트에서):
    tools/.venv/bin/python -I tools/prepare_data.py            # 전부
    tools/.venv/bin/python -I tools/prepare_data.py dicts      # 한 단계만

단계: download, dicts, books, hot, oracle, manifest, all(기본)

- 내려받은 파일은 data/raw/<출처>/ 에만 두고, 데이터로만 읽는다. 실행하거나 import 하지 않는다.
- 이미 있는 원본은 다시 받지 않는다. 가공 파일은 매번 새로 만든다.
- 내려받기는 표준 라이브러리(urllib)만 쓴다. spaCy 는 books, hot 단계에서만 불러온다.
"""

import argparse
import collections
import datetime
import hashlib
import os
import platform
import re
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, "data", "raw")
OUT = os.path.join(ROOT, "data", "processed")

USER_AGENT = "ds-word-index-bench-data-prep"
TIMEOUT_SEC = 120
SPACY_MODEL = "en_core_web_sm"

# 이름: (data/raw 아래 경로, 주소, 최소 크기(바이트))
SOURCES = {
    "dwyl": (
        "dwyl/words_alpha.txt",
        "https://raw.githubusercontent.com/dwyl/english-words/master/words_alpha.txt",
        3_000_000,
    ),
    "norvig": (
        "norvig/count_1w.txt",
        "https://norvig.com/ngrams/count_1w.txt",
        3_000_000,
    ),
    "subtitles": (
        "hermitdave/en_50k.txt",
        "https://raw.githubusercontent.com/hermitdave/FrequencyWords/master/content/2018/en/en_50k.txt",
        300_000,
    ),
    "moby-dick": (
        "gutenberg/pg2701.txt",
        "https://www.gutenberg.org/cache/epub/2701/pg2701.txt",
        1_000_000,
    ),
    "pride-and-prejudice": (
        "gutenberg/pg1342.txt",
        "https://www.gutenberg.org/cache/epub/1342/pg1342.txt",
        500_000,
    ),
}
BOOKS = ["moby-dick", "pride-and-prejudice"]
DICT_TOP_SIZES = [10_000, 50_000]

AZ = re.compile(r"[a-z]+\Z")


def raw_path(name):
    return os.path.join(RAW, SOURCES[name][0])


def out_path(filename):
    return os.path.join(OUT, filename)


def rel(path):
    return os.path.relpath(path, ROOT)


def write_lines(path, words):
    """한 줄에 하나씩, LF 줄 끝, ASCII 로 쓴다."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".part"
    with open(tmp, "w", encoding="ascii", newline="\n") as f:
        for w in words:
            f.write(w)
            f.write("\n")
    os.replace(tmp, path)
    print(f"  썼다: {rel(path)} ({len(words):,}줄)")


def read_lines(path):
    with open(path, "r", encoding="ascii", newline="\n") as f:
        return f.read().split("\n")[:-1]


# ---------------------------------------------------------------- 내려받기

def download_all():
    print("[download] 원본 내려받기")
    for name, (relpath, url, min_size) in SOURCES.items():
        path = os.path.join(RAW, relpath)
        if os.path.exists(path) and os.path.getsize(path) >= min_size:
            print(f"  이미 있다: {rel(path)} ({os.path.getsize(path):,}바이트)")
            continue
        if not url.startswith("https://"):
            raise SystemExit(f"HTTPS 주소가 아니다: {url}")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
        with urllib.request.urlopen(req, timeout=TIMEOUT_SEC) as resp:
            data = resp.read()
        if len(data) < min_size:
            raise SystemExit(
                f"내려받은 파일이 너무 작다: {url} ({len(data):,}바이트, 최소 {min_size:,})"
            )
        tmp = path + ".part"
        with open(tmp, "wb") as f:
            f.write(data)
        os.replace(tmp, path)
        print(f"  받았다: {rel(path)} ({len(data):,}바이트)")


# ---------------------------------------------------------------- 원본 읽기

def load_dwyl():
    """dwyl 철자 목록. 줄 끝이 CRLF 라서 \\r 을 뗀다. a~z 가 아닌 줄은 버린다."""
    words = set()
    with open(raw_path("dwyl"), "rb") as f:
        for line in f:
            w = line.decode("ascii", errors="replace").rstrip("\r\n")
            if AZ.match(w):
                words.add(w)
    return words


def load_counts(name, sep):
    """빈도 목록을 (단어, 횟수) 목록으로 읽는다. 파일에 나온 순서를 지킨다."""
    pairs = []
    with open(raw_path(name), "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line:
                continue
            word, _, count = line.rpartition(sep)
            try:
                pairs.append((word, int(count)))
            except ValueError:
                continue
    return pairs


# ---------------------------------------------------------------- 사전

def remove_stale_dicts(keep):
    """예전 실행이 남긴, 크기가 다른 사전 파일을 지운다."""
    if not os.path.isdir(OUT):
        return
    for fn in os.listdir(OUT):
        if re.match(r"dict-\d+\.txt\Z", fn) and fn not in keep:
            os.remove(out_path(fn))
            print(f"  지웠다(예전 파일): {rel(out_path(fn))}")


def build_dicts():
    print("[dicts] 사전 만들기")
    dwyl = load_dwyl()
    seen = set()
    both = []  # dwyl 과 노빅에 둘 다 있는 단어, 노빅 빈도순 (표면형 그대로)
    for word, _ in load_counts("norvig", "\t"):
        if word in dwyl and word not in seen:
            seen.add(word)
            both.append(word)
    print(f"  dwyl {len(dwyl):,}단어, 둘 다 있는 단어 {len(both):,}개")
    if len(dwyl) != 370_105:
        print(f"  주의: dwyl 단어 수가 문서(370,105)와 다르다: {len(dwyl):,}")
    if len(both) != 96_304:
        print(f"  주의: 둘 다 있는 단어 수가 문서(96,304)와 다르다: {len(both):,}")

    outputs = {}
    for n in DICT_TOP_SIZES:
        if len(both) < n:
            raise SystemExit(f"둘 다 있는 단어가 {n:,}개보다 적다")
        outputs[f"dict-{n}.txt"] = sorted(both[:n])
    outputs[f"dict-{len(both)}.txt"] = sorted(both)
    outputs[f"dict-{len(dwyl)}.txt"] = sorted(dwyl)
    remove_stale_dicts(set(outputs))
    # 파이썬의 문자열 정렬은 코드 포인트 순서이고, a~z 만 있으므로 바이트 순서와 같다.
    for fn, words in outputs.items():
        write_lines(out_path(fn), words)


def full_dict_path():
    """가장 큰 사전(dwyl 전체) 파일을 찾는다."""
    best = None
    for fn in os.listdir(OUT):
        m = re.match(r"dict-(\d+)\.txt\Z", fn)
        if m and (best is None or int(m.group(1)) > best[0]):
            best = (int(m.group(1)), fn)
    if best is None:
        raise SystemExit("사전 파일이 없다. dicts 단계를 먼저 돌린다.")
    return out_path(best[1])


# ---------------------------------------------------------------- 원형 복원

def load_nlp():
    """spaCy 모델을 불러온다.

    원형 복원기(lemmatizer)는 품사가 필요하므로 tok2vec, tagger, attribute_ruler 는 남긴다.
    parser 와 ner 는 원형에 영향을 주지 않으므로 뺀다.
    """
    import spacy

    nlp = spacy.load(SPACY_MODEL, exclude=["parser", "ner"])
    print(f"  spaCy {spacy.__version__}, 모델 {SPACY_MODEL} {nlp.meta['version']}, "
          f"단계 {nlp.pipe_names}")
    return nlp


def lemma_of(token):
    """토큰의 원형을 소문자로 돌려준다. a~z 로만 된 것이 아니면 None."""
    lemma = token.lemma_.lower()
    return lemma if AZ.match(lemma) else None


# ---------------------------------------------------------------- 책

START_MARK = re.compile(r"^\*\*\* ?START OF (THE|THIS) PROJECT GUTENBERG EBOOK.*$", re.M)
END_MARK = re.compile(r"^\*\*\* ?END OF (THE|THIS) PROJECT GUTENBERG EBOOK.*$", re.M)

# 토큰 분리기가 일관되게 다루도록 글자 모양만 통일한다. 낱말은 바꾸지 않는다.
CHAR_MAP = str.maketrans({
    "\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
    "\u2014": " \u2014 ", "\u2013": " \u2013 ",
    "_": "",  # 구텐베르크의 기울임 표시 (_word_)
})


def strip_gutenberg(text):
    """START 줄과 END 줄 사이만 남긴다."""
    starts = list(START_MARK.finditer(text))
    ends = list(END_MARK.finditer(text))
    if len(starts) != 1 or len(ends) != 1:
        raise SystemExit(
            f"구텐베르크 표시 줄을 찾지 못했다 (START {len(starts)}개, END {len(ends)}개)"
        )
    if starts[0].end() >= ends[0].start():
        raise SystemExit("구텐베르크 표시 줄의 순서가 이상하다")
    return text[starts[0].end():ends[0].start()]


def paragraphs(text):
    """빈 줄로 나뉜 문단을 한 줄로 이어서 돌려준다."""
    text = text.replace("\r\n", "\n").replace("\r", "\n").translate(CHAR_MAP)
    for block in re.split(r"\n[ \t]*\n", text):
        para = " ".join(block.split())
        if para:
            yield para


def build_books(nlp):
    print("[books] 책 토큰 만들기")
    for name in BOOKS:
        t0 = time.time()
        with open(raw_path(name), "r", encoding="utf-8-sig") as f:
            body = strip_gutenberg(f.read())
        paras = list(paragraphs(body))
        tokens = []
        raw_tokens = 0
        # 문단 단위로 넣는다. 문서가 길어도 nlp.max_length 에 걸리지 않는다.
        for doc in nlp.pipe(paras, batch_size=64):
            for tok in doc:
                if tok.is_space:
                    continue
                raw_tokens += 1
                lemma = lemma_of(tok)
                if lemma is not None:
                    tokens.append(lemma)
        print(f"  {name}: 문단 {len(paras):,}개, spaCy 토큰 {raw_tokens:,}개 중 "
              f"a~z 토큰 {len(tokens):,}개 ({time.time() - t0:.1f}초)")
        write_lines(out_path(f"book-{name}.tokens.txt"), tokens)


# ---------------------------------------------------------------- 핫 목록

def by_count_then_bytes(counter):
    """횟수 내림차순, 같으면 바이트 순서."""
    return [w for w, _ in sorted(counter.items(), key=lambda kv: (-kv[1], kv[0]))]


def build_hot(nlp):
    print("[hot] 빈도 목록에서 핫 목록 만들기")
    full = set(read_lines(full_dict_path()))
    for name, sep in (("norvig", "\t"), ("subtitles", " ")):
        t0 = time.time()
        merged = collections.Counter()  # 소문자 a~z 표면형 -> 횟수
        for word, count in load_counts(name, sep):
            word = word.lower()
            if AZ.match(word):
                merged[word] += count
        words = list(merged)
        lemma_counts = collections.Counter()
        dropped = 0
        # 단어 하나를 토큰 하나짜리 문서로 만든다. 문맥이 없어서 책보다 부정확하다.
        for word, doc in zip(words, nlp.pipe(words, batch_size=2000)):
            lemmas = [lemma_of(tok) for tok in doc]
            if len(lemmas) != 1 or lemmas[0] is None:
                # 도구가 둘 이상으로 쪼갠 단어(cannot, gonna 등)나 a~z 가 아닌 원형은
                # 어느 원형에 횟수를 줄지 정할 수 없으므로 표면형을 그대로 쓴다.
                dropped += 1
                lemma_counts[word] += merged[word]
            else:
                lemma_counts[lemmas[0]] += merged[word]
        kept = collections.Counter({w: c for w, c in lemma_counts.items() if w in full})
        print(f"  {name}: a~z 단어 {len(words):,}개 -> 원형 {len(lemma_counts):,}개 -> "
              f"사전에 있는 것 {len(kept):,}개 (원형을 못 쓴 단어 {dropped:,}개, "
              f"{time.time() - t0:.1f}초)")
        write_lines(out_path(f"hot-{name}.txt"), by_count_then_bytes(kept))


def build_oracle():
    print("[oracle] 책 자신의 빈도로 오라클 목록 만들기")
    full = set(read_lines(full_dict_path()))
    for name in BOOKS:
        counts = collections.Counter(read_lines(out_path(f"book-{name}.tokens.txt")))
        kept = collections.Counter({w: c for w, c in counts.items() if w in full})
        write_lines(out_path(f"hot-oracle-{name}.txt"), by_count_then_bytes(kept))


# ---------------------------------------------------------------- 기록

def file_facts(path):
    h = hashlib.sha256()
    lines = 0
    size = 0
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
            lines += chunk.count(b"\n")
            size += len(chunk)
    return lines, size, h.hexdigest()


def write_manifest():
    print("[manifest] 기록 쓰기")
    from importlib import metadata

    rows = []
    for base in (RAW, OUT):
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames.sort()
            for fn in sorted(filenames):
                if fn == "MANIFEST.txt" or fn.endswith(".part") or fn.startswith("."):
                    continue
                path = os.path.join(dirpath, fn)
                rows.append((rel(path),) + file_facts(path))

    out = []
    out.append("# ds-word-index-bench 데이터 기록 (요구사항 D7)")
    out.append(f"날짜: {datetime.datetime.now().astimezone().isoformat(timespec='seconds')}")
    out.append(f"파이썬: {platform.python_version()} ({platform.python_implementation()}, "
               f"{platform.system()} {platform.machine()})")
    out.append(f"원형 복원: spaCy, 모델 {SPACY_MODEL} (parser, ner 제외)")
    out.append("")
    out.append("## 원본 주소")
    for name, (relpath, url, _) in SOURCES.items():
        out.append(f"data/raw/{relpath}\t{url}")
    out.append("")
    out.append("## 파일 (경로, 줄 수, 바이트, SHA-256)")
    for path, lines, size, digest in rows:
        out.append(f"{path}\t{lines}\t{size}\t{digest}")
    out.append("")
    out.append("## 가상환경에 설치된 패키지")
    dists = sorted(
        {(d.metadata["Name"] or "?").lower(): d.version for d in metadata.distributions()}.items()
    )
    for dist_name, version in dists:
        out.append(f"{dist_name}=={version}")
    path = out_path("MANIFEST.txt")
    os.makedirs(OUT, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print(f"  썼다: {rel(path)} (파일 {len(rows)}개)")


# ---------------------------------------------------------------- 진입점

STEPS = ["download", "dicts", "books", "hot", "oracle", "manifest"]


def main():
    parser = argparse.ArgumentParser(description="데이터 내려받기와 전처리")
    parser.add_argument("steps", nargs="*", default=["all"],
                        help="돌릴 단계: " + ", ".join(STEPS) + ", all (기본 all)")
    args = parser.parse_args()
    steps = STEPS if "all" in args.steps else args.steps
    for s in steps:
        if s not in STEPS:
            parser.error(f"모르는 단계: {s}")

    t0 = time.time()
    nlp = None
    for step in STEPS:  # 넘겨받은 순서와 상관없이 정해진 순서로 돌린다
        if step not in steps:
            continue
        if step in ("books", "hot") and nlp is None:
            nlp = load_nlp()
        if step == "download":
            download_all()
        elif step == "dicts":
            build_dicts()
        elif step == "books":
            build_books(nlp)
        elif step == "hot":
            build_hot(nlp)
        elif step == "oracle":
            build_oracle()
        elif step == "manifest":
            write_manifest()
    print(f"끝. 전체 {time.time() - t0:.1f}초")
    return 0


if __name__ == "__main__":
    sys.exit(main())
