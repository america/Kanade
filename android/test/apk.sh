#!/usr/bin/env bash
# build-apk.sh の受け入れ確認(工程 01 設計)。一時フォルダと一時鍵だけを使い、リポジトリは変えない。
# 使い方: リポジトリの根から bash android/test/apk.sh
# 合格は終了コード 0、不合格は 0 以外。通信なし。HOME は空の一時フォルダにする。書き込みは mktemp の中だけ。
# 環境変数: ANDROID_HOME(既定 /opt/android-sdk)、KANADE_MOZC_DATA(実データ。必須)。
# 実データ(リポジトリの data/SKK-JISYO.L と、KANADE_MOZC_DATA の Mozc データ)だけを使い、ダミーで代えない。
set -uo pipefail

here="$(cd "$(dirname "$0")/../.." && pwd)"   # リポジトリの根
sdk="${ANDROID_HOME:-/opt/android-sdk}"
bt="$sdk/build-tools/36.0.0"
ndk="$sdk/ndk/27.2.12479018"
llvm_readelf="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"
mozc="${KANADE_MOZC_DATA:-}"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# 隔離: HOME と TMPDIR を、この一時フォルダの下の空の場所に向ける(keytool・javac・cmake が ~ を読まない)。
mkdir -p "$tmp/home" "$tmp/tmpdir"
export HOME="$tmp/home"
export TMPDIR="$tmp/tmpdir"

# Mozc データ(実データ)の有無を早めに確かめる。build_mozc_bin が要る 12 ファイル
# (id.def + connection_single_column.txt + dictionary00〜09.txt)を全部見る。
mozc_ok=1
if [ -z "$mozc" ]; then
    mozc_ok=0
else
    for f in id.def connection_single_column.txt dictionary00.txt dictionary01.txt \
             dictionary02.txt dictionary03.txt dictionary04.txt dictionary05.txt \
             dictionary06.txt dictionary07.txt dictionary08.txt dictionary09.txt; do
        [ -f "$mozc/$f" ] || { echo "Mozc データが足りません: $mozc/$f" >&2; mozc_ok=0; }
    done
fi
if [ "$mozc_ok" -eq 0 ]; then
    echo "KANADE_MOZC_DATA が無いか、Mozc データが足りません: ${mozc:-<未設定>}" >&2
    exit 1
fi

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

# $1=ANDROID_HOME $2=鍵 $3=KANADE_MOZC_DATA $4=出力フォルダ $5=エラーに出るはずの文字列
fails_with() {
    local log
    if log="$(ANDROID_HOME="$1" KANADE_KEYSTORE="$2" KANADE_MOZC_DATA="$3" HOME="$tmp/home" \
        "$here/android/app/build-apk.sh" "$4" 2>&1)"; then
        return 1
    fi
    [[ $log == *"$5"* && ! -e "$4/kanade.apk" ]]
}

keytool -genkeypair -keystore "$tmp/test.p12" -storepass android -keypass android \
    -alias test -keyalg RSA -keysize 2048 -validity 1 -dname CN=test >/dev/null 2>&1

# ---- 成功時のビルド(1 回だけ。NDK ビルド + mozc.bin の組み立てで時間が掛かる) ----
apk="$tmp/out/kanade.apk"
check "ビルドが成功する" env ANDROID_HOME="$sdk" KANADE_KEYSTORE="$tmp/test.p12" KANADE_MOZC_DATA="$mozc" \
    HOME="$tmp/home" "$here/android/app/build-apk.sh" "$tmp/out"

# ---- 署名と test-apk.sh が今確かめていること ----
check "署名が検証できる" "$bt/apksigner" verify "$apk"
"$bt/aapt2" dump badging "$apk" >"$tmp/badging" 2>&1
"$bt/aapt2" dump xmltree --file AndroidManifest.xml "$apk" >"$tmp/manifest" 2>&1
check "パッケージ名が dev.kanade.ime" grep -q "^package: name='dev.kanade.ime'" "$tmp/badging"
check "minSdkVersion が 26" grep -q "minSdkVersion:'26'" "$tmp/badging"
check "権限を要求しない" bash -c 'grep -q "^package:" "$1" && ! grep -q "^uses-permission" "$1"' _ "$tmp/badging"
check "IME のサービスがある" grep -q 'KanadeIme' "$tmp/manifest"
check "BIND_INPUT_METHOD で保護している" grep -q 'android.permission.BIND_INPUT_METHOD' "$tmp/manifest"
check "classes.dex がある" python3 -I -c \
    'import sys, zipfile; sys.exit("classes.dex" not in zipfile.ZipFile(sys.argv[1]).namelist())' "$apk"

# ---- APK の中のファイル ----
check "lib と assets と classes.dex が揃っている" python3 -I -c '
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
need = ["lib/arm64-v8a/libkanade.so", "assets/SKK-JISYO.L", "assets/mozc.bin",
        "assets/id.def", "assets/kanade-version.txt", "classes.dex"]
names = set(z.namelist())
missing = [n for n in need if n not in names]
if missing:
    print("足りない: " + " ".join(missing)); sys.exit(1)
if z.getinfo("lib/arm64-v8a/libkanade.so").compress_type != zipfile.ZIP_STORED:
    print("libkanade.so が無圧縮(ZIP_STORED)でない"); sys.exit(1)
' "$apk"
check "zipalign -p 4 で整列している" "$bt/zipalign" -c -p 4 "$apk"

# ---- 実データ(ダミーで代えない) ----
check "SKK-JISYO.L と id.def が実データと一致し、mozc.bin が実データ" python3 -I -c '
import sys, zipfile
apk, skk, iddef = sys.argv[1], sys.argv[2], sys.argv[3]
z = zipfile.ZipFile(apk)
if z.read("assets/SKK-JISYO.L") != open(skk, "rb").read():
    print("assets/SKK-JISYO.L がリポジトリの辞書と違う"); sys.exit(1)
if z.read("assets/id.def") != open(iddef, "rb").read():
    print("assets/id.def が Mozc データの id.def と違う"); sys.exit(1)
b = z.read("assets/mozc.bin")
if b[:8] != b"KANADEMZ" or len(b) < 10_000_000:
    print("assets/mozc.bin が実データでない(マジックまたは大きさ)"); sys.exit(1)
' "$apk" "$here/data/SKK-JISYO.L" "$mozc/id.def"

# kanade-version.txt の中身が、3 ファイル(SKK-JISYO.L・mozc.bin・id.def の順)の SHA-256(hex、小文字)を
# 1 行ずつ書いた 3 行であること(版の実体。空の版ファイルでも通らないようにする)。
check "kanade-version.txt が 3 ファイルの sha256" python3 -I -c '
import hashlib, sys, zipfile
apk = sys.argv[1]
z = zipfile.ZipFile(apk)
names = ["assets/SKK-JISYO.L", "assets/mozc.bin", "assets/id.def"]
expect = "".join(hashlib.sha256(z.read(n)).hexdigest() + "\n" for n in names)
got = z.read("assets/kanade-version.txt").decode("ascii")
if got != expect:
    print("kanade-version.txt が 3 ファイルの sha256 と一致しない"); sys.exit(1)
' "$apk"

# ---- libkanade.so が NDK の物 ----
mkdir -p "$tmp/lib"
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extract("lib/arm64-v8a/libkanade.so", sys.argv[2])' "$apk" "$tmp/lib"
so="$tmp/lib/lib/arm64-v8a/libkanade.so"
check "libkanade.so に JNI_OnLoad がある" bash -c '"$1" --dyn-syms "$2" 2>/dev/null | grep -q "JNI_OnLoad"' _ "$llvm_readelf" "$so"
check "libkanade.so の NEEDED が liblog/libm/libdl/libc だけ" python3 -I -c '
import re, subprocess, sys
out = subprocess.run([sys.argv[1], "-d", sys.argv[2]], capture_output=True, text=True).stdout
needed = sorted(re.findall(r"\(NEEDED\)\s+Shared library:\s+\[([^\]]+)\]", out))
expect = sorted(["liblog.so", "libm.so", "libdl.so", "libc.so"])
if needed != expect:
    print("NEEDED が違う: " + str(needed) + "(期待 " + str(expect) + ")"); sys.exit(1)
' "$llvm_readelf" "$so"

