#!/bin/sh
# 전처리용 가상환경을 tools/.venv 에 만들고 고정된 판의 패키지를 설치한다.
# 실행: sh tools/setup_env.sh   (다른 파이썬을 쓰려면 PYTHON=python3.13 sh tools/setup_env.sh)
set -eu

TOOLS_DIR=$(cd "$(dirname "$0")" && pwd)
PYTHON=${PYTHON:-python3}
VENV="$TOOLS_DIR/.venv"

if [ ! -x "$VENV/bin/python" ]; then
    echo "가상환경을 만든다: $VENV"
    "$PYTHON" -m venv "$VENV"
fi

"$VENV/bin/python" -m pip install --quiet --upgrade pip
"$VENV/bin/python" -m pip install --quiet -r "$TOOLS_DIR/requirements.txt"

# 설치 확인. -I 는 격리 모드다 (현재 폴더와 사용자 설정을 불러오지 않는다).
"$VENV/bin/python" -I -c '
import platform, spacy
nlp = spacy.load("en_core_web_sm")
print("파이썬", platform.python_version(), "/ spaCy", spacy.__version__, "/ en_core_web_sm", nlp.meta["version"])
'
echo "준비 끝. 다음: $VENV/bin/python -I $TOOLS_DIR/prepare_data.py"
