# ds-word-index-bench

인덱스 구조를 직접 만들어 비교하는 실험이다. 영어 사전 단어를 여러 자료구조에 넣어 두고, 책의 단어를 번호로 바꾸는 조회 속도를 잰다. 자주 나오는 소수 단어를 따로 인덱싱하는 것(핫/콜드 분리)이 효과가 있는지, 있다면 핫 영역 크기는 어디가 적정한지를 확인한다.

## 현재 상태
마지막 갱신: 2026-12-25

**실험 E1, E2, E3, E4, E6을 돌렸고 결과는 [result.md](result.md)에 있다.** 측정 중 기계 부하가 높아서 시간 값은 잡음이 크다. 비교 횟수는 정확하다. 단계의 정의는 [prd/07-milestones.md](prd/07-milestones.md)에 있다.

| 단계 | 내용 | 상태 |
|---|---|---|
| M0 | 문서와 의사결정 | 결정 44건 기록, 보류 1건 (저장소 라이선스) |
| M1 | 정렬 직접 구현 | 시작 전. 사용자가 직접 한다 |
| M2 | 뼈대 (빌드, 공통 ADT, 어댑터, 테스트 틀) | 끝남 |
| M3 | 데이터와 분포 | 끝남 |
| M4 | 단일 구조 (B+ 트리, 인덱스 리스트) | 구현과 테스트 끝남 |
| M5 | 단일 구조 측정 (E2, E4) | 측정함. 시간은 다시 잴 필요가 있다 |
| M6 | 핫/콜드 조합기 | 구현과 테스트 끝남 |
| M7 | 핫/콜드 측정 (E3, E6) | 측정함. 시간은 다시 잴 필요가 있다 |
| M8 | 정리 | 질문 Q1~Q5의 결론과 예측 P1~P5의 판정을 적음. 그래프는 아직 없음 |

## 다음 할 일
1. 다른 프로그램을 끈 상태에서 시간 다시 재기: `sh bench/run.sh all`
2. 그래프 그리기 ([prd/06-metrics.md](prd/06-metrics.md)의 목록)
3. 보류 항목 H01(저장소 라이선스) 정하기
4. M1: 정렬 직접 구현, 그 뒤 E5

## 빠르게 시작하기
필요한 것: C++20 컴파일러, CMake 3.20 이상, 파이썬 3 (데이터 준비에만).

```
# 1. 데이터 준비 (처음 한 번, 약 2~3분)
sh tools/setup_env.sh
tools/.venv/bin/python -I tools/prepare_data.py

# 2. 빌드와 테스트
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug -j 4
ctest --test-dir build/debug -j 4 --output-on-failure

# 3. 측정 흐름이 도는지 확인 (결과는 data/tmp/에 쓰고 실험 기록으로 치지 않는다)
sh bench/run.sh smoke

# 4. 실험
sh bench/run.sh all        # 또는 e1, e2, e3, e4, e6 하나씩
```

데이터가 없어도 2번은 된다. 테스트는 무작위 단어로 돌고, 실제 사전이 있으면 그것도 함께 쓴다.

## 코드 지도
모든 구조는 헤더 하나로 되어 있고 네임스페이스는 `wix`다. 처음 읽는다면 아래 순서를 권한다.

| 순서 | 파일 | 내용 |
|---|---|---|
| 1 | [src/wix/core.hpp](src/wix/core.hpp) | 번호, 8바이트 키 참조, 공유 문자열 저장소, 공통 비교 함수, 계수기 |
| 2 | [src/wix/dictionary.hpp](src/wix/dictionary.hpp) | 공통 ADT. 모든 구조가 지키는 약속이 맨 위 주석에 있다 |
| 3 | [src/wix/sorted_vector_dict.hpp](src/wix/sorted_vector_dict.hpp) | 가장 단순한 구현. ADT가 실제로 어떻게 생겼는지 보기 좋다 |
| 4 | [src/wix/indexed_list.hpp](src/wix/indexed_list.hpp) | 인덱스 리스트. 이중 연결 리스트 + 고정 위치 포인터 배열 |
| 5 | [src/wix/bplus_tree.hpp](src/wix/bplus_tree.hpp) | B+ 트리. 분할, 빌려오기, 병합, 일괄 적재 |
| 6 | [src/wix/hot_cold.hpp](src/wix/hot_cold.hpp) | 핫/콜드 조합기. 임의의 두 구조를 감싼다 |
| | [src/wix/map_dict.hpp](src/wix/map_dict.hpp), [src/wix/hash_dict.hpp](src/wix/hash_dict.hpp) | `std::map`, `std::unordered_map` 어댑터 |
| | [tests/test_support.hpp](tests/test_support.hpp) | 모든 구조에 똑같이 적용하는 테스트 묶음 |
| | [bench/bench_main.cpp](bench/bench_main.cpp), [bench/structures.hpp](bench/structures.hpp) | 측정 프로그램과 구조 이름 목록 |
| | [bench/run.sh](bench/run.sh) | 실험 실행 스크립트 |
| | [tools/](tools/README.md) | 데이터 준비 (파이썬) |