# ---- classes.dex のクラス ----
mkdir -p "$tmp/dex"
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extract("classes.dex", sys.argv[2])' "$apk" "$tmp/dex"
"$bt/dexdump" "$tmp/dex/classes.dex" >"$tmp/dexdump.txt" 2>&1 || true
check "classes.dex に KanadeJni がある" grep -q 'Ldev/kanade/ime/KanadeJni;' "$tmp/dexdump.txt"
check "classes.dex に KanadeOutput がある" grep -q 'Ldev/kanade/ime/KanadeOutput;' "$tmp/dexdump.txt"
check "classes.dex に DictionaryInstaller がある" grep -q 'Ldev/kanade/ime/DictionaryInstaller;' "$tmp/dexdump.txt"
check "classes.dex に KeyLayout がある" grep -q 'Ldev/kanade/ime/KeyLayout;' "$tmp/dexdump.txt"
check "classes.dex に FlickGesture がある" grep -q 'Ldev/kanade/ime/FlickGesture;' "$tmp/dexdump.txt"
check "classes.dex に Voicing がある" grep -q 'Ldev/kanade/ime/Voicing;' "$tmp/dexdump.txt"
check "classes.dex に InputRules がある" grep -q 'Ldev/kanade/ime/InputRules;' "$tmp/dexdump.txt"
check "classes.dex に KeyColors がある" grep -q 'Ldev/kanade/ime/KeyColors;' "$tmp/dexdump.txt"
check "classes.dex に KeyRepeat がある" grep -q 'Ldev/kanade/ime/KeyRepeat;' "$tmp/dexdump.txt"
check "classes.dex に CompositionTracker がある" grep -q 'Ldev/kanade/ime/CompositionTracker;' "$tmp/dexdump.txt"
check "classes.dex に PreviewMetrics がある" grep -q 'Ldev/kanade/ime/PreviewMetrics;' "$tmp/dexdump.txt"
check "classes.dex に LetterCase がある" grep -q 'Ldev/kanade/ime/LetterCase;' "$tmp/dexdump.txt"
check "classes.dex に EditorAction がある" grep -q 'Ldev/kanade/ime/EditorAction;' "$tmp/dexdump.txt"
check "classes.dex に NavigationAppearance がある" grep -q 'Ldev/kanade/ime/NavigationAppearance;' "$tmp/dexdump.txt"

# ---- native 6 つと KanadeOutput の 11 項目が kanade_jni.cpp と合う ----
# Java のソースを PC の javac でコンパイルし、javap -s -p で descriptor を見て、kanade_jni.cpp と突き合わせる。
mkdir -p "$tmp/classes"
javac --release 17 -encoding UTF-8 -d "$tmp/classes" \
    "$here/android/app/src/dev/kanade/ime/KanadeJni.java" \
    "$here/android/app/src/dev/kanade/ime/KanadeOutput.java"
javap -s -p -classpath "$tmp/classes" dev.kanade.ime.KanadeJni >"$tmp/kanadejni.javap"
javap -s -p -classpath "$tmp/classes" dev.kanade.ime.KanadeOutput >"$tmp/kanadeoutput.javap"

cat >"$tmp/check_contract.py" <<'PY'
import re, sys
cpp_path, javap_jni, javap_out = sys.argv[1], sys.argv[2], sys.argv[3]
cpp = open(cpp_path, encoding="utf-8").read()
jni = open(javap_jni, encoding="utf-8").read()
out = open(javap_out, encoding="utf-8").read()

# native メソッド: (名前, JNI シグネチャ)。kanade_jni.cpp:459-470 の RegisterNatives。
natives = [
    ("nativeInitialize", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z"),
    ("nativeConvert", "(Ljava/lang/String;)[Ljava/lang/String;"),
    ("nativeReset", "()V"),
    ("nativeSetSensitive", "(Z)V"),
    ("nativeProcessKey", "(ILjava/lang/String;IZ)Ldev/kanade/ime/KanadeOutput;"),
    ("nativeSelectSuggestion", "(I)Ldev/kanade/ime/KanadeOutput;"),
]
# KanadeOutput の項目: (名前, 書き込むセッター, 型 descriptor)。kanade_jni.cpp:360-369。
# セッターは setBoolean→Z, setInt→I, setString→Ljava/lang/String;, setStringArray→[Ljava/lang/String;。
fields = [
    ("consumed", "setBoolean", "Z"),
    ("committed", "setString", "Ljava/lang/String;"),
    ("preedit", "setString", "Ljava/lang/String;"),
    ("cursorByte", "setInt", "I"),
    ("segments", "setStringArray", "[Ljava/lang/String;"),
    ("focusedSegment", "setInt", "I"),
    ("candidates", "setStringArray", "[Ljava/lang/String;"),
    ("selectedIndex", "setInt", "I"),
    ("totalCandidates", "setInt", "I"),
    ("positionText", "setString", "Ljava/lang/String;"),
    ("suggestions", "setStringArray", "[Ljava/lang/String;"),
]

# javap -s -p の出力で、宣言の直後の "descriptor: <sig>" を「名前と組」で照合する。
# (単に descriptor が「どこかに」あるかを見ると、既定コンストラクタや toString の ()V と混ざり、
#  int と boolean の区別も付かない。ここでは名前→descriptor を結び付ける。)
def method_has(text, name, sig):
    return re.search(r"\b" + re.escape(name) + r"\s*\([^)]*\)\s*;\s*\n\s*descriptor:\s*"
                     + re.escape(sig) + r"\s*$", text, re.MULTILINE) is not None

def field_has(text, name, sig):
    return re.search(r"\b" + re.escape(name) + r"\s*;\s*\n\s*descriptor:\s*"
                     + re.escape(sig) + r"\s*$", text, re.MULTILINE) is not None

ok = True
for name, sig in natives:
    if '"%s", "%s"' % (name, sig) not in cpp:
        print("kanade_jni.cpp に RegisterNatives が無い: %s %s" % (name, sig)); ok = False
    if not method_has(jni, name, sig):
        print("KanadeJni の native %s が無いか descriptor が違う: %s" % (name, sig)); ok = False
for name, setter, sig in fields:
    if not re.search(setter + r"\s*\(\s*\"" + name + r"\"", cpp):
        print("kanade_jni.cpp に %s への書き込み(%s)が無い" % (name, setter)); ok = False
    if not field_has(out, name, sig):
        print("KanadeOutput の %s が無いか型が違う: %s" % (name, sig)); ok = False

# KanadeOutput には引数なしコンストラクタ(public な既定)が要る
# (NewKanadeOutput が GetMethodID(clazz, "<init>", "()V") で作る。kanade_jni.cpp:306)。
if re.search(r"KanadeOutput\(\)\s*;\s*\n\s*descriptor:\s*\(\)V\s*$", out, re.MULTILINE) is None:
    print("KanadeOutput に引数なしコンストラクタ(descriptor: ()V)が無い"); ok = False
sys.exit(0 if ok else 1)
PY
check "native 6 つと KanadeOutput の 11 項目が kanade_jni.cpp と合う" \
    python3 -I "$tmp/check_contract.py" "$here/android/jni/kanade_jni.cpp" "$tmp/kanadejni.javap" "$tmp/kanadeoutput.javap"

# ---- 書き出しの処理(PC の Java。途中で止まった・2 回目・辞書の更新) ----
# DictionaryInstaller.java が android.* に依存しないことの実証(PC の javac でコンパイル)。
check "DictionaryInstaller が Android API を使わない" bash -c '! grep -q "import android" "$1"' _ "$here/android/app/src/dev/kanade/ime/DictionaryInstaller.java"

cat >"$tmp/InstallerHarness.java" <<'JAVA'
import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.LinkedHashMap;
import java.util.Map;

public class InstallerHarness {
    static final class MapSource implements dev.kanade.ime.DictionaryInstaller.Source {
        final Map<String, byte[]> files;
        MapSource(Map<String, byte[]> files) { this.files = files; }
        public InputStream open(String name) throws IOException {
            byte[] b = files.get(name);
            if (b == null) throw new FileNotFoundException(name);
            return new ByteArrayInputStream(b);
        }
    }

    // failOn の名前のファイルを、数バイト返してから IOException を投げる「途中で止まる」源。
    static final class FailingSource implements dev.kanade.ime.DictionaryInstaller.Source {
        final Map<String, byte[]> files;
        final String failOn;
        FailingSource(Map<String, byte[]> files, String failOn) { this.files = files; this.failOn = failOn; }
        public InputStream open(String name) throws IOException {
            if (name.equals(failOn)) {
                return new InputStream() {
                    int n = 0;
                    public int read() throws IOException {
                        if (n++ < 4) return 'X';
                        throw new IOException("途中で止まった(テスト)");
                    }
                };
            }
            byte[] b = files.get(name);
            if (b == null) throw new FileNotFoundException(name);
            return new ByteArrayInputStream(b);
        }
    }

    static Map<String, byte[]> dict(String skk, String bin, String id) {
        Map<String, byte[]> m = new LinkedHashMap<>();
        m.put("SKK-JISYO.L", skk.getBytes(StandardCharsets.UTF_8));
        m.put("mozc.bin", bin.getBytes(StandardCharsets.UTF_8));
        m.put("id.def", id.getBytes(StandardCharsets.UTF_8));
        return m;
    }

    static String read(File f) throws IOException {
        return new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8);
    }

    public static void main(String[] args) throws Exception {
        dev.kanade.ime.DictionaryInstaller.Source src1 = new MapSource(dict("SKKa", "bin_a", "id_a"));
        File target = new File(args[0], "dict");

        // 初回
        if (!dev.kanade.ime.DictionaryInstaller.install(target, "v1", src1))
            throw new AssertionError("初回は true のはず");
        if (!"SKKa".equals(read(new File(target, "SKK-JISYO.L"))))
            throw new AssertionError("SKK-JISYO.L を書き出していない");
        if (!"v1".equals(read(new File(target, "kanade-version.txt"))))
            throw new AssertionError("版ファイルを書き出していない");

        // 2 回目は何もしない
        long mtime = new File(target, "SKK-JISYO.L").lastModified();
        Thread.sleep(1100); // タイムスタンプの粒度対策
        if (dev.kanade.ime.DictionaryInstaller.install(target, "v1", src1))
            throw new AssertionError("2 回目は false のはず");
        if (new File(target, "SKK-JISYO.L").lastModified() != mtime)
            throw new AssertionError("2 回目で書き直した");

        // 前回の途中止まりの残骸(.part と中途半端な辞書 + 版ファイル無し)からの再導入
        Files.write(new File(target, "mozc.bin.part").toPath(), "broken".getBytes(StandardCharsets.UTF_8));
        Files.write(new File(target, "id.def").toPath(), "trunc".getBytes(StandardCharsets.UTF_8));
        Files.delete(new File(target, "kanade-version.txt").toPath()); // 版を消して「未導入」にする
        if (!dev.kanade.ime.DictionaryInstaller.install(target, "v1", src1))
            throw new AssertionError("残骸のあとの再導入は true のはず");
        if (!"bin_a".equals(read(new File(target, "mozc.bin"))))
            throw new AssertionError("mozc.bin が直っていない");
        if (!"id_a".equals(read(new File(target, "id.def"))))
            throw new AssertionError("id.def が直っていない");
        if (new File(target, "mozc.bin.part").exists())
            throw new AssertionError(".part が残っている");

        // install が「途中で IOException を投げた」とき: .part を消し、既存の辞書と版は触らない。
        dev.kanade.ime.DictionaryInstaller.Source failing =
            new FailingSource(dict("SKKn", "bin_n", "id_n"), "mozc.bin");
        boolean threw = false;
        try {
            dev.kanade.ime.DictionaryInstaller.install(target, "v2", failing);
        } catch (IOException e) {
            threw = true;
        }
        if (!threw)
            throw new AssertionError("途中で止まる源で IOException が起きなかった");
        if (!"SKKa".equals(read(new File(target, "SKK-JISYO.L"))))
            throw new AssertionError("失敗で既存の SKK-JISYO.L を触った");
        if (!"bin_a".equals(read(new File(target, "mozc.bin"))))
            throw new AssertionError("失敗で既存の mozc.bin を触った");
        if (!"v1".equals(read(new File(target, "kanade-version.txt"))))
            throw new AssertionError("失敗で版ファイルを書き換えた(最後に書くはず)");
        for (File f : target.listFiles()) {
            if (f.getName().endsWith(".part"))
                throw new AssertionError("失敗で .part が残っている: " + f.getName());
        }

        // 辞書の更新(版を変える)
        dev.kanade.ime.DictionaryInstaller.Source src2 = new MapSource(dict("SKKb", "bin_b", "id_b"));
        if (!dev.kanade.ime.DictionaryInstaller.install(target, "v2", src2))
            throw new AssertionError("更新は true のはず");
        if (!"SKKb".equals(read(new File(target, "SKK-JISYO.L"))))
            throw new AssertionError("更新で書き直していない");
        if (!"v2".equals(read(new File(target, "kanade-version.txt"))))
            throw new AssertionError("更新で版が変わらない");

        System.out.println("書き出しの処理: 合格");
    }
}
JAVA
check "DictionaryInstaller が PC の javac でコンパイルできる(Android API を使わない)" \
    javac -encoding UTF-8 -d "$tmp/classes" \
    "$here/android/app/src/dev/kanade/ime/DictionaryInstaller.java" \
    "$tmp/InstallerHarness.java"
