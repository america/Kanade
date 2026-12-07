#!/usr/bin/env bash
# Kanade Android の APK を、Gradle を使わずに作る。
# 使い方: android/app/build-apk.sh [出力フォルダ]   (既定は build/android-app)
# 環境変数: ANDROID_HOME(既定 /opt/android-sdk)
#           ANDROID_BUILD_TOOLS(既定 $ANDROID_HOME/build-tools/36.0.0)
#           ANDROID_PLATFORM_JAR(既定 $ANDROID_HOME/platforms/android-36/android.jar)
#           ANDROID_NDK_HOME(既定 $ANDROID_HOME/ndk/27.2.12479018)
#           KANADE_KEYSTORE(既定 ~/.android/debug.keystore。パスワードは Android の既定値)
#           KANADE_UNSIGNED(1 にすると署名せず kanade-unsigned.apk を出力する。F-Droid 向け)
#           KANADE_VERSION_CODE(既定 2) / KANADE_VERSION_NAME(既定 0.1.1)
#           KANADE_MOZC_DATA(Mozc データ。既定は XDG_DATA_HOME/kanade/mozc、$HOME/.local/share/kanade/mozc)
# 端末に入れる: adb install -r <出力フォルダ>/kanade.apk
#
# APK の中身: lib/arm64-v8a/libkanade.so(無圧縮)・assets/{SKK-JISYO.L,mozc.bin,id.def,
# kanade-version.txt}・classes.dex。設計書 2.1。
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="${1:-$root/build/android-app}"
sdk="${ANDROID_HOME:-/opt/android-sdk}"
bt="${ANDROID_BUILD_TOOLS:-$sdk/build-tools/36.0.0}"
jar="${ANDROID_PLATFORM_JAR:-$sdk/platforms/android-36/android.jar}"
ndk="${ANDROID_NDK_HOME:-$sdk/ndk/27.2.12479018}"
keystore="${KANADE_KEYSTORE:-$HOME/.android/debug.keystore}"
unsigned="${KANADE_UNSIGNED:-0}"
version_code="${KANADE_VERSION_CODE:-2}"
version_name="${KANADE_VERSION_NAME:-0.1.1}"

needed_list=("$bt/aapt2" "$bt/d8" "$bt/zipalign" "$jar" "$ndk")
if [ "$unsigned" != "1" ]; then
    needed_list+=("$bt/apksigner" "$keystore")
fi
for needed in "${needed_list[@]}"; do
    if [ ! -e "$needed" ]; then
        echo "無い: $needed" >&2
        exit 1
    fi
done

# Mozc データの置き場所: KANADE_MOZC_DATA(空でなければ)→ XDG_DATA_HOME/kanade/mozc →
# $HOME/.local/share/kanade/mozc(src/main.cpp の決め方に合わせる)。
if [ -n "${KANADE_MOZC_DATA:-}" ]; then
    mozc="$KANADE_MOZC_DATA"
elif [ -n "${XDG_DATA_HOME:-}" ]; then
    mozc="$XDG_DATA_HOME/kanade/mozc"
else
    mozc="$HOME/.local/share/kanade/mozc"
fi

# mozc.bin の組み立てに要る 12 ファイル。boundary.def・segmenter.def は任意。
for name in id.def connection_single_column.txt \
            dictionary00.txt dictionary01.txt dictionary02.txt dictionary03.txt \
            dictionary04.txt dictionary05.txt dictionary06.txt dictionary07.txt \
            dictionary08.txt dictionary09.txt; do
    if [ ! -f "$mozc/$name" ]; then
        echo "Mozc データが無い: $mozc ($name が無い)" >&2
        exit 1
    fi
done

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/classes" "$work/dex" "$work/ndk" "$work/mozc" "$work/assets"

# ---- libkanade.so(NDK 27.2.12479018、arm64-v8a) ----
cmake -S "$root/android" -B "$work/ndk" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/ndk" -j "${JOBS:-4}"
strip="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"
"$strip" --strip-unneeded "$work/ndk/libkanade.so"

