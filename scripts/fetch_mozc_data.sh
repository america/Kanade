#!/bin/sh
# Mozc の辞書・つながり表(文の変換用)と、文節の区切りの規則を取り出す。
#
# 使い方:
#   scripts/fetch_mozc_data.sh [置き場所]
# 置き場所を省略すると、次の順に決める:
#   $KANADE_MOZC_DATA、$XDG_DATA_HOME/kanade/mozc、$HOME/.local/share/kanade/mozc
#
# 置き場所に、同じ名前のファイルが既にあって、バイト数が合うときは、取り直さない。
# 取ったあと、バイト数を確かめる(合わなければ、失敗にして終わる。中途半端なファイルは残さない)。
set -eu

REPOSITORY="google/mozc"
COMMIT="1527a4cd1217cec4611cd4bc8d46f8c66ea79e6a"
BASE_URL="https://raw.githubusercontent.com/${REPOSITORY}/${COMMIT}"

if [ "$#" -ge 1 ] && [ -n "$1" ]; then
    DESTINATION="$1"
elif [ -n "${KANADE_MOZC_DATA:-}" ]; then
    DESTINATION="$KANADE_MOZC_DATA"
elif [ -n "${XDG_DATA_HOME:-}" ]; then
    DESTINATION="$XDG_DATA_HOME/kanade/mozc"
else
    DESTINATION="$HOME/.local/share/kanade/mozc"
fi

# 取得元(固定コミットの中のパス)と、正しいバイト数。置き場所には、ファイル名だけで置く。
# 12ファイルは src/data/dictionary_oss/、最後の2つ(文節の区切りの規則)は src/data/rules/ にある。
# バイト数の正本は、GitHub の tree API(固定コミット)の size。
FILES="src/data/dictionary_oss/id.def:151747
src/data/dictionary_oss/connection_single_column.txt:36428642
src/data/dictionary_oss/dictionary00.txt:7157174
src/data/dictionary_oss/dictionary01.txt:6428663
src/data/dictionary_oss/dictionary02.txt:6480134
src/data/dictionary_oss/dictionary03.txt:7434257
src/data/dictionary_oss/dictionary04.txt:5399172
src/data/dictionary_oss/dictionary05.txt:5316454
src/data/dictionary_oss/dictionary06.txt:5373350
src/data/dictionary_oss/dictionary07.txt:5315756
src/data/dictionary_oss/dictionary08.txt:4887114
src/data/dictionary_oss/dictionary09.txt:6690572
src/data/rules/boundary.def:25140
src/data/rules/segmenter.def:10128"

mkdir -p "$DESTINATION"

STATUS=0
printf '%s\n' "$FILES" | while IFS=: read -r RELPATH SIZE; do
    NAME="${RELPATH##*/}"
    URL="${BASE_URL}/${RELPATH}"
    if [ -f "${DESTINATION}/${NAME}" ]; then
        EXISTING=$(wc -c < "${DESTINATION}/${NAME}" | tr -d ' ')
        if [ "$EXISTING" = "$SIZE" ]; then
            printf 'スキップ: %s(既にあって、バイト数が合う)\n' "$NAME"
            continue
        fi
        printf 'やり直し: %s(既にあるが、バイト数が合わない: %s、期待 %s)\n' "$NAME" "$EXISTING" "$SIZE"
    fi
    printf '取得中: %s\n' "$NAME"
    if ! curl --fail --location --silent --show-error \
              --output "${DESTINATION}/${NAME}.part" "$URL"; then
        printf '失敗: %s を取れない (%s)\n' "$NAME" "$URL" >&2
        rm -f "${DESTINATION}/${NAME}.part"
        exit 1
    fi
    ACTUAL=$(wc -c < "${DESTINATION}/${NAME}.part" | tr -d ' ')
    if [ "$ACTUAL" != "$SIZE" ]; then
        printf '失敗: %s のバイト数が合わない(取得 %s、期待 %s)\n' "$NAME" "$ACTUAL" "$SIZE" >&2
        rm -f "${DESTINATION}/${NAME}.part"
        exit 1
    fi
    mv "${DESTINATION}/${NAME}.part" "${DESTINATION}/${NAME}"
done

printf '完了: %s に14ファイルがそろった(コミット %s)\n' "$DESTINATION" "$COMMIT"