check "書き出しの処理(途中で止まった・2 回目・辞書の更新)" \
    java -Djava.io.tmpdir="$tmp/tmpdir" -cp "$tmp/classes" InstallerHarness "$tmp/tmpdir"

# ---- かなの 12 キーの、Android API を使わない 11 クラス(PC の Java) ----
# 指の動きから文字を決める処理・キーの文字の表と配置・濁点の切り替え・画面の判定・右下のキー・
# ナビゲーションバーの判定は、Android の API を使わないクラスに分け、PC の javac/java でテストする
# (DictionaryInstaller と同じ形)。
check "KeyLayout・FlickGesture・Voicing・InputRules・KeyColors・KeyRepeat・CompositionTracker・PreviewMetrics・LetterCase・EditorAction・NavigationAppearance が Android API を使わない" bash -c \
    '! grep -q "import android" "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}" "${11}"' _ \
    "$here/android/app/src/dev/kanade/ime/KeyLayout.java" \
    "$here/android/app/src/dev/kanade/ime/FlickGesture.java" \
    "$here/android/app/src/dev/kanade/ime/Voicing.java" \
    "$here/android/app/src/dev/kanade/ime/InputRules.java" \
    "$here/android/app/src/dev/kanade/ime/KeyColors.java" \
    "$here/android/app/src/dev/kanade/ime/KeyRepeat.java" \
    "$here/android/app/src/dev/kanade/ime/CompositionTracker.java" \
    "$here/android/app/src/dev/kanade/ime/PreviewMetrics.java" \
    "$here/android/app/src/dev/kanade/ime/LetterCase.java" \
    "$here/android/app/src/dev/kanade/ime/EditorAction.java" \
    "$here/android/app/src/dev/kanade/ime/NavigationAppearance.java"

cat >"$tmp/FlickHarness.java" <<'JAVA'
public class FlickHarness {
    static void eq(String got, String want, String what) {
        if ((got == null && want != null) || (got != null && !got.equals(want)))
            throw new AssertionError(what + ": 期待 " + want + "、実際 " + got);
    }

    static void drop(dev.kanade.ime.CompositionTracker t, int start, boolean want, String what) {
        if (t.onSelection(start) != want)
            throw new AssertionError(what + ": 期待 " + want);
    }

    static void range(String[] segments, int focused, int[] want) {
        int[] got = dev.kanade.ime.InputRules.focusedRange(segments, focused);
        if (!java.util.Arrays.equals(got, want))
            throw new AssertionError("focusedRange(" + java.util.Arrays.toString(segments) + ", " + focused
                    + "): 期待 " + java.util.Arrays.toString(want) + "、実際 " + java.util.Arrays.toString(got));
    }