# ---- mozc.bin(元の Mozc データを汚さないよう、写しに対して組み立てる) ----
c++ -std=c++17 -O2 -I "$root/include" -o "$work/build_mozc_bin" \
    "$root/src/build_mozc_bin.cpp" "$root/src/MozcDataBin.cpp" "$root/src/BoundaryRules.cpp"
for name in id.def connection_single_column.txt boundary.def segmenter.def \
            dictionary00.txt dictionary01.txt dictionary02.txt dictionary03.txt \
            dictionary04.txt dictionary05.txt dictionary06.txt dictionary07.txt \
            dictionary08.txt dictionary09.txt; do
    if [ -f "$mozc/$name" ]; then
        cp "$mozc/$name" "$work/mozc/$name"
    fi
done
"$work/build_mozc_bin" "$work/mozc"

# ---- assets(SKK 辞書・mozc.bin・id.def・版ファイル) ----
cp "$root/data/SKK-JISYO.L" "$work/assets/SKK-JISYO.L"
cp "$root/data/en_words.txt" "$work/assets/en_words.txt"
cp "$work/mozc/mozc.bin" "$work/assets/mozc.bin"
cp "$mozc/id.def" "$work/assets/id.def"
python3 -I - "$work/assets" <<'PY'
import hashlib, os, sys
assets = sys.argv[1]
names = ["SKK-JISYO.L", "mozc.bin", "id.def"]
with open(os.path.join(assets, "kanade-version.txt"), "w", encoding="ascii") as out:
    for name in names:
        h = hashlib.sha256()
        with open(os.path.join(assets, name), "rb") as f:
            for chunk in iter(lambda: f.read(1024 * 1024), b""):
                h.update(chunk)
        out.write(h.hexdigest() + "\n")
PY

# ---- 資源とマニフェスト、assets(aapt2 link -A) ----
# minSdk は 26。DictionaryInstaller が辞書の書き出しに java.nio.file(API 26)を使うため
# (API 24/25 では NoClassDefFoundError になり、辞書を書き出せない)。ネイティブ側の
# ANDROID_PLATFORM は android-24 のままでよい(.so は API 26 以降で動く)。
"$bt/aapt2" compile --dir "$here/res" -o "$work/res.zip"
"$bt/aapt2" link -o "$work/unsigned.apk" -I "$jar" --manifest "$here/AndroidManifest.xml" \
    --min-sdk-version 26 --target-sdk-version 36 \
    --version-code "$version_code" --version-name "$version_name" \
    -A "$work/assets" "$work/res.zip"

# ---- Java と classes.dex ----
find "$here/src" -name '*.java' -print0 |
    xargs -0 javac --release 17 -encoding UTF-8 -classpath "$jar" -d "$work/classes"
find "$work/classes" -name '*.class' -print0 |
    xargs -0 "$bt/d8" --lib "$jar" --min-api 26 --output "$work/dex"
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1], "a").write(sys.argv[2], "classes.dex")' \
    "$work/unsigned.apk" "$work/dex/classes.dex"

# ---- libkanade.so を無圧縮(ZIP_STORED)で lib/arm64-v8a/ に足す ----
python3 -I -c '
import sys, zipfile
with zipfile.ZipFile(sys.argv[1], "a") as z:
    z.write(sys.argv[2], "lib/arm64-v8a/libkanade.so", compress_type=zipfile.ZIP_STORED)
' "$work/unsigned.apk" "$work/ndk/libkanade.so"

# ---- 整列(4KB 境界)と署名 ----
"$bt/zipalign" -p 4 "$work/unsigned.apk" "$work/aligned.apk"
if [ "$unsigned" = "1" ]; then
    cp "$work/aligned.apk" "$out/kanade-unsigned.apk"
    echo "作成: $out/kanade-unsigned.apk"
else
    "$bt/apksigner" sign --ks "$keystore" --ks-pass pass:android --key-pass pass:android \
        --out "$out/kanade.apk" "$work/aligned.apk"
    echo "作成: $out/kanade.apk"
fi
