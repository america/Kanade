package dev.kanade.ime;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;

// APK の assets から辞書を端末内へ書き出す。Android の API に依存しない(PC の Java でテストするため)。
//
// 手順:
//   1. 版ファイルがあり、中身が version と一致すれば何もしない(false)。
//   2. そうでなければ、3 つの辞書をまず全部 "<名前>.part" に書き切る。
//   3. そのあとで全部を Files.move で "<名前>" へ rename する(2 段階)。
//   4. 最後に版ファイルを書く。途中で失敗したら .part を消して IOException を投げる。
//      rename まで進む前なら既存の辞書と版ファイルには触れない。
public final class DictionaryInstaller {
    public static final String SKK = "SKK-JISYO.L";
    public static final String MOZC_BIN = "mozc.bin";
    public static final String ID_DEF = "id.def";
    public static final String VERSION_FILE = "kanade-version.txt";

    // 辞書ファイルを開く源。Android では AssetManager、PC のテストでは ZIP や Map で実装する。
    public interface Source {
        InputStream open(String name) throws IOException;
    }

    private static final String[] NAMES = {SKK, MOZC_BIN, ID_DEF};
    private static final String PART_SUFFIX = ".part";

    private DictionaryInstaller() {}

    // targetDir に辞書(SKK・mozc.bin・id.def)を書き出し、版ファイル(中身は version)を最後に書く。
    // 既に同じ version が書き出されていれば、何もせず false。
    public static boolean install(File targetDir, String version, Source source) throws IOException {
        final String wanted = version == null ? "" : version;
        final File versionFile = new File(targetDir, VERSION_FILE);
        if (versionFile.isFile() && wanted.equals(readVersion(versionFile))) {
            return false;
        }

        if (!targetDir.isDirectory() && !targetDir.mkdirs() && !targetDir.isDirectory()) {
            throw new IOException("辞書のフォルダを作れない: " + targetDir);
        }

        // 前回の途中止まりの残骸を消す。
        deleteParts(targetDir);

        final List<File> parts = new ArrayList<>();
        try {
            for (String name : NAMES) {
                File part = new File(targetDir, name + PART_SUFFIX);
                parts.add(part);
                try (InputStream in = source.open(name);
                     OutputStream out = Files.newOutputStream(part.toPath())) {
                    copy(in, out);
                }
            }
            // 全部書き切ってから rename する。ここまでは既存の辞書に触れない。
            for (int i = 0; i < NAMES.length; ++i) {
                Files.move(parts.get(i).toPath(), new File(targetDir, NAMES[i]).toPath(),
                           StandardCopyOption.REPLACE_EXISTING);
            }
            // 版ファイルは最後に書く(無い・違う間は「未導入」なので、途中で止まっても次回書き直す)。
            Files.write(versionFile.toPath(), wanted.getBytes(StandardCharsets.UTF_8));
            return true;
        } catch (IOException | RuntimeException e) {
            deleteParts(targetDir);
            throw e;
        }
    }

    private static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] buffer = new byte[64 * 1024];
        int n;
        while ((n = in.read(buffer)) >= 0) {
            out.write(buffer, 0, n);
        }
    }

    private static String readVersion(File file) {
        try {
            return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return null;
        }
    }

    private static void deleteParts(File targetDir) {
        for (String name : NAMES) {
            File part = new File(targetDir, name + PART_SUFFIX);
            if (part.exists()) {
                part.delete();
            }
        }
    }
}