    public static void main(String[] args) {
        // KeyLayout の表(タップ・左・上・右・下の順。無い方向は null)。
        String[][] expect = {
            {"あ", "い", "う", "え", "お"},
            {"か", "き", "く", "け", "こ"},
            {"さ", "し", "す", "せ", "そ"},
            {"た", "ち", "つ", "て", "と"},
            {"な", "に", "ぬ", "ね", "の"},
            {"は", "ひ", "ふ", "へ", "ほ"},
            {"ま", "み", "む", "め", "も"},
            {"や", "「", "ゆ", "」", "よ"},   // 行 7 = や行(画面の 3 行目の真ん中)
            {"ら", "り", "る", "れ", "ろ"},   // 行 8 = ら行(画面の 3 行目の右)
            {"わ", "を", "ん", "ー", "〜"},
            {"、", "。", "？", "！", "…"},
        };
        for (int k = 0; k < expect.length; k++) {
            for (int d = 0; d < 5; d++) {
                eq(dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.KANA, k, d),
                   expect[k][d], "KeyLayout[" + k + "][" + d + "]");
            }
        }
        // isPunctuation: 、。？！…「」 だけ true。
        String[] punct = {"、", "。", "？", "！", "…", "「", "」"};
        String[] kana = {"あ", "か", "や", "わ", "ー", "〜", "ん", "を", "つ"};
        for (String c : punct) {
            if (!dev.kanade.ime.KeyLayout.isPunctuation(c))
                throw new AssertionError(c + " は句読点のはず");
        }
        for (String c : kana) {
            if (dev.kanade.ime.KeyLayout.isPunctuation(c))
                throw new AssertionError(c + " は句読点でないはず");
        }
        // charAt の範囲外(key・方向が表の外)は null。
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.KANA, 0, 5) != null)
            throw new AssertionError("charAt(0, 5) は null のはず(方向が範囲外)");
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.KANA, 11, 0) != null)
            throw new AssertionError("charAt(11, 0) は null のはず(キーが範囲外)");
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.KANA, -1, 0) != null)
            throw new AssertionError("charAt(-1, 0) は null のはず(キーが負)");
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.KANA, 0, -1) != null)
            throw new AssertionError("charAt(0, -1) は null のはず(方向が負)");

        // FlickGesture の方向(0=タップ, 1=左, 2=上, 3=右, 4=下)。
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 0, 0, 10) != 0)
            throw new AssertionError("タップ(動かない)が 0 でない");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, -50, 0, 10) != 1)
            throw new AssertionError("左が 1 でない");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 0, -50, 10) != 2)
            throw new AssertionError("上が 2 でない");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 50, 0, 10) != 3)
            throw new AssertionError("右が 3 でない");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 0, 50, 10) != 4)
            throw new AssertionError("下が 4 でない");
        // 斜めは、より遠い軸(|dx| と |dy| の大きい方)を選ぶ。
        if (dev.kanade.ime.FlickGesture.direction(0, 0, -60, -10, 10) != 1)
            throw new AssertionError("斜め(左が遠い)が 1 でない");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, -10, -60, 10) != 2)
            throw new AssertionError("斜め(上が遠い)が 2 でない");
        // 距離が threshold ちょうどはフリック(「未満」でない)、未満はタップ。
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 10, 0, 10) != 3)
            throw new AssertionError("距離 == threshold はフリック(右)のはず");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 9, 0, 10) != 0)
            throw new AssertionError("距離 < threshold はタップのはず");
        // 斜めで |dx| == |dy| の同点は、左右を優先する(決めた点)。
        if (dev.kanade.ime.FlickGesture.direction(0, 0, -50, -50, 10) != 1)
            throw new AssertionError("同点(|dx|==|dy|)は左(左右優先)のはず");
        if (dev.kanade.ime.FlickGesture.direction(0, 0, 50, 50, 10) != 3)
            throw new AssertionError("同点(|dx|==|dy|)は右(左右優先)のはず");

        // Voicing の回り方(Mozc notouch-hiragana.tsv の「*」行の全体。65 組。指示 1. の例を含む)。
        String[][] voicing = {
            {"あ", "ぁ"}, {"ぁ", "あ"},
            {"い", "ぃ"}, {"ぃ", "い"},
            {"う", "ぅ"}, {"ぅ", "ゔ"}, {"ゔ", "う"},
            {"え", "ぇ"}, {"ぇ", "え"},
            {"お", "ぉ"}, {"ぉ", "お"},
            {"か", "が"}, {"が", "か"},
            {"き", "ぎ"}, {"ぎ", "き"},
            {"く", "ぐ"}, {"ぐ", "く"},
            {"け", "げ"}, {"げ", "け"},
            {"こ", "ご"}, {"ご", "こ"},
            {"さ", "ざ"}, {"ざ", "さ"},
            {"し", "じ"}, {"じ", "し"},
            {"す", "ず"}, {"ず", "す"},
            {"せ", "ぜ"}, {"ぜ", "せ"},
            {"そ", "ぞ"}, {"ぞ", "そ"},
            {"た", "だ"}, {"だ", "た"},
            {"ち", "ぢ"}, {"ぢ", "ち"},
            {"つ", "っ"}, {"っ", "づ"}, {"づ", "つ"},
            {"て", "で"}, {"で", "て"},
            {"と", "ど"}, {"ど", "と"},
            {"は", "ば"}, {"ば", "ぱ"}, {"ぱ", "は"},
            {"ひ", "び"}, {"び", "ぴ"}, {"ぴ", "ひ"},
            {"ふ", "ぶ"}, {"ぶ", "ぷ"}, {"ぷ", "ふ"},
            {"へ", "べ"}, {"べ", "ぺ"}, {"ぺ", "へ"},
            {"ほ", "ぼ"}, {"ぼ", "ぽ"}, {"ぽ", "ほ"},
            {"や", "ゃ"}, {"ゃ", "や"},
            {"ゆ", "ゅ"}, {"ゅ", "ゆ"},
            {"よ", "ょ"}, {"ょ", "よ"},
            {"わ", "ゎ"}, {"ゎ", "わ"},
        };
        for (String[] pair : voicing) {
            eq(dev.kanade.ime.Voicing.next(pair[0]), pair[1], pair[0] + "→" + pair[1]);
        }
        // 切り替えられない文字は null(ん・ー・を・句読点・な行・ま行・ら行)。
        String[] noVoicing = {
            "ん", "ー", "を",
            "、", "。", "？", "！", "「", "」",
            "な", "に", "ぬ", "ね", "の",
            "ま", "み", "む", "め", "も",
            "ら", "り", "る", "れ", "ろ",
        };
        for (String c : noVoicing) {
            eq(dev.kanade.ime.Voicing.next(c), null, c);
        }

        // カーソル直前の文字の切り替え(cursorByte は UTF-8 のバイト位置。かなは 3 バイト)。
        eq(dev.kanade.ime.Voicing.nextCharBeforeCursor("かき", 3), "が", "かき(カーソル 3)");
        eq(dev.kanade.ime.Voicing.nextCharBeforeCursor("かき", 6), "ぎ", "かき(カーソル 6)");
        eq(dev.kanade.ime.Voicing.nextCharBeforeCursor("かき", 0), null, "かき(先頭)");
        eq(dev.kanade.ime.Voicing.nextCharBeforeCursor("", 0), null, "空");
        eq(dev.kanade.ime.Voicing.nextCharBeforeCursor("かき", 9), null, "かき(範囲外)");

        // 画面の配置(4 行 × 5 列)。中の 3 列が文字(4 行目は 小・わ・、)、左右の列が機能キー。
        // 左下(4 行 0 列)には、かなと英字を切り替えるキー「ABC」を置く(英字の入力の段)。
        String[][] grid = {
            {"", "あ", "か", "さ", "削除"},
            {"←", "た", "な", "は", "→"},
            {"123", "ま", "や", "ら", "空白\n変換"},
            {"ABC", "゛゜小", "わ", "、", "確定\n改行"},
        };
        int[][] index = {
            {-1, 0, 1, 2, -1},
            {-1, 3, 4, 5, -1},
            {-1, 6, 7, 8, -1},
            {-1, -1, 9, 10, -1},
        };
        for (int r = 0; r < grid.length; r++) {
            for (int c = 0; c < grid[r].length; c++) {
                eq(dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.KANA, r, c),
                   grid[r][c], "gridLabel(" + r + ", " + c + ")");
                if (dev.kanade.ime.KeyLayout.keyIndexAt(r, c) != index[r][c])
                    throw new AssertionError("keyIndexAt(" + r + ", " + c + ") が " + index[r][c] + " でない");
            }
        }
        for (int[] p : new int[][] {{-1, 0}, {0, -1}, {4, 0}, {0, 5}}) {
            eq(dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.KANA, p[0], p[1]), null,
               "gridLabel の範囲外");
            if (dev.kanade.ime.KeyLayout.keyIndexAt(p[0], p[1]) != -1)
                throw new AssertionError("keyIndexAt の範囲外が -1 でない");
        }

        // 画面の位置(行・列)ごとに、キーに書いた文字(gridLabel)と、そのキーのタップで出る文字
        // (keyIndexAt → charAt)が同じこと。前の段の不具合(や行とら行の入れ替わり)を、位置で固定する。
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 5; c++) {
                int k = dev.kanade.ime.KeyLayout.keyIndexAt(r, c);
                String label = dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.KANA, r, c);
                if (k < 0) {
                    continue;  // 機能キー・空きは、タップで文字を出さない
                }
                for (int d = 0; d < 5; d++) {
                    eq(dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.KANA, k, d),
                       expect[k][d], "位置(" + r + "," + c + ")の" + d + "方向");
                }
                eq(label, expect[k][0], "位置(" + r + "," + c + ")のラベルとタップ");
            }
        }

        // パスワードの欄(値は android.text.InputType。1=文字の欄、2=数字の欄)。
        // 0x81=パスワード、0x91=見えるパスワード、0xe1=Web のパスワード、0x12=数字のパスワード。
        // 最後の 2 つは、複数行・符号付きの旗が付いた場合。
        for (int t : new int[] {0x81, 0x91, 0xe1, 0x12, 0x20081, 0x1012}) {
            if (!dev.kanade.ime.InputRules.isPassword(t))
                throw new AssertionError("パスワードの欄のはず: 0x" + Integer.toHexString(t));
        }
        // 0x11=URL の欄(種別の値は数字のパスワードと同じ 16)、0x21・0xd1=メール、0x01=文字、0x02=数字、0=指定なし。
        for (int t : new int[] {0x11, 0x21, 0xd1, 0x01, 0x02, 0x00}) {
            if (dev.kanade.ime.InputRules.isPassword(t))
                throw new AssertionError("パスワードの欄でないはず: 0x" + Integer.toHexString(t));
        }

        // モード。
        if (dev.kanade.ime.InputRules.IDLE != 0 || dev.kanade.ime.InputRules.COMPOSING != 1
                || dev.kanade.ime.InputRules.CANDIDATES != 2)
            throw new AssertionError("モードの定数が 0・1・2 でない");
        if (dev.kanade.ime.InputRules.modeOf(new String[0], "") != 0)
            throw new AssertionError("空は IDLE のはず");
        if (dev.kanade.ime.InputRules.modeOf(null, null) != 0)
            throw new AssertionError("null は IDLE のはず");
        if (dev.kanade.ime.InputRules.modeOf(new String[0], "ねこ") != 1)
            throw new AssertionError("preedit だけなら COMPOSING のはず");
        if (dev.kanade.ime.InputRules.modeOf(new String[] {"猫"}, "猫") != 2)
            throw new AssertionError("segments があれば CANDIDATES のはず");

        // 打ちかけの下線の外へ動いたか(引数は 選択の始まり・終わり、下線の始まり・終わり)。
        int[][] inside = {{5, 5, 0, 5}, {3, 3, 0, 5}, {0, 0, 0, 5}, {7, 7, -1, -1}};
        for (int[] a : inside) {
            if (dev.kanade.ime.InputRules.movedOutsideComposing(a[0], a[1], a[2], a[3]))
                throw new AssertionError("外でないはず: " + java.util.Arrays.toString(a));
        }
        int[][] outside = {{8, 8, 0, 5}, {1, 1, 2, 5}, {3, 8, 0, 5}};
        for (int[] a : outside) {
            if (!dev.kanade.ime.InputRules.movedOutsideComposing(a[0], a[1], a[2], a[3]))
                throw new AssertionError("外のはず: " + java.util.Arrays.toString(a));
        }

        // 欄が打ちかけを捨てたかの判定。通知(candidatesStart)と反映の順番ごとに確かめる。
        // -1 は「欄に打ちかけが無い」、0 以上は「ある」。true は「捨てられた」。
        dev.kanade.ime.CompositionTracker t = new dev.kanade.ime.CompositionTracker();
        drop(t, -1, false, "何も打っていないときの -1");
        // a. 打ちかけを反映した直後の -1(直前の確定の、遅れた通知)。
        t.applied(false, true);
        drop(t, -1, false, "a. 欄が一度も通知していない打ちかけは捨てない");
        // b. 欄が打ちかけを通知したあとの -1 は、捨てられた。1 回だけ。
        drop(t, 0, false, "b. 打ちかけの通知");
        drop(t, -1, true, "b. 通知のあとの -1");
        drop(t, -1, false, "b. 2 回目の -1");
        // c. 確定して打ちかけが空になったあとの -1。
        t.applied(false, true);
        drop(t, 0, false, "c. 打ちかけの通知");
        t.applied(true, false);
        drop(t, -1, false, "c. 確定のあとの -1");
        // 削除で打ちかけが空になったあとの -1。
        t.applied(false, true);
        drop(t, 0, false, "削除. 打ちかけの通知");
        t.applied(false, false);
        drop(t, -1, false, "削除して空になったあとの -1");
        // d. 変換中に次の字を打つ(確定と新しい打ちかけが同時)。確定の通知の -1 では捨てない。
        t.applied(false, true);
        drop(t, 0, false, "d. 打ちかけの通知");
        t.applied(true, true);
        drop(t, -1, false, "d. 確定の直後の -1");
        drop(t, 2, false, "d. 新しい打ちかけの通知");
        drop(t, -1, true, "d. 新しい打ちかけが捨てられた");
        // e. 続きの文字を打っても、通知を受けた印は残る。
        t.applied(false, true);
        drop(t, 0, false, "e. 打ちかけの通知");
        t.applied(false, true);
        drop(t, 0, false, "e. 続きの通知");
        drop(t, -1, true, "e. 捨てられた");
        // f. 欄が変わった(reset)あとの -1。
        t.applied(false, true);
        drop(t, 0, false, "f. 打ちかけの通知");
        t.reset();
        drop(t, -1, false, "f. reset のあとの -1");

        // フリックのプレビュー(3 × 3 マス)はキーの中心に置く。一番上の段でも欠けない大きさ。
        if (dev.kanade.ime.PreviewMetrics.CELL_DP * 3
                > dev.kanade.ime.PreviewMetrics.KEY_HEIGHT_DP
                    + 2 * dev.kanade.ime.PreviewMetrics.TOP_SPACE_DP)
            throw new AssertionError("プレビューが一番上の段で欠ける大きさ");
        if (dev.kanade.ime.PreviewMetrics.CELL_DP < 32)
            throw new AssertionError("プレビューの 1 マスが小さすぎる");
        if (dev.kanade.ime.PreviewMetrics.KEY_HEIGHT_DP != 64)
            throw new AssertionError("キーの高さが 64dp でない");
        if (dev.kanade.ime.PreviewMetrics.clampOrigin(150f, 108f, 300f) != 96f)
            throw new AssertionError("通常位置のプレビュー座標がずれている");
        if (dev.kanade.ime.PreviewMetrics.clampOrigin(20f, 108f, 300f) != 0f)
            throw new AssertionError("上端/左端からはみ出した座標が 0 に丸められない");
        if (dev.kanade.ime.PreviewMetrics.clampOrigin(268f, 108f, 300f) != 192f)
            throw new AssertionError("最下段のプレビューが下端内にクランプされない");
        if (dev.kanade.ime.PreviewMetrics.clampOrigin(50f, 108f, 80f) != 0f)
            throw new AssertionError("親が小さい場合に 0 にならない");

        // 色(不透明で、選んでいる候補が分かる)。
        int[] colors = {
            dev.kanade.ime.KeyColors.KEYBOARD_BACKGROUND,
            dev.kanade.ime.KeyColors.KEY_BACKGROUND,
            dev.kanade.ime.KeyColors.KEY_BACKGROUND_PRESSED,
            dev.kanade.ime.KeyColors.KEY_TEXT,
            dev.kanade.ime.KeyColors.CANDIDATE_BACKGROUND,
            dev.kanade.ime.KeyColors.CANDIDATE_TEXT,
            dev.kanade.ime.KeyColors.CANDIDATE_SELECTED_BACKGROUND,
            dev.kanade.ime.KeyColors.CANDIDATE_SELECTED_TEXT,
            dev.kanade.ime.KeyColors.POSITION_TEXT,
            dev.kanade.ime.KeyColors.CURSOR,
            dev.kanade.ime.KeyColors.FOCUSED_SEGMENT,
            dev.kanade.ime.KeyColors.PREVIEW_BACKGROUND,
            dev.kanade.ime.KeyColors.PREVIEW_TEXT,
        };
        for (int color : colors) {
            if ((color >>> 24) != 0xFF)
                throw new AssertionError("色が不透明でない: 0x" + Integer.toHexString(color));
        }
        if (dev.kanade.ime.KeyColors.CANDIDATE_SELECTED_BACKGROUND
                == dev.kanade.ime.KeyColors.CANDIDATE_BACKGROUND)
            throw new AssertionError("選んでいる候補の背景が、選んでいない候補と同じ");
        // 今の定数から色そのものは変えない(値のまま移す)。点検 1.2。
        if (dev.kanade.ime.KeyColors.CANDIDATE_SELECTED_BACKGROUND != 0xFFB3D9FF)
            throw new AssertionError("CANDIDATE_SELECTED_BACKGROUND が今の値(0xFFB3D9FF)と違う");
        if (dev.kanade.ime.KeyColors.CURSOR != 0xFF80C0FF)
            throw new AssertionError("CURSOR が今の値(0xFF80C0FF)と違う");
        if (dev.kanade.ime.KeyColors.FOCUSED_SEGMENT != 0xFFD0D0D0)
            throw new AssertionError("FOCUSED_SEGMENT が今の値(0xFFD0D0D0)と違う");

        // 押し続けの繰り返しの間隔(最初の待ちと、それ以降の間隔)。
        if (dev.kanade.ime.KeyRepeat.INITIAL_DELAY_MS <= 0)
            throw new AssertionError("INITIAL_DELAY_MS が正でない");
        if (dev.kanade.ime.KeyRepeat.REPEAT_INTERVAL_MS <= 0)
            throw new AssertionError("REPEAT_INTERVAL_MS が正でない");
        if (dev.kanade.ime.KeyRepeat.delayBeforeNext(0) != dev.kanade.ime.KeyRepeat.INITIAL_DELAY_MS)
            throw new AssertionError("最初の繰り返しの待ちが INITIAL_DELAY_MS でない");
        if (dev.kanade.ime.KeyRepeat.delayBeforeNext(1) != dev.kanade.ime.KeyRepeat.REPEAT_INTERVAL_MS)
            throw new AssertionError("2 回目の繰り返しの待ちが REPEAT_INTERVAL_MS でない");
        if (dev.kanade.ime.KeyRepeat.delayBeforeNext(5) != dev.kanade.ime.KeyRepeat.REPEAT_INTERVAL_MS)
            throw new AssertionError("5 回目の繰り返しの待ちが REPEAT_INTERVAL_MS でない");

        // 選んでいる文節の範囲(Java の文字位置。英字・絵文字は 3 バイトでない)。
        range(new String[] {"今日は", "いい"}, 0, new int[] {0, 3});
        range(new String[] {"今日は", "いい"}, 1, new int[] {3, 5});
        range(new String[] {"iPhone", "を"}, 1, new int[] {6, 7});
        range(new String[] {"😀", "を"}, 1, new int[] {2, 3});
        range(new String[] {"今日は"}, -1, null);
        range(new String[] {"今日は"}, 1, null);
        range(new String[0], 0, null);
        range(null, 0, null);

        // 英字の表(かなの KEYS と同じ行番号。並びはタップ・左・上・右・下。無い方向は null)。
        String[][] expectEn = {
            {"@", "#", "/", "&", "_"},        // 0 あ(英字では記号 @#/&_)
            {"a", "b", "c", null, null},      // 1 か
            {"d", "e", "f", null, null},      // 2 さ
            {"g", "h", "i", null, null},      // 3 た
            {"j", "k", "l", null, null},      // 4 な
            {"m", "n", "o", null, null},      // 5 は
            {"p", "q", "r", "s", null},       // 6 ま
            {"t", "u", "v", null, null},      // 7 や
            {"w", "x", "y", "z", null},       // 8 ら
            {"'", "-", null, null, null},     // 9 わ
            {".", ",", "?", "!", null},       // 10 、
        };
        for (int k = 0; k < expectEn.length; k++) {
            for (int d = 0; d < 5; d++) {
                eq(dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.EN, k, d),
                   expectEn[k][d], "KeyLayout EN[" + k + "][" + d + "]");
            }
        }
        // 英字の charAt の範囲外も null。
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.EN, 11, 0) != null)
            throw new AssertionError("charAt(EN, 11, 0) は null のはず");
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.EN, 0, -1) != null)
            throw new AssertionError("charAt(EN, 0, -1) は null のはず");

        // 英字の画面(4 行 × 5 列)。左下は「かな」(切り替え)、あ の位置は記号、機能キーは英字の表示。
        String[][] gridEn = {
            {"", "@#/&_", "abc", "def", "del"},
            {"←", "ghi", "jkl", "mno", "→"},
            {"123", "pqrs", "tuv", "wxyz", "space"},
            {"かな", "a⇄A", "'-", ".,?!", "enter"},
        };
        for (int r = 0; r < gridEn.length; r++) {
            for (int c = 0; c < gridEn[r].length; c++) {
                eq(dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.EN, r, c),
                   gridEn[r][c], "gridLabel EN(" + r + ", " + c + ")");
            }
        }
        for (int[] p : new int[][] {{-1, 0}, {0, -1}, {4, 0}, {0, 5}}) {
            eq(dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.EN, p[0], p[1]), null,
               "gridLabel EN の範囲外");
        }

        // 英字のモードでも「キーの表示 = その位置で出る文字(タップ・左・上・右・下)を並べたもの」であること。
        // かなの表では同じ関係を上のループで確かめている。英字の表でも、ラベルとタップが食い違わないように
        // 期待値どうしの関係で確かめる(ラベルの期待値と表の期待値を別々に持つと、両方を同時に書き換えれば通るため)。
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 5; c++) {
                int k = dev.kanade.ime.KeyLayout.keyIndexAt(r, c);
                String label = dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.EN, r, c);
                if (k < 0) {
                    continue;  // 機能キー・空き・切り替え・a⇄A は、文字を出さない
                }
                StringBuilder joined = new StringBuilder();
                for (int d = 0; d < 5; d++) {
                    String ch = dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.EN, k, d);
                    if (ch != null) joined.append(ch);
                }
                eq(joined.toString(), label, "英字の位置(" + r + "," + c + ")のラベルと文字");
                eq(dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.EN, k, 0),
                   expectEn[k][0], "英字の位置(" + r + "," + c + ")のタップ");
            }
        }

        // 数字と記号の表(かな・英字の KEYS/EN_KEYS と同じ行番号。並びはタップ・左・上・右・下。無い方向は null)。
        String[][] expectNum = {
            {"1", "@", "#", "/", "_"},          // 0 あ
            {"2", "\"", "$", "¥", "\\"},         // 1 か
            {"3", "%", "&", "*", "+"},           // 2 さ
            {"4", "=", "<", ">", "^"},           // 3 た
            {"5", "[", "]", "{", "}"},           // 4 な
            {"6", "(", ")", ":", ";"},           // 5 は
            {"7", "|", "~", "`", "'"},           // 6 ま
            {"8", null, null, null, null},       // 7 や
            {"9", null, null, null, null},       // 8 ら
            {"0", null, null, null, null},       // 9 わ
            {".", ",", "-", "?", "!"},           // 10 、
        };
        for (int k = 0; k < expectNum.length; k++) {
            for (int d = 0; d < 5; d++) {
                eq(dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.NUM, k, d),
                   expectNum[k][d], "KeyLayout NUM[" + k + "][" + d + "]");
            }
        }
        // 数字の charAt の範囲外も null。
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.NUM, 11, 0) != null)
            throw new AssertionError("charAt(NUM, 11, 0) は null のはず");
        if (dev.kanade.ime.KeyLayout.charAt(dev.kanade.ime.KeyLayout.NUM, 0, -1) != null)
            throw new AssertionError("charAt(NUM, 0, -1) は null のはず");

        // 数字のモードの画面(4 行 × 5 列)。文字のキーのラベルは「1 行目にタップの字、2 行目にフリックの
        // 記号(左・上・右・下)を空白区切りで並べたもの」を、表(expectNum)から組み立てて比べる。ラベルの
        // 期待値と表の期待値を別々に手書きすると、両方を同時に書き換えれば通ってしまうため(点検 [F])。
        // 機能キー・切り替え・空きだけを位置で決める。左の列の上から 3 番目(3 行目 0 列)は「ABC」
        // (数字では英字へ)、一番下(4 行目 0 列)は「かな」。機能キーのラベルは英字と同じ。
        String[][] gridNum = new String[4][5];
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 5; c++) {
                gridNum[r][c] = "";
                int k = dev.kanade.ime.KeyLayout.keyIndexAt(r, c);
                if (k >= 0) {
                    StringBuilder built = new StringBuilder();
                    built.append(expectNum[k][0]);   // タップ(数字、または「、」の位置は .)
                    StringBuilder sym = new StringBuilder();
                    for (int d = 1; d <= 4; d++) {
                        String ch = expectNum[k][d];
                        if (ch != null) {
                            if (sym.length() > 0) sym.append(' ');
                            sym.append(ch);
                        }
                    }
                    if (sym.length() > 0) {
                        built.append('\n').append(sym);
                    }
                    gridNum[r][c] = built.toString();
                }
            }
        }
        gridNum[0][4] = "del";
        gridNum[1][0] = "←";
        gridNum[1][4] = "→";
        gridNum[2][0] = "ABC";   // 数字の切り替えキー(3 行目 0 列)。数字では英字へ
        gridNum[2][4] = "space";
        gridNum[3][0] = "かな";   // 一番下の切り替えキー(4 行目 0 列)。数字ではかなへ
        gridNum[3][4] = "enter";
        // (0,0) と (3,1)(小の位置)は空きのまま。
        for (int r = 0; r < gridNum.length; r++) {
            for (int c = 0; c < gridNum[r].length; c++) {
                eq(dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.NUM, r, c),
                   gridNum[r][c], "gridLabel NUM(" + r + ", " + c + ")");
            }
        }
        for (int[] p : new int[][] {{-1, 0}, {0, -1}, {4, 0}, {0, 5}}) {
            eq(dev.kanade.ime.KeyLayout.gridLabel(dev.kanade.ime.KeyLayout.NUM, p[0], p[1]), null,
               "gridLabel NUM の範囲外");
        }

        // 数字の切り替えキーの位置(左の列の上から 3 番目 = 3 行目 0 列)。かな⇄英字の切り替え
        // (4 行目 0 列。isModeSwitchKey)とは別。実装は row == 2 && col == 0 だけを見るので、
        // 同じ行の右(2,1)〜(2,4)も切り替えキーにならない(点検 [G])。
        if (!dev.kanade.ime.KeyLayout.isNumberSwitchKey(2, 0))
            throw new AssertionError("isNumberSwitchKey(2,0) が true でない");
        for (int[] p : new int[][] {{0, 0}, {3, 0}, {2, 1}, {2, 2}, {2, 3}, {2, 4}}) {
            if (dev.kanade.ime.KeyLayout.isNumberSwitchKey(p[0], p[1]))
                throw new AssertionError("isNumberSwitchKey(" + p[0] + "," + p[1] + ") が false でない");
        }

        // 機能キーの種類は位置で決まる(ラベルに依存しない)。「space」が Enter にならないことの保護。
        if (dev.kanade.ime.KeyLayout.functionKeyKind(0, 4) != dev.kanade.ime.KeyLayout.FUNC_BACKSPACE)
            throw new AssertionError("functionKeyKind(0,4) が FUNC_BACKSPACE でない");
        if (dev.kanade.ime.KeyLayout.functionKeyKind(1, 0) != dev.kanade.ime.KeyLayout.FUNC_LEFT)
            throw new AssertionError("functionKeyKind(1,0) が FUNC_LEFT でない");
        if (dev.kanade.ime.KeyLayout.functionKeyKind(1, 4) != dev.kanade.ime.KeyLayout.FUNC_RIGHT)
            throw new AssertionError("functionKeyKind(1,4) が FUNC_RIGHT でない");
        if (dev.kanade.ime.KeyLayout.functionKeyKind(2, 4) != dev.kanade.ime.KeyLayout.FUNC_SPACE)
            throw new AssertionError("functionKeyKind(2,4) が FUNC_SPACE でない");
        if (dev.kanade.ime.KeyLayout.functionKeyKind(3, 4) != dev.kanade.ime.KeyLayout.FUNC_ENTER)
            throw new AssertionError("functionKeyKind(3,4) が FUNC_ENTER でない");
        int[][] notFunc = {{0, 0}, {0, 1}, {0, 2}, {0, 3}, {1, 1}, {2, 1}, {3, 0}, {3, 1}, {3, 2}, {3, 3}, {2, 0}};
        for (int[] p : notFunc) {
            if (dev.kanade.ime.KeyLayout.functionKeyKind(p[0], p[1]) != -1)
                throw new AssertionError("functionKeyKind(" + p[0] + "," + p[1] + ") が -1 でない");
        }
        if (dev.kanade.ime.KeyLayout.functionKeyKind(-1, 0) != -1
                || dev.kanade.ime.KeyLayout.functionKeyKind(0, 5) != -1)
            throw new AssertionError("functionKeyKind の範囲外が -1 でない");

        // 切り替えキーと、小/大文字切り替えキーの位置。
        if (!dev.kanade.ime.KeyLayout.isModeSwitchKey(3, 0))
            throw new AssertionError("isModeSwitchKey(3,0) が true でない");
        if (dev.kanade.ime.KeyLayout.isModeSwitchKey(0, 0))
            throw new AssertionError("isModeSwitchKey(0,0) が false でない");
        if (!dev.kanade.ime.KeyLayout.isCaseKey(3, 1))
            throw new AssertionError("isCaseKey(3,1) が true でない");
        if (dev.kanade.ime.KeyLayout.isCaseKey(3, 2))
            throw new AssertionError("isCaseKey(3,2) が false でない");

        // 大文字と小文字の切り替え。英字 1 文字だけを逆にする。それ以外は null(何もしない)。
        eq(dev.kanade.ime.LetterCase.toggleChar("a"), "A", "a→A");
        eq(dev.kanade.ime.LetterCase.toggleChar("A"), "a", "A→a");
        eq(dev.kanade.ime.LetterCase.toggleChar("z"), "Z", "z→Z");
        eq(dev.kanade.ime.LetterCase.toggleChar("Z"), "z", "Z→z");
        eq(dev.kanade.ime.LetterCase.toggleChar("m"), "M", "m→M");
        eq(dev.kanade.ime.LetterCase.toggleChar("1"), null, "1 は英字でない");
        eq(dev.kanade.ime.LetterCase.toggleChar(" "), null, "空白は英字でない");
        eq(dev.kanade.ime.LetterCase.toggleChar("、"), null, "かなは英字でない");
        eq(dev.kanade.ime.LetterCase.toggleChar("."), null, "記号は英字でない");
        eq(dev.kanade.ime.LetterCase.toggleChar(""), null, "空は何もしない");
        eq(dev.kanade.ime.LetterCase.toggleChar(null), null, "null は何もしない");
        eq(dev.kanade.ime.LetterCase.toggleChar("ab"), null, "2 文字は何もしない");

        // 右下のキーのラベルと動作(EditorInfo.imeOptions。値は android.view.inputmethod.EditorInfo)。
        eq(dev.kanade.ime.EditorAction.actionLabel(3), "検索", "SEARCH→検索");
        eq(dev.kanade.ime.EditorAction.actionLabel(4), "送信", "SEND→送信");
        eq(dev.kanade.ime.EditorAction.actionLabel(2), "移動", "GO→移動");
        eq(dev.kanade.ime.EditorAction.actionLabel(5), "次へ", "NEXT→次へ");
        eq(dev.kanade.ime.EditorAction.actionLabel(6), "完了", "DONE→完了");
        eq(dev.kanade.ime.EditorAction.actionLabel(0), null, "UNSPECIFIED→既定");
        eq(dev.kanade.ime.EditorAction.actionLabel(1), null, "NONE→既定");
        eq(dev.kanade.ime.EditorAction.actionLabel(7), null, "PREVIOUS→既定");
        eq(dev.kanade.ime.EditorAction.actionLabel(0x40000003), null, "NO_ENTER_ACTION→既定(改行)");
        // NO_ENTER 単独、NO_ENTER + ほかのアクション、未使用の旗(0x80000000)+ GO は、マスクの扱いで分かれる。
        eq(dev.kanade.ime.EditorAction.actionLabel(0x40000000), null, "NO_ENTER 単独→既定(改行)");
        eq(dev.kanade.ime.EditorAction.actionLabel(0x40000002), null, "NO_ENTER+GO→既定(改行。NO_ENTER が先)");
        eq(dev.kanade.ime.EditorAction.actionLabel(0x80000002), "移動", "未使用の旗+GO→移動(旗はマスクで落ちる)");
        if (dev.kanade.ime.EditorAction.editorAction(3) != 3)
            throw new AssertionError("SEARCH の動作が 3 でない");
        if (dev.kanade.ime.EditorAction.editorAction(4) != 4)
            throw new AssertionError("SEND の動作が 4 でない");
        if (dev.kanade.ime.EditorAction.editorAction(2) != 2)
            throw new AssertionError("GO の動作が 2 でない");
        if (dev.kanade.ime.EditorAction.editorAction(5) != 5)
            throw new AssertionError("NEXT の動作が 5 でない");
        if (dev.kanade.ime.EditorAction.editorAction(6) != 6)
            throw new AssertionError("DONE の動作が 6 でない");
        if (dev.kanade.ime.EditorAction.editorAction(0) != -1)
            throw new AssertionError("UNSPECIFIED の動作が -1(改行)でない");
        if (dev.kanade.ime.EditorAction.editorAction(1) != -1)
            throw new AssertionError("NONE の動作が -1(改行)でない");
        if (dev.kanade.ime.EditorAction.editorAction(0x40000003) != -1)
            throw new AssertionError("NO_ENTER_ACTION の動作が -1(改行)でない");
        if (dev.kanade.ime.EditorAction.editorAction(0x40000000) != -1)
            throw new AssertionError("NO_ENTER 単独の動作が -1(改行)でない");
        if (dev.kanade.ime.EditorAction.editorAction(0x40000002) != -1)
            throw new AssertionError("NO_ENTER+GO の動作が -1(改行)でない");
        if (dev.kanade.ime.EditorAction.editorAction(0x80000002) != 2)
            throw new AssertionError("未使用の旗+GO の動作が 2 でない");

        // ナビゲーションバーの判定(API 29 以下は decor view、30 以上は insets controller、34 以下は色を付けられる)。
        if (dev.kanade.ime.NavigationAppearance.modeFor(26) != dev.kanade.ime.NavigationAppearance.MODE_DECOR_VIEW)
            throw new AssertionError("modeFor(26) が MODE_DECOR_VIEW でない");
        if (dev.kanade.ime.NavigationAppearance.modeFor(29) != dev.kanade.ime.NavigationAppearance.MODE_DECOR_VIEW)
            throw new AssertionError("modeFor(29) が MODE_DECOR_VIEW でない");
        if (dev.kanade.ime.NavigationAppearance.modeFor(30) != dev.kanade.ime.NavigationAppearance.MODE_CONTROLLER)
            throw new AssertionError("modeFor(30) が MODE_CONTROLLER でない");
        if (dev.kanade.ime.NavigationAppearance.modeFor(35) != dev.kanade.ime.NavigationAppearance.MODE_CONTROLLER)
            throw new AssertionError("modeFor(35) が MODE_CONTROLLER でない");
        if (!dev.kanade.ime.NavigationAppearance.canTintBar(26))
            throw new AssertionError("canTintBar(26) が true でない");
        if (!dev.kanade.ime.NavigationAppearance.canTintBar(34))
            throw new AssertionError("canTintBar(34) が true でない");
        if (dev.kanade.ime.NavigationAppearance.canTintBar(35))
            throw new AssertionError("canTintBar(35) が false でない");
        // 26 未満(minSdk 26 なので実機では来ないが、判定クラスとしては 26〜29 と同じに閉じる)。
        if (dev.kanade.ime.NavigationAppearance.modeFor(24) != dev.kanade.ime.NavigationAppearance.MODE_DECOR_VIEW)
            throw new AssertionError("modeFor(24) が MODE_DECOR_VIEW でない");
        if (!dev.kanade.ime.NavigationAppearance.canTintBar(24))
            throw new AssertionError("canTintBar(24) が true でない");

        // 秘匿の判定(パスワードか、IME_FLAG_NO_PERSONALIZED_LEARNING)。
        for (int sensitiveType : new int[] {0x81, 0x91, 0xe1, 0x12, 0x20081, 0x1012}) {
            if (!dev.kanade.ime.InputRules.isSensitive(sensitiveType, 0))
                throw new AssertionError("パスワードは秘匿のはず: 0x" + Integer.toHexString(sensitiveType));
        }
        if (!dev.kanade.ime.InputRules.isSensitive(0x01, 0x01000000))
            throw new AssertionError("NO_PERSONALIZED_LEARNING は秘匿のはず");
        if (dev.kanade.ime.InputRules.isSensitive(0x01, 0))
            throw new AssertionError("普通の文字の欄は秘匿でないはず");
        if (dev.kanade.ime.InputRules.isSensitive(0x11, 0))
            throw new AssertionError("URL の欄は秘匿でないはず");

        // 入力欄に合わせた最初のモード(数字・電話=NUM、メール・URL・パスワード=EN、普通=KANA)。
        if (dev.kanade.ime.InputRules.initialMode(0x02) != dev.kanade.ime.KeyLayout.NUM)
            throw new AssertionError("数字の欄が NUM でない");
        if (dev.kanade.ime.InputRules.initialMode(0x03) != dev.kanade.ime.KeyLayout.NUM)
            throw new AssertionError("電話の欄が NUM でない");
        if (dev.kanade.ime.InputRules.initialMode(0x21) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("メールの欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0xd1) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("Web メールの欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0x11) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("URL の欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0x81) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("パスワードの欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0x01) != dev.kanade.ime.KeyLayout.KANA)
            throw new AssertionError("普通の文字の欄が KANA(呼び出し側で lastUserMode に差し替え)でない");
        // 数字のパスワードと、旗付きの欄(複数行・符号付き・自動大文字)は、旗を落として判定する。
        if (dev.kanade.ime.InputRules.initialMode(0x12) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("数字のパスワードの欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0x20081) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("複数行の旗 + パスワードの欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0x1012) != dev.kanade.ime.KeyLayout.EN)
            throw new AssertionError("符号付きの旗 + 数字のパスワードの欄が EN でない");
        if (dev.kanade.ime.InputRules.initialMode(0x1001) != dev.kanade.ime.KeyLayout.KANA)
            throw new AssertionError("自動大文字の旗 + 普通の文字の欄が KANA でない(旗を落とす)");

        System.out.println("かなと英字と数字の 12 キーの表・配置・方向・濁点・画面の判定・色・繰り返し・打ちかけ・プレビュー・大小の切り替え・右下のキー・ナビゲーションバー・秘匿・最初のモード: 合格");
    }
}
JAVA
check "かなの 12 キーの 11 クラスが PC の javac でコンパイルできる(Android API を使わない)" \
    javac -encoding UTF-8 -d "$tmp/classes" \
    "$here/android/app/src/dev/kanade/ime/KeyLayout.java" \
    "$here/android/app/src/dev/kanade/ime/FlickGesture.java" \
    "$here/android/app/src/dev/kanade/ime/Voicing.java" \
    "$here/android/app/src/dev/kanade/ime/InputRules.java" \
    "$here/android/app/src/dev/kanade/ime/KeyColors.java" \
    "$here/android/app/src/dev/kanade/ime/KeyRepeat.java" \
    "$here/android/app/src/dev/kanade/ime/CompositionTracker.java" \
    "$here/android/app/src/dev/kanade/ime/PreviewMetrics.java" \
    "$here/android/app/src/dev/kanade/ime/LetterCase.java" \
    "$here/android/app/src/dev/kanade/ime/EditorAction.java" \
    "$here/android/app/src/dev/kanade/ime/NavigationAppearance.java" \
    "$tmp/FlickHarness.java"
