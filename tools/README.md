# tools: 데이터 준비와 E1 분석

원본을 내려받아 사전, 책 토큰, 핫 목록을 만든다. 규칙은 [prd/04-data.md](../prd/04-data.md)에 있다.

## 파일
| 파일 | 하는 일 |
|---|---|
| `setup_env.sh` | `tools/.venv`에 가상환경을 만들고 `requirements.txt`의 고정 판을 설치한다 |
| `requirements.txt` | 고정 판 번호. 직접 쓰는 것은 spaCy와 `en_core_web_sm`이다 |
| `prepare_data.py` | 내려받기부터 `MANIFEST.txt`까지 전부 돌린다 |
| `e1_distribution.py` | 실험 E1의 계산 (토큰 수, 실패 비율, 엔트로피, c(k)). 표준 라이브러리만 쓴다 |

## 실행
저장소 루트에서 돌린다.

```
sh tools/setup_env.sh
tools/.venv/bin/python -I tools/prepare_data.py
```

- 전체는 이 기계에서 1분 40초쯤 걸린다. 대부분 노빅 목록 33만 단어의 원형 복원이다.
- 단계만 골라 돌릴 수 있다: `download`, `dicts`, `books`, `hot`, `oracle`, `manifest`.
  예: `tools/.venv/bin/python -I tools/prepare_data.py books oracle manifest`
- 이미 받은 원본은 다시 받지 않는다. 다시 받으려면 `data/raw/`의 해당 파일을 지운다. 가공 파일은 매번 새로 만든다.
- 같은 원본과 같은 판으로 돌리면 가공 파일의 SHA-256이 같다.

E1 계산 (실험을 시작할 때 돌린다):

```
tools/.venv/bin/python -I tools/e1_distribution.py \
    --book data/processed/book-moby-dick.tokens.txt \
    --dict data/processed/dict-50000.txt \
    --hot  data/processed/hot-norvig.txt
```

`--out`을 주지 않으면 `results/e1-<책>-<사전>-<핫>.csv`에 쓴다. 시험 삼아 돌릴 때는 `--out data/tmp/...`로 준다.

## 쓴 도구와 판 (요구사항 D7)
| 항목 | 판 |
|---|---|
| 파이썬 | 3.13.1 |
| spaCy | 3.8.21 |
| 모델 | `en_core_web_sm` 3.8.0 |

NLTK 대체는 쓰지 않았다. 실행할 때마다 `data/processed/MANIFEST.txt`에 파일별 줄 수, 크기, SHA-256과 설치된 모든 패키지의 판, 날짜를 남긴다.

## 산출 파일
| 파일 | 내용 |
|---|---|
| `data/raw/<출처>/` | 내려받은 원본 (`dwyl`, `norvig`, `hermitdave`, `gutenberg`) |
| `data/processed/dict-<크기>.txt` | 사전. 바이트 순서로 정렬, 중복 없음. 파일 이름의 크기는 실제 단어 수다 |
| `data/processed/book-<이름>.tokens.txt` | 책의 원형 토큰, 나온 순서대로 |
| `data/processed/hot-norvig.txt`, `hot-subtitles.txt` | 원형으로 합친 횟수의 내림차순 (같으면 바이트 순서). 37만 사전에 있는 단어만 |
| `data/processed/hot-oracle-<이름>.txt` | 책 자신의 빈도순 (같으면 바이트 순서). 37만 사전에 있는 단어만 |
| `data/processed/MANIFEST.txt` | 기록 |

모든 텍스트 파일은 한 줄에 단어 하나, LF 줄 끝, a~z만 들어 있다.

## 가공 방법의 세부
### 사전
- dwyl 목록과 노빅 목록에 둘 다 있는 단어를 노빅 파일 순서(빈도 내림차순)로 늘어놓고 앞에서 1만, 5만, 전체를 고른다. 이 단계에서는 원형 복원을 하지 않고 표면형 그대로 쓴다.