### 구조를 직접 만들어 보려면
1. `src/wix/<이름>.hpp`에 `dictionary.hpp`의 약속을 지키는 클래스를 만든다.
2. `tests/test_<이름>.cpp`에서 `wix::test::run_standard_suite<내구조>("이름")`을 부른다. 파일만 추가하면 CMake가 테스트로 잡는다.
3. 통과하면 `bench/structures.hpp`에 이름을 한 줄 등록한다. 그러면 측정 프로그램에서 고를 수 있다.

표준 묶음은 적재와 조회 대조, 무작위 삽입·삭제·조회 10만 회 대조, 불변식 확인(구조에 `check_invariants()`가 있으면)을 한다.

## 측정 프로그램
같은 소스에서 실행 파일 둘이 만들어진다. `wix_bench_time`은 시간을, `wix_bench_count`는 비교 횟수를 잰다. 세는 코드가 시간에 섞이지 않게 하려고 나눴다.

```
build/release/wix_bench_time --structure bplus32 \
    --dict data/processed/dict-50000.txt --tokens data/processed/book-moby-dick.tokens.txt

build/release/wix_bench_count --structure hc:sorted_vector:bplus32 \
    --dict data/processed/dict-50000.txt --tokens data/processed/book-moby-dick.tokens.txt \
    --hot data/processed/hot-norvig.txt --k 4096
```

| 구조 이름 | 뜻 |
|---|---|
| `map`, `hash`, `sorted_vector` | 라이브러리 어댑터 |
| `bplus<M>`, `bplus<M>_linear` | B+ 트리. M은 4, 8, 16, 32, 64, 128. `_linear`는 노드 안 선형 탐색 |
| `ilist_sqrt`, `ilist_log`, `ilist_fixed<G>` | 인덱스 리스트. 간격 √n, 인덱스 약 log₂n개, 고정 간격 G (1, 8, 16, 32, 64, 128, 256) |
| `hc:<핫>:<콜드>` | 핫/콜드 조합. 핫은 `map`, `hash`, `sorted_vector`, `bplus32` 중 하나, 콜드는 모든 단일 구조 |

결과는 CSV 한 줄이다. `--csv 파일`을 주면 그 파일 끝에 붙인다. 전체 옵션은 `--help`, 구조 목록은 `--list`로 본다.

## 실험
| 명령 | 실험 | 답하는 질문 |
|---|---|---|
| `sh bench/run.sh e1` | 분포 | Q1 단어 출현은 얼마나 쏠려 있는가 |
| `sh bench/run.sh e2` | 단일 구조 | Q4 어떤 구조가 가장 빠른가 |
| `sh bench/run.sh e4` | 구조 내부 값 | Q4 (B+ 트리 노드 크기, 리스트 간격) |
| `sh bench/run.sh e3` | 핫 크기 | Q2 효과가 있는가, Q3 어디가 적정한가 |
| `sh bench/run.sh e6` | 핫 집합 출처 | Q5 책과 무관한 자료로도 효과가 유지되는가 |

- 측정 전에 Release로 빌드하고 전체 테스트를 돌린다. 테스트가 실패하면 측정하지 않는다.
- 결과는 `results/<실험>-<날짜시각>.csv`에, 기계와 컴파일러와 코드 상태는 같은 이름의 `.conditions.txt`에 남는다.
- 실험의 정의는 [architect.md](architect.md) 6절에, 예측과 판정 기준은 [prd/02-predictions.md](prd/02-predictions.md)에 있다.

## 데이터
데이터 파일은 저장소에 들어 있지 않다. 위의 준비 명령이 원 출처에서 내려받아 `data/`에 만든다. 규칙은 [prd/04-data.md](prd/04-data.md), 도구 설명과 한계는 [tools/README.md](tools/README.md)에 있다.

| 용도 | 자료 | 조건 |
|---|---|---|
| 철자 목록 | [dwyl/english-words](https://github.com/dwyl/english-words)의 `words_alpha.txt` | 퍼블릭 도메인 (Unlicense) |
| 빈도 목록 (주) | [피터 노빅](https://norvig.com/ngrams/)의 `count_1w.txt` | 무료 공개. 데이터의 재배포 조건은 확인하지 못했다 |
| 빈도 목록 (비교) | [hermitdave/FrequencyWords](https://github.com/hermitdave/FrequencyWords)의 `en_50k.txt` | CC BY-SA 4.0 |
| 측정용 책 | [프로젝트 구텐베르크](https://www.gutenberg.org/)의 《모비 딕》(2701번), 《오만과 편견》(1342번) | 저작권 만료 |

- 기본 사전은 철자 목록과 노빅 목록에 둘 다 있는 단어 중 빈도 상위 5만 개다.
- 원형 복원은 파이썬 3.13.1, spaCy 3.8.21, `en_core_web_sm` 3.8.0으로 했다. 전체 판 목록은 `tools/requirements.txt`, 실행 기록은 `data/processed/MANIFEST.txt`에 있다.
- 가공한 단어 목록은 빈도 목록에서 파생된 것이므로 저장소에 올리지 않는다.

## 문서
| 파일 | 내용 |
|---|---|
| [prd/](prd/README.md) | 무엇을 왜 검증하는가. 질문, 예측, 범위, 데이터, 요구사항, 지표, 단계, 결정 기록 |
| [architect.md](architect.md) | ADT, 각 구조의 불변식, 실험 설계, 빌드 |
| [result.md](result.md) | 실험 결과 |
| [AGENTS.md](AGENTS.md) | AI 에이전트 작업 규칙 |