check "かなと英字と数字の 12 キーの表・配置・方向・濁点・画面の判定・色・繰り返し・大小の切り替え・右下のキー・ナビゲーションバー・秘匿・最初のモード" \
    java -Djava.io.tmpdir="$tmp/tmpdir" -cp "$tmp/classes" FlickHarness

# ---- 異常系 ----
mkdir -p "$tmp/empty_mozc"
check "Mozc データが無いと理由を出して失敗する" \
    fails_with "$sdk" "$tmp/test.p12" "$tmp/empty_mozc" "$tmp/bad_mozc" "Mozc データが無い"
mkdir -p "$tmp/sdk_no_ndk"
ln -s "$sdk/build-tools" "$tmp/sdk_no_ndk/build-tools"
ln -s "$sdk/platforms" "$tmp/sdk_no_ndk/platforms"
check "NDK が無いと理由を出して失敗する" \
    fails_with "$tmp/sdk_no_ndk" "$tmp/test.p12" "$mozc" "$tmp/bad_ndk" "ndk/27.2.12479018"
check "鍵が無いと理由を出して失敗する" \
    fails_with "$sdk" "$tmp/none.p12" "$mozc" "$tmp/bad_key" "$tmp/none.p12"
check "SDK が無いと理由を出して失敗する" \
    fails_with "$tmp/nosdk" "$tmp/test.p12" "$mozc" "$tmp/bad_sdk" "$tmp/nosdk"

echo "APK の確認: 合格 $passed 件、失敗 $failed 件"
[ "$failed" -eq 0 ]