### 책
1. `*** START OF THE PROJECT GUTENBERG EBOOK ...` 줄과 `*** END OF ...` 줄 사이만 남긴다.
2. 빈 줄로 문단을 나누고 문단 안의 줄바꿈을 공백으로 바꾼다. 문단 하나를 spaCy 문서 하나로 넣는다.
3. 넣기 전에 글자 모양만 통일한다: 둥근 따옴표를 곧은 따옴표로, 줄표(—, –) 앞뒤에 공백, 기울임 표시 밑줄(`_word_`) 제거.
4. spaCy가 준 원형(`lemma_`)을 소문자로 바꾸고, a~z로만 된 것만 남긴다.

- spaCy 단계는 `tok2vec`, `tagger`, `attribute_ruler`, `lemmatizer`만 쓴다. `parser`와 `ner`는 원형에 영향이 없어서 뺐다. 그래서 문장 경계는 따로 나누지 않고, 품사는 문단 전체 문맥으로 붙는다.
- 줄임말은 spaCy가 나눈 대로다: `don't` → do, not. `he'll` → he, will. `it's` → it, be. 소유격 `'s`는 원형이 `'s`라서 a~z 조건에서 빠진다.
- 대명사는 spaCy의 원형을 따른다: me → i, him → he, them → they, us → we, her → she.

### 빈도 목록
1. 소문자로 바꾸고 a~z로만 된 단어만 남긴다.
2. 단어 하나를 토큰 하나짜리 문서로 만들어 같은 spaCy 파이프라인에 넣는다.
3. 같은 원형의 횟수를 합치고, 37만 사전에 있는 원형만 남겨 정렬한다.

- spaCy가 둘로 쪼개는 단어(cannot, gonna 등 수십 개)는 원형을 정할 수 없어서 표면형을 그대로 쓴다.

## 알려진 한계
- **빈도 목록은 문맥이 없다.** 단어가 홀로 있어서 품사 추정이 책보다 부정확하다. 예: data → datum, left → leave, better → well, united → unite. 책에서는 같은 단어가 문맥에 따라 다른 원형이 될 수 있으므로, 핫 목록의 순위와 책 토큰이 어긋나는 경우가 생긴다. 결과를 해석할 때 이 점을 적는다.
- 전부 대문자로 쓴 단어(장 제목 등)는 고유명사로 분류되어 원형으로 바뀌지 않는 경우가 있다 (`WHALES` → whales).
- 원형 복원기가 옛말이나 드문 말을 잘못 줄이는 경우가 있다 (methinks → methink, trowsers → trowser). 조회 실패로 잡힌다.
- 자막 목록(`en_50k.txt`)은 원본이 줄임말을 쪼개 놓아서 don, didn, doesn, ll, re 같은 조각이 단어로 들어 있다. dwyl 목록에 있는 조각은 `hot-subtitles.txt`에 남는다. 책 토큰에는 이런 조각이 나오지 않으므로 핫 자리만 차지한다.
- 노빅 목록과 dwyl 목록에는 한 글자 단어(s, t, e, c, x 등)가 들어 있고, 규칙대로 사전과 핫 목록에 남는다.
- 《오만과 편견》 1342번은 삽화판이다. `[Illustration: ...]` 설명글과 서문(세인츠버리)이 본문에 섞여 있고, 머리말·꼬리말만 빼는 규칙에 따라 그대로 남겼다.
- 구텐베르크 파일은 가끔 고쳐진다. 받은 파일의 SHA-256은 `MANIFEST.txt`에 있다.

## 안전
- 내려받은 파일은 `data/raw/`에만 두고 텍스트로만 읽는다. 실행하거나 import 하지 않는다.
- 파이썬은 `-I`(격리 모드)로 돌린다. 스크립트는 서로 import 하지 않고 각자 완결되어 있다.
- 내려받기는 표준 라이브러리 `urllib`으로 하고, HTTPS와 시간 제한(120초), 최소 크기 확인을 쓴다. User-Agent는 `ds-word-index-bench-data-prep`이고 개인 정보는 보내지 않는다.
