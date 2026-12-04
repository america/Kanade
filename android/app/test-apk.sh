#!/usr/bin/env bash
# build-apk.sh の受け入れ確認。一時フォルダと一時鍵だけを使い、リポジトリは変えない。
# 使い方: android/app/test-apk.sh
set -uo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
sdk="${ANDROID_HOME:-/opt/android-sdk}"
bt="$sdk/build-tools/36.0.0"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
passed=0
failed=0

check() { # check "名前" コマンド...
    local name="$1"
    shift
    if "$@" >"$tmp/check.log" 2>&1; then
        passed=$((passed + 1))
    else
        failed=$((failed + 1))
        echo "失敗: $name" >&2
        tail -5 "$tmp/check.log" >&2
    fi
}

# $1=SDK $2=鍵 $3=出力フォルダ $4=エラーに出るはずのパス
fails_with() {
    local log
    if log="$(ANDROID_HOME="$1" KANADE_KEYSTORE="$2" "$here/build-apk.sh" "$3" 2>&1)"; then
        return 1
    fi
    [[ $log == *"無い: $4"* && ! -e "$3/kanade.apk" ]]
}

keytool -genkeypair -keystore "$tmp/test.p12" -storepass android -keypass android \
    -alias test -keyalg RSA -keysize 2048 -validity 1 -dname CN=test >/dev/null 2>&1

apk="$tmp/out/kanade.apk"
check "ビルドが成功する" env KANADE_KEYSTORE="$tmp/test.p12" "$here/build-apk.sh" "$tmp/out"
check "署名が検証できる" "$bt/apksigner" verify "$apk"

"$bt/aapt2" dump badging "$apk" >"$tmp/badging" 2>&1
"$bt/aapt2" dump xmltree --file AndroidManifest.xml "$apk" >"$tmp/manifest" 2>&1
check "パッケージ名が dev.kanade.ime" grep -q "^package: name='dev.kanade.ime'" "$tmp/badging"
check "権限を要求しない" bash -c 'grep -q "^package:" "$1" && ! grep -q "^uses-permission" "$1"' _ "$tmp/badging"
check "IME のサービスがある" grep -q 'KanadeIme' "$tmp/manifest"
check "BIND_INPUT_METHOD で保護している" grep -q 'android.permission.BIND_INPUT_METHOD' "$tmp/manifest"
check "classes.dex がある" python3 -I -c \
    'import sys, zipfile; sys.exit("classes.dex" not in zipfile.ZipFile(sys.argv[1]).namelist())' "$apk"

# 異常系
check "鍵が無いと理由を出して失敗する" fails_with "$sdk" "$tmp/none.p12" "$tmp/bad1" "$tmp/none.p12"
check "SDK が無いと理由を出して失敗する" fails_with "$tmp/nosdk" "$tmp/test.p12" "$tmp/bad2" "$tmp/nosdk"

echo "APK の確認: 合格 $passed 件、失敗 $failed 件"
[ "$failed" -eq 0 ]
