// mozc.bin(mmap 経路)の受け入れテスト。
//
// mozc.bin は、文字の Mozc データから MozcDataBin::Build で作る。MozcData::Load は、渡されたフォルダに
// mozc.bin があれば mmap で参照し、無ければ文字の読み込みをする。この2経路の結果(読みで引いた語、
// 前方一致、つながり表、区切り規則、変換結果)が、同じであることを確かめる。ダミーの結果は使わない:
// 期待値は、同じデータを「文字の経路」で読んだ結果どうしで比べる(手で書かない)。
//
// 本物のデータの項目は、環境変数 KANADE_TEST_MOZC_DATA が指すディレクトリに14ファイルがあるときだけ
// 走る(無ければ GTEST_SKIP())。偽データは test/data/mozc_mini。
//   KANADE_TEST_MOZC_DATA=~/.local/share/kanade/mozc ./build/test/runTests

#include "../include/MozcData.h"
#include "../include/MozcDataBin.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../include/BoundaryRules.h"
#include "../include/ConversionEngine.h"
#include "../include/Dictionary.h"
#include "../include/RomajiConverter.h"
#include "../include/SegmentedConverter.h"
#include "../include/SentenceConverter.h"
#include "TempDir.h"

namespace {

const char* kMiniDir = "test/data/mozc_mini";

const std::vector<std::string>& RequiredFiles() {
    static const std::vector<std::string> files = {
        "id.def",          "connection_single_column.txt",
        "dictionary00.txt", "dictionary01.txt", "dictionary02.txt", "dictionary03.txt",
        "dictionary04.txt", "dictionary05.txt", "dictionary06.txt", "dictionary07.txt",
        "dictionary08.txt", "dictionary09.txt",
    };
    return files;
}

// 14ファイル(id.def・connection・dictionary00〜09・boundary.def・segmenter.def)の名前。
const std::vector<std::string>& AllFiles() {
    static const std::vector<std::string> files = [] {
        std::vector<std::string> f = RequiredFiles();
        f.push_back("boundary.def");
        f.push_back("segmenter.def");
        return f;
    }();
    return files;
}

// source の14ファイル(と、その他のファイル。mozc.bin は除く)を、dest に写す。
// 偽データ(test/data/mozc_mini)は小さいので写す。リンクにすると、相対パス test/data/mozc_mini が
// そのままリンク先になって一時ディレクトリから見て切れる。さらに、あとで connection_single_column.txt を
// 書き換えるテスト(int16 の2つ)が、リンク越しに元のファイルを壊してしまう。写せば、元に触れない。
void CopyAll(const std::string& source, const std::string& dest) {
    std::filesystem::create_directories(dest);
    for (const auto& entry : std::filesystem::directory_iterator(source)) {
        const std::string name = entry.path().filename().string();
        if (name == "mozc.bin") {
            continue;
        }
        std::filesystem::copy_file(entry.path(), std::filesystem::path(dest) / name,
                                   std::filesystem::copy_options::overwrite_existing);
    }
}

// source の files(名前の一覧)だけを、dest に写す(偽データ用)。
void CopyFiles(const std::string& source, const std::string& dest,
               const std::vector<std::string>& files) {
    std::filesystem::create_directories(dest);
    for (const std::string& name : files) {
        std::filesystem::copy_file(std::filesystem::path(source) / name,
                                   std::filesystem::path(dest) / name,
                                   std::filesystem::copy_options::overwrite_existing);
    }
}

// source の14ファイル(と、その他のファイル。mozc.bin は除く)を、dest にシンボリックリンクで置く。
// 本物のデータ(60MB)を写す代わりにリンクにする。
// リンク先は絶対パスにする(相対パスだと、一時ディレクトリから見て切れるため)。
void LinkAllAbs(const std::string& source, const std::string& dest) {
    std::filesystem::create_directories(dest);
    for (const auto& entry : std::filesystem::directory_iterator(source)) {
        const std::string name = entry.path().filename().string();
        if (name == "mozc.bin") {
            continue;
        }
        std::filesystem::create_symlink(std::filesystem::absolute(entry.path()),
                                        std::filesystem::path(dest) / name);
    }
}

// 整数として読めるか(前後の空白は許さない)。src/MozcData.cpp と同じ読み方。
bool ParseInt(const std::string& text, int* value) {
    if (text.empty()) {
        return false;
    }
    try {
        size_t consumed = 0;
        const long parsed = std::stol(text, &consumed);
        if (consumed != text.size()) {
            return false;
        }
        *value = static_cast<int>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

// タブで分ける。末尾の区切りは、最後の空の欄を残す(src/MozcData.cpp の SplitLine と同じ)。
std::vector<std::string> SplitTabs(const std::string& line) {
    std::vector<std::string> fields;
    std::istringstream stream(line);
    std::string field;
    while (std::getline(stream, field, '\t')) {
        fields.push_back(field);
    }
    if (!line.empty() && line.back() == '\t') {
        fields.push_back(std::string());
    }
    return fields;
}

// dir の辞書10ファイルを、読み込みと同じ規則(5列、品詞番号が0以上N未満)で読んで、読みの種類を全部返す。
// 期待値を手で書かずに、テストが独立に取り出すため(src/MozcData.cpp と同じ規則)。
std::vector<std::string> AllReadings(const std::string& dir) {
    std::ifstream conn(std::filesystem::path(dir) / "connection_single_column.txt");
    int n = 0;
    conn >> n;

    std::set<std::string> readings;
    for (int i = 0; i < 10; ++i) {
        std::ostringstream name;
        name << "dictionary" << (i < 10 ? "0" : "") << i << ".txt";
        std::ifstream in(std::filesystem::path(dir) / name.str(), std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const std::vector<std::string> fields = SplitTabs(line);
            if (fields.size() != 5) {
                continue;
            }
            int lid = 0;
            int rid = 0;
            int cost = 0;
            if (!ParseInt(fields[1], &lid) || !ParseInt(fields[2], &rid) ||
                !ParseInt(fields[3], &cost)) {
                continue;
            }
            if (lid < 0 || lid >= n || rid < 0 || rid >= n) {
                continue;
            }
            readings.insert(fields[0]);
        }
    }
    return std::vector<std::string>(readings.begin(), readings.end());
}

// 先頭 n 文字(UTF-8 の文字。続きのバイト 0b10xxxxxx は数えない)を取り出す。
std::string FirstUtf8Chars(const std::string& text, size_t n) {
    size_t count = 0;
    size_t i = 0;
    for (; i < text.size() && count < n; ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return text.substr(0, i);
}

// 前方一致の照合に使う接頭辞。全部の読みの先頭1文字と、先頭の読み(最大2000個)の先頭2文字。
std::vector<std::string> PrefixesFor(const std::vector<std::string>& readings) {
    std::set<std::string> prefixes;
    size_t sampled = 0;
    for (const std::string& reading : readings) {
        prefixes.insert(FirstUtf8Chars(reading, 1));
        if (sampled < 2000) {
            prefixes.insert(FirstUtf8Chars(reading, 2));
        }
        ++sampled;
    }
    prefixes.erase("");
    return std::vector<std::string>(prefixes.begin(), prefixes.end());
}

// 前方一致の結果の1つ。2経路で、この並びが一致することを確かめる。
struct PrefixWord {
    std::string reading;
    std::string surface;
    int32_t lid;
    int32_t rid;
    int32_t cost;

    bool operator==(const PrefixWord& other) const {
        return reading == other.reading && surface == other.surface && lid == other.lid &&
               rid == other.rid && cost == other.cost;
    }
};

std::vector<PrefixWord> CollectPrefix(const MozcData& data, const std::string& prefix) {
    std::vector<PrefixWord> out;
    data.ForEachReadingWithPrefix(
        prefix, [&](const std::string& reading, const MozcData::Word& word) {
            out.push_back({reading, data.SurfaceOf(word), word.lid, word.rid, word.cost});
        });
    return out;
}

// 語1つを、表記(と lid・rid・cost・表記の位置)まで比べる。
void ExpectWordEqual(const MozcData& a, const MozcData::Word& wa,
                     const MozcData& b, const MozcData::Word& wb) {
    EXPECT_EQ(wa.surfaceOffset, wb.surfaceOffset);
    EXPECT_EQ(wa.surfaceLength, wb.surfaceLength);
    EXPECT_EQ(wa.lid, wb.lid);
    EXPECT_EQ(wa.rid, wb.rid);
    EXPECT_EQ(wa.cost, wb.cost);
    EXPECT_EQ(a.SurfaceOf(wa), b.SurfaceOf(wb));
}

// 2経路の MozcData を、読みで引く・前方一致・つながり表・区切り規則まで、全部比べる(共通)。
void ExpectSameData(const MozcData& text, const MozcData& mmap, const std::string& sourceDir) {
    EXPECT_EQ(text.partOfSpeechCount(), mmap.partOfSpeechCount());
    EXPECT_EQ(text.generalNoun(), mmap.generalNoun());
    EXPECT_EQ(text.maxReadingLength(), mmap.maxReadingLength());
    EXPECT_EQ(text.wordCount(), mmap.wordCount());

    // 読みで引いた結果(全部の読み)。
    for (const std::string& reading : AllReadings(sourceDir)) {
        const auto wordsText = text.Find(reading);
        const auto wordsMmap = mmap.Find(reading);
        ASSERT_EQ(wordsText.size(), wordsMmap.size()) << reading;
        for (size_t i = 0; i < wordsText.size(); ++i) {
            ExpectWordEqual(text, wordsText[i], mmap, wordsMmap[i]);
        }
    }

    // 前方一致。
    for (const std::string& prefix : PrefixesFor(AllReadings(sourceDir))) {
        const std::vector<PrefixWord> textWords = CollectPrefix(text, prefix);
        const std::vector<PrefixWord> mmapWords = CollectPrefix(mmap, prefix);
        ASSERT_EQ(textWords.size(), mmapWords.size()) << prefix;
        for (size_t i = 0; i < textWords.size(); ++i) {
            EXPECT_EQ(textWords[i], mmapWords[i]) << prefix << " [" << i << "] " << textWords[i].reading;
        }
    }

    // つながり表(全部のマス)。
    const int32_t n = text.partOfSpeechCount();
    for (int32_t rid = 0; rid < n; ++rid) {
        for (int32_t lid = 0; lid < n; ++lid) {
            EXPECT_EQ(text.TransitionCost(rid, lid), mmap.TransitionCost(rid, lid))
                << rid << "," << lid;
        }
    }

    // 区切り規則。
    ASSERT_EQ(text.boundaryRules() == nullptr, mmap.boundaryRules() == nullptr);
    EXPECT_EQ(text.boundaryRulesStatus(), mmap.boundaryRulesStatus());
    if (text.boundaryRules() != nullptr) {
        const BoundaryRules& rulesText = *text.boundaryRules();
        const BoundaryRules& rulesMmap = *mmap.boundaryRules();
        for (int32_t rid = 0; rid < n; ++rid) {
            for (int32_t lid = 0; lid < n; ++lid) {
                EXPECT_EQ(rulesText.IsBoundary(rid, lid), rulesMmap.IsBoundary(rid, lid))
                    << rid << "," << lid;
            }
        }
        for (int32_t i = 0; i < n; ++i) {
            EXPECT_EQ(rulesText.PrefixPenalty(i), rulesMmap.PrefixPenalty(i)) << i;
            EXPECT_EQ(rulesText.SuffixPenalty(i), rulesMmap.SuffixPenalty(i)) << i;
        }
    }
}

// リトルエンディアンの u32 / u64 の読み書き(mozc.bin のヘッダを壊すテスト用)。
uint32_t ReadU32(const std::string& bytes, size_t off) {
    return static_cast<uint32_t>(static_cast<unsigned char>(bytes[off])) |
           (static_cast<uint32_t>(static_cast<unsigned char>(bytes[off + 1])) << 8) |
           (static_cast<uint32_t>(static_cast<unsigned char>(bytes[off + 2])) << 16) |
           (static_cast<uint32_t>(static_cast<unsigned char>(bytes[off + 3])) << 24);
}

uint64_t ReadU64(const std::string& bytes, size_t off) {
    return static_cast<uint64_t>(ReadU32(bytes, off)) |
           (static_cast<uint64_t>(ReadU32(bytes, off + 4)) << 32);
}

void WriteU32(std::string* bytes, size_t off, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        (*bytes)[off + i] = static_cast<char>((value >> (8 * i)) & 0xFF);
    }
}

void WriteU64(std::string* bytes, size_t off, uint64_t value) {
    WriteU32(bytes, off, static_cast<uint32_t>(value & 0xFFFFFFFF));
    WriteU32(bytes, off + 4, static_cast<uint32_t>(value >> 32));
}

// mozc.bin の区間表の先頭は offset 44。区間 i の offset は 44 + i*16。
constexpr size_t kSectionTableOffset = 44;

// 区間の offset が 4 バイト整列であること(arm64 の未整列アクセスを避ける)。
void ExpectSectionsFourByteAligned(const std::string& bytes) {
    for (int i = 0; i < 6; ++i) {
        const uint64_t offset = ReadU64(bytes, kSectionTableOffset + i * 16);
        EXPECT_EQ(offset % 4, 0u) << "section " << i;
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// 偽データ(test/data/mozc_mini)での照合と、壊れた mozc.bin
// ---------------------------------------------------------------------------

class MozcDataBinTest : public ::testing::Test {
protected:
    // 一時ディレクトリに、mozc.bin を置かない方(text)と置く方(mmap)を作る。
    // どちらも、14ファイル(写す。偽データはリンクにしない。壊すテストが元を書き換えないため)を置く
    // (mozc.bin は置かない/置く)。
    void SetUpDirs(const std::string& source) {
        textDir_ = std::make_unique<TempDir>();
        binDir_ = std::make_unique<TempDir>();
        CopyAll(source, textDir_->path().string());
        CopyAll(source, binDir_->path().string());
        std::string error;
        ASSERT_TRUE(MozcDataBin::Build(source,
                                       (std::filesystem::path(binDir_->path().string()) / "mozc.bin")
                                           .string(),
                                       &error))
            << error;
        // 壊す前に、binDir_ の(壊していない)mozc.bin で Load が成功することを先に確かめる。これが無いと、
        // 壊したときの失敗が「壊したから」ではなく「そもそも読めないから」になって、正しく実装していなくて
        // も通ってしまうため、事前に正常構成での成功を確かめる。
        std::string loadError;
        ASSERT_NE(MozcData::Load(binDir_->path().string(), &loadError), nullptr) << loadError;
    }

    std::unique_ptr<MozcData> LoadText() {
        std::string error;
        std::unique_ptr<MozcData> data = MozcData::Load(textDir_->path().string(), &error);
        EXPECT_NE(data, nullptr) << error;
        return data;
    }

    std::unique_ptr<MozcData> LoadMmap() {
        std::string error;
        std::unique_ptr<MozcData> data = MozcData::Load(binDir_->path().string(), &error);
        EXPECT_NE(data, nullptr) << error;
        return data;
    }

    std::unique_ptr<TempDir> textDir_;
    std::unique_ptr<TempDir> binDir_;
};

TEST_F(MozcDataBinTest, TheMiniDataLoadsTheSameThroughTheMmapAndTheTextPath) {
    SetUpDirs(kMiniDir);
    ExpectSectionsFourByteAligned(binDir_->ReadFile("mozc.bin"));
    std::unique_ptr<MozcData> text = LoadText();
    std::unique_ptr<MozcData> mmap = LoadMmap();
    ASSERT_NE(text, nullptr);
    ASSERT_NE(mmap, nullptr);
    ExpectSameData(*text, *mmap, kMiniDir);
}

TEST_F(MozcDataBinTest, AConnectionValueOutOfInt16FailsTheBuild) {
    TempDir dir;
    CopyAll(kMiniDir, dir.path().string());

    // 壊す前の同じ構成(14ファイル)で、まず Build が成功することを確かめる。これが無いと、「int16 に
    // 収まらないから失敗」ではなく「ファイルが無いから失敗」でも通ってしまうため、事前に成功を確かめる。
    std::string error;
    ASSERT_TRUE(MozcDataBin::Build(dir.path().string(), dir.File("mozc.bin"), &error)) << error;

    // 6×6 = 36 個のうち、先頭の1つを 40000(> 32767)にする。
    std::ostringstream conn;
    conn << "6\n40000\n";
    for (int i = 1; i < 36; ++i) {
        conn << "1000\n";
    }
    dir.WriteFile("connection_single_column.txt", conn.str());
    error.clear();
    EXPECT_FALSE(MozcDataBin::Build(dir.path().string(), dir.File("mozc.bin"), &error));
    EXPECT_FALSE(error.empty());
}

// 壊れた mozc.bin で、Load が nullptr と理由を返す(落ちない)。文字の経路へ落とさない。
TEST_F(MozcDataBinTest, ABrokenMagicFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    bytes[0] = 'X';
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST_F(MozcDataBinTest, AWrongFormatVersionFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    WriteU32(&bytes, 8, 2);  // 形式の番号を 2 に
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST_F(MozcDataBinTest, ATruncatedFileFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // 途中で切る(半分で切ると、末尾の totalSize も消えるので、ヘッダの totalSize != 実際の大きさ
    // で落ちる)。末尾の totalSize が残ったまま壊れるケースは、AFooterTotalSizeMismatchFailsTheLoad。
    const std::string cut = bytes.substr(0, bytes.size() / 2);
    binDir_->WriteFile("mozc.bin", cut);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST_F(MozcDataBinTest, ASectionOffsetOutOfRangeFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // 区間0(connection)の offset を、ファイルの大きさの外にする。
    WriteU64(&bytes, kSectionTableOffset, 0x7FFFFFFF);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST_F(MozcDataBinTest, AWordSurfaceOffsetOutOfRangeDoesNotCrash) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // 区間1(words)の offset を取り、先頭の語の surfaceOffset・surfaceLength を範囲外にする。
    const uint64_t wordsOffset = ReadU64(bytes, kSectionTableOffset + 16);
    WriteU32(&bytes, static_cast<size_t>(wordsOffset), 0xFFFFFFF0u);
    WriteU32(&bytes, static_cast<size_t>(wordsOffset) + 4, 0x1000u);
    binDir_->WriteFile("mozc.bin", bytes);

    // 開くときには surfaceOffset を走査しないので、Load は成功する。
    std::string error;
    std::unique_ptr<MozcData> mmap = MozcData::Load(binDir_->path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;
    std::unique_ptr<MozcData> text = LoadText();
    ASSERT_NE(text, nullptr);

    // 参照するときに範囲を確かめる: 範囲外の表記は空文字列になり、落ちない。
    // 範囲外にした語(words 区間の先頭)は、バイト順最小の読み(先頭の読み)の先頭の語。
    // (語の並びは「読みの順、同じ読みの中は辞書の順」なので、words 区間の先頭 =
    //  バイト順最小の読みの辞書先頭の語。AllReadings は std::set から作るので昇順。)
    const std::vector<std::string> readings = AllReadings(kMiniDir);
    ASSERT_FALSE(readings.empty());
    const auto wordsText = text->Find(readings.front());
    const auto wordsMmap = mmap->Find(readings.front());
    ASSERT_FALSE(wordsText.empty());  // 土台: 文字の経路には語がある
    ASSERT_FALSE(wordsMmap.empty());  // 語数(wordCount)は壊していないので、空にならない
    EXPECT_FALSE(text->SurfaceOf(wordsText[0]).empty());
    EXPECT_TRUE(mmap->SurfaceOf(wordsMmap[0]).empty());
}

// ForEachReadingWithPrefix が読みを std::string の operator< の
// 昇順(std::map<std::string> と同じ順)で返すこと。2経路照合(ExpectSameData)だけだと、
// 文字と mmap の両方が同じ間違った順でも通ってしまうので、独立に確かめる。
TEST_F(MozcDataBinTest, TheReadingsComeOutInByteOrder) {
    std::string error;
    std::unique_ptr<MozcData> text = MozcData::Load(kMiniDir, &error);
    ASSERT_NE(text, nullptr) << error;

    std::vector<std::string> readings;
    text->ForEachReadingWithPrefix("す", [&](const std::string& reading, const MozcData::Word&) {
        readings.push_back(reading);
    });
    // mini データで「す」で始まる読みは すい・すいたい の2つ。この昇順で出る。
    ASSERT_EQ(readings.size(), 2u);
    EXPECT_EQ(readings[0], "すい");
    EXPECT_EQ(readings[1], "すいたい");
}

// つながり表の値が int16 の下限(-32768)を下回る値も、Build が失敗にする(負の側も)。
TEST_F(MozcDataBinTest, ANegativeConnectionValueOutOfInt16FailsTheBuild) {
    TempDir dir;
    CopyAll(kMiniDir, dir.path().string());

    // 壊す前の同じ構成(14ファイル)で、まず Build が成功することを確かめる。
    std::string error;
    ASSERT_TRUE(MozcDataBin::Build(dir.path().string(), dir.File("mozc.bin"), &error)) << error;

    // 6×6 = 36 個のうち、先頭の1つを -40000(< -32768)にする。
    std::ostringstream conn;
    conn << "6\n-40000\n";
    for (int i = 1; i < 36; ++i) {
        conn << "1000\n";
    }
    dir.WriteFile("connection_single_column.txt", conn.str());
    error.clear();
    EXPECT_FALSE(MozcDataBin::Build(dir.path().string(), dir.File("mozc.bin"), &error));
    EXPECT_FALSE(error.empty());
}

// Build は connection と dictionary だけでも成功する(id.def と boundary.def・segmenter.def は、
// 区切り規則の組み立てに使う任意の入力。無ければ、区切り規則の無い mozc.bin を作る)。
TEST_F(MozcDataBinTest, BuildSucceedsWithOnlyTheConnectionAndTheDictionaries) {
    TempDir dir;
    std::vector<std::string> files = {"connection_single_column.txt"};
    for (int i = 0; i < 10; ++i) {
        std::ostringstream name;
        name << "dictionary" << (i < 10 ? "0" : "") << i << ".txt";
        files.push_back(name.str());
    }
    CopyFiles(kMiniDir, dir.path().string(), files);
    std::string error;
    EXPECT_TRUE(MozcDataBin::Build(dir.path().string(), dir.File("mozc.bin"), &error)) << error;
}

// ヘッダの totalSize(offset 16)だけを壊す(末尾の totalSize は正しい)。ヘッダ側の検査を確かめる。
TEST_F(MozcDataBinTest, AHeaderTotalSizeMismatchFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    WriteU64(&bytes, 16, 0);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// 末尾の totalSize(末尾 -8)だけを壊す(ヘッダは正しい)。末尾側の検査を確かめる。
// ヘッダと末尾の検査を分けて、両方が入っていることを確かめる(片方だけ抜けても検出される)。
TEST_F(MozcDataBinTest, AFooterTotalSizeMismatchFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    WriteU64(&bytes, bytes.size() - 8, 0);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// 区間の offset + size が u64 で溢れる(wrap する)ケース。0xFFFFFFFFFFFFFFF0 + 0x20 = 0x10 に
// wrap する。「offset + size <= totalSize」を溢れずに検査できていないと、この検査をすり抜ける。
TEST_F(MozcDataBinTest, ASectionOffsetPlusSizeOverflowFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    WriteU64(&bytes, kSectionTableOffset, 0xFFFFFFFFFFFFFFF0ull);
    WriteU64(&bytes, kSectionTableOffset + 8, 0x20ull);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// 区間の大きさが「ちょうど」でない(connection = n*n*2 からずれる)と、失敗する。
TEST_F(MozcDataBinTest, ASectionSizeMismatchFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // connection 区間の大きさは n*n*2 = 6*6*2 = 72。これを 74 にずらす。
    WriteU64(&bytes, kSectionTableOffset + 8, 74);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// ReadingHead の wordCount を範囲外にする。開くときには走査しないので Load は成功し、
// 参照するときに範囲を確かめて「その読みは無い」になり、落ちない。
TEST_F(MozcDataBinTest, AReadingHeadOutOfRangeMakesTheReadingEmpty) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // readingIndex 区間(区間3)の offset を取り、先頭の ReadingHead の wordCount を範囲外にする。
    // ReadingHead: keyOffset@0, keyLength@4, wordOffset@8, wordCount@12。
    const uint64_t indexOffset = ReadU64(bytes, kSectionTableOffset + 3 * 16);
    WriteU32(&bytes, static_cast<size_t>(indexOffset) + 12, 0xFFFFFFFFu);
    binDir_->WriteFile("mozc.bin", bytes);

    std::string error;
    std::unique_ptr<MozcData> mmap = MozcData::Load(binDir_->path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;

    const std::vector<std::string> readings = AllReadings(kMiniDir);
    ASSERT_FALSE(readings.empty());
    // 先頭の読み(読みの昇順の先頭 = ReadingHead[0])は「無い」になる。
    EXPECT_TRUE(mmap->Find(readings.front()).empty());
    // ほかの読みは、引き続き引ける(壊れていない)。
    EXPECT_FALSE(mmap->Find("ほん").empty());
}

// mmap 経路の TransitionCost は、範囲外で 0 を返す。
TEST_F(MozcDataBinTest, ATransitionCostOutOfRangeReturnsZero) {
    SetUpDirs(kMiniDir);
    std::unique_ptr<MozcData> mmap = LoadMmap();
    ASSERT_NE(mmap, nullptr);
    std::unique_ptr<MozcData> text = LoadText();
    ASSERT_NE(text, nullptr);
    const int32_t n = mmap->partOfSpeechCount();
    EXPECT_EQ(mmap->TransitionCost(-1, 0), 0);
    EXPECT_EQ(mmap->TransitionCost(0, -1), 0);
    EXPECT_EQ(mmap->TransitionCost(n, 0), 0);
    EXPECT_EQ(mmap->TransitionCost(0, n), 0);
    // 大きな正の値(INT32_MAX)でも、境界検査が先で rid*N+lid の int32 の溢れで落ちない(0 を返す)。
    EXPECT_EQ(mmap->TransitionCost(std::numeric_limits<int32_t>::max(), 0), 0);
    EXPECT_EQ(mmap->TransitionCost(0, std::numeric_limits<int32_t>::max()), 0);
    // 範囲内は 0 とは限らない(つながり表の実値)。値そのものは 2経路照合(ExpectSameData)で比べるので、
    // ここでは範囲内でも文字の経路と同じ値(0 ではない)になることだけを見る(期待値を手で書かない)。
    EXPECT_EQ(mmap->TransitionCost(0, 1), text->TransitionCost(0, 1));
    EXPECT_NE(mmap->TransitionCost(0, 1), 0);
}

// mozc.bin という名のディレクトリ(正規ファイルでない)は「無い」として文字の経路になる。
TEST_F(MozcDataBinTest, AMozcBinThatIsADirectoryIsIgnored) {
    TempDir dir;
    CopyAll(kMiniDir, dir.path().string());
    std::filesystem::create_directory(std::filesystem::path(dir.path().string()) / "mozc.bin");
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir.path().string(), &error);
    ASSERT_NE(data, nullptr) << error;  // 使う前に ASSERT(EXPECT のあとで data-> を呼ぶと、落ちる)
    EXPECT_NE(data->boundaryRules(), nullptr);  // 文字の経路(14ファイル)なので、規則あり
}

// 12ファイル(id.def + connection + dictionary00〜09。.def は無い)+ mozc.bin のディレクトリで、
// Load が成功し、区切り規則が無いままになる(12ファイルから作った mozc.bin の boundary 区間は present=0。
// status は文字の経路と同じ文字列)。結果は、12ファイルだけ(mozc.bin なし)の文字の経路と同じ。
TEST_F(MozcDataBinTest, TheTwoDefsMissingButTheBinPresentLoadsWithoutRules) {
    TempDir source12;
    CopyFiles(kMiniDir, source12.path().string(), RequiredFiles());

    TempDir binDir;
    TempDir textDir;
    CopyFiles(kMiniDir, binDir.path().string(), RequiredFiles());
    CopyFiles(kMiniDir, textDir.path().string(), RequiredFiles());
    std::string error;
    ASSERT_TRUE(MozcDataBin::Build(
        source12.path().string(),
        (std::filesystem::path(binDir.path().string()) / "mozc.bin").string(), &error))
        << error;

    std::unique_ptr<MozcData> text = MozcData::Load(textDir.path().string(), &error);
    ASSERT_NE(text, nullptr) << error;
    std::unique_ptr<MozcData> mmap = MozcData::Load(binDir.path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;

    EXPECT_EQ(text->boundaryRules(), nullptr);
    EXPECT_EQ(mmap->boundaryRules(), nullptr);
    EXPECT_EQ(text->boundaryRulesStatus(), mmap->boundaryRulesStatus());

    ExpectSameData(*text, *mmap, kMiniDir);
}

// mmap 経路が実際に使われることを確かめる: mozc.bin + id.def だけ(connection・dictionary・
// boundary.def・segmenter.def は置かない)のディレクトリで、Load が成功する。文字の経路なら
// 「必要なファイルが無い: connection_single_column.txt」で失敗する。また、.def を置かなくても
// boundaryRules() が非 nullptr になるので、区切り規則が mozc.bin から来ることも確かめる。
TEST_F(MozcDataBinTest, LoadUsesTheMmapPathWhenOnlyTheBinAndIdDefArePresent) {
    TempDir binOnly;
    std::string error;
    ASSERT_TRUE(MozcDataBin::Build(
        kMiniDir, (std::filesystem::path(binOnly.path().string()) / "mozc.bin").string(), &error))
        << error;
    CopyFiles(kMiniDir, binOnly.path().string(), {"id.def"});

    std::unique_ptr<MozcData> mmap = MozcData::Load(binOnly.path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;

    // 14ファイル全部の文字の経路と同じ結果になる。
    TempDir fullDir;
    CopyAll(kMiniDir, fullDir.path().string());
    std::unique_ptr<MozcData> text = MozcData::Load(fullDir.path().string(), &error);
    ASSERT_NE(text, nullptr) << error;
    ExpectSameData(*text, *mmap, kMiniDir);
}

// ---------------------------------------------------------------------------
// その他の境界・エラー条件
// ---------------------------------------------------------------------------

// words 区間の末尾にある読み(最後の ReadingHead の wordOffset + wordCount == wordCount)でも、
// Find が空にならないこと。WordList の begin == end を「空」と取り違える誤実装を防ぐ。
TEST_F(MozcDataBinTest, TheLastReadingInByteOrderIsNotEmpty) {
    SetUpDirs(kMiniDir);
    std::unique_ptr<MozcData> text = LoadText();
    std::unique_ptr<MozcData> mmap = LoadMmap();
    const std::vector<std::string> readings = AllReadings(kMiniDir);
    ASSERT_GE(readings.size(), 2u);
    // AllReadings は std::set から作るので昇順(バイト順)。最後の読み = words 区間の末尾。
    const std::string& last = readings.back();
    ASSERT_FALSE(text->Find(last).empty());  // 土台: 文字の経路には語がある
    EXPECT_FALSE(mmap->Find(last).empty());  // mmap も空でない(begin == end の取り違えを防ぐ)
    const auto wordsText = text->Find(last);
    const auto wordsMmap = mmap->Find(last);
    ASSERT_EQ(wordsText.size(), wordsMmap.size());
    for (size_t i = 0; i < wordsText.size(); ++i) {
        ExpectWordEqual(*text, wordsText[i], *mmap, wordsMmap[i]);
    }
}

// ReadingHead の keyOffset(keyOffset + keyLength の範囲検査)を確かめる。wordCount を
// 壊す AReadingHeadOutOfRangeMakesTheReadingEmpty と対で、keyOffset を readingKeys 区間の外にする。
// Load は成功し(走査しない)、その読みの Find が空になる(落ちない)。
TEST_F(MozcDataBinTest, AReadingHeadKeyOutOfRangeMakesTheReadingEmpty) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // readingIndex 区間(区間3)の offset を取り、先頭の ReadingHead の keyOffset を範囲外にする。
    const uint64_t indexOffset = ReadU64(bytes, kSectionTableOffset + 3 * 16);
    WriteU32(&bytes, static_cast<size_t>(indexOffset), 0xFFFFFFF0u);
    binDir_->WriteFile("mozc.bin", bytes);

    std::string error;
    std::unique_ptr<MozcData> mmap = MozcData::Load(binDir_->path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;

    const std::vector<std::string> readings = AllReadings(kMiniDir);
    ASSERT_FALSE(readings.empty());
    EXPECT_TRUE(mmap->Find(readings.front()).empty());  // 先頭の読みは「無い」になる
    EXPECT_FALSE(mmap->Find("ほん").empty());           // ほかの読みは、引き続き引ける
}

// 開くときの「区間の offset が 4 の倍数か」の検査を確かめる。offset を 4 の倍数でない値に
// すると、Load が失敗する(arm64 の未整列アクセスを避ける)。
TEST_F(MozcDataBinTest, ANonFourByteAlignedSectionOffsetFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    // 区間0(connection)の offset を、元の値(4 の倍数)+1 にする(4 の倍数でなくなる)。
    // offset >= headerSize と offset + size <= totalSize は満たしたままなので、
    // 「4 の倍数」の検査だけが、これを弾く。
    const uint64_t originalOffset = ReadU64(bytes, kSectionTableOffset);
    WriteU64(&bytes, kSectionTableOffset, originalOffset + 1);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// Build の一時ファイルは、入力(dir)に残さない(outPath の隣に作る)。
// ここでは、入力(kMiniDir)のエントリ数が、Build の前後で変わらないことを確かめる。
TEST_F(MozcDataBinTest, BuildDoesNotCreateFilesInTheInputDirectory) {
    const auto countEntries = [](const std::string& dir) {
        size_t n = 0;
        for (const auto& entry : std::filesystem::directory_iterator(dir)) {
            (void)entry;
            ++n;
        }
        return n;
    };
    const size_t before = countEntries(kMiniDir);
    TempDir outDir;
    std::string error;
    ASSERT_TRUE(MozcDataBin::Build(kMiniDir, outDir.File("mozc.bin"), &error)) << error;
    EXPECT_EQ(countEntries(kMiniDir), before);
}

// boundary 区間の検査(present が 0 か 1)を、壊れたファイルで確かめる。present を 2 にすると、
// 範囲検査(offset + size)は通るが、present の検査で Load が失敗する(落ちない)。
TEST_F(MozcDataBinTest, ABrokenBoundaryPresentFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    const uint64_t boundaryOffset = ReadU64(bytes, kSectionTableOffset + 5 * 16);
    WriteU32(&bytes, static_cast<size_t>(boundaryOffset), 2);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// boundary 区間の大きさの「ちょうど」の検査を確かめる。size を小さくすると、
// offset + size は totalSize 内(範囲検査は通る)だが、大きさの式に合わず Load が失敗する。
TEST_F(MozcDataBinTest, ABrokenBoundarySizeFailsTheLoad) {
    SetUpDirs(kMiniDir);
    std::string bytes = binDir_->ReadFile("mozc.bin");
    const uint64_t boundarySize = ReadU64(bytes, kSectionTableOffset + 5 * 16 + 8);
    WriteU64(&bytes, kSectionTableOffset + 5 * 16 + 8, boundarySize - 8);
    binDir_->WriteFile("mozc.bin", bytes);
    std::string error;
    EXPECT_EQ(MozcData::Load(binDir_->path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

// .def が壊れている(境界規則の Parse が失敗する)ときの status が、文字の経路と
// Build(mmap 経路)で同じこと。Build が文字の経路と同じ BoundaryRules::Parse を呼んで、
// 同じ parseError を記録することを確かめる。
TEST_F(MozcDataBinTest, ABrokenDefStatusMatchesTheTextPath) {
    TempDir source;
    CopyAll(kMiniDir, source.path().string());
    source.WriteFile("segmenter.def", "名詞,一般 助詞 maybe\n");  // 壊れた規則

    std::string error;
    std::unique_ptr<MozcData> text = MozcData::Load(source.path().string(), &error);
    ASSERT_NE(text, nullptr) << error;
    EXPECT_EQ(text->boundaryRules(), nullptr);
    EXPECT_FALSE(text->boundaryRulesStatus().empty());

    // 同じディレクトリから mozc.bin を作る(boundary 区間は present=0、status は文字の経路と同じ)。
    TempDir binDir;
    ASSERT_TRUE(MozcDataBin::Build(
        source.path().string(),
        (std::filesystem::path(binDir.path().string()) / "mozc.bin").string(), &error))
        << error;
    CopyFiles(kMiniDir, binDir.path().string(), {"id.def"});  // mmap 経路が読むのは mozc.bin + id.def

    std::unique_ptr<MozcData> mmap = MozcData::Load(binDir.path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;
    EXPECT_EQ(mmap->boundaryRules(), nullptr);
    EXPECT_EQ(mmap->boundaryRulesStatus(), text->boundaryRulesStatus());
}

// 壊れたシンボリックリンクの mozc.bin は「無い」として文字の経路になる。
TEST_F(MozcDataBinTest, ABrokenSymlinkMozcBinIsIgnored) {
    TempDir dir;
    CopyAll(kMiniDir, dir.path().string());
    std::filesystem::create_symlink(
        std::filesystem::path(dir.path().string()) / "does_not_exist",
        std::filesystem::path(dir.path().string()) / "mozc.bin");
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir.path().string(), &error);
    ASSERT_NE(data, nullptr) << error;  // 使う前に ASSERT
    EXPECT_NE(data->boundaryRules(), nullptr);  // 文字の経路(14ファイル)なので、規則あり
}

// 正しいシンボリックリンクの mozc.bin は、正規ファイルとして辿られ、mmap 経路になる。
// is_regular_file がシンボリックリンクを辿らない(symlink_status)実装だと、ここで「無い」になって
// 失敗するので、それを見つける。
TEST_F(MozcDataBinTest, AGoodSymlinkMozcBinUsesTheMmapPath) {
    TempDir built;
    std::string error;
    ASSERT_TRUE(MozcDataBin::Build(kMiniDir, built.File("mozc.bin"), &error)) << error;

    TempDir dir;
    CopyFiles(kMiniDir, dir.path().string(), {"id.def"});  // mmap 経路が読むのは mozc.bin + id.def
    std::filesystem::create_symlink(
        std::filesystem::path(built.path().string()) / "mozc.bin",
        std::filesystem::path(dir.path().string()) / "mozc.bin");

    std::unique_ptr<MozcData> mmap = MozcData::Load(dir.path().string(), &error);
    ASSERT_NE(mmap, nullptr) << error;  // 文字の経路なら connection が無くて失敗する
    EXPECT_NE(mmap->boundaryRules(), nullptr);  // 規則は mozc.bin(boundary 区間)から来る
}

// 文字の経路の SurfaceOf は、範囲外で std::out_of_range を投げる。
// 範囲の検査を入れるのは mmap 経路だけ。
TEST_F(MozcDataBinTest, TheTextPathSurfaceOfStillThrowsOutOfRange) {
    std::string error;
    std::unique_ptr<MozcData> text = MozcData::Load(kMiniDir, &error);
    ASSERT_NE(text, nullptr) << error;
    MozcData::Word word{};
    word.surfaceOffset = 0xFFFFFFF0u;
    word.surfaceLength = 0x1000u;
    EXPECT_THROW(text->SurfaceOf(word), std::out_of_range);
}

// ---------------------------------------------------------------------------
// 本物のデータ(KANADE_TEST_MOZC_DATA)での照合。無ければ GTEST_SKIP()。
// ---------------------------------------------------------------------------

class MozcDataBinRealDataTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            return;
        }
        source_ = directory;
        textDir_ = std::make_unique<TempDir>();
        binDir_ = std::make_unique<TempDir>();
        LinkAllAbs(source_, textDir_->path().string());
        LinkAllAbs(source_, binDir_->path().string());
        std::string error;
        if (!MozcDataBin::Build(source_,
                                (std::filesystem::path(binDir_->path().string()) / "mozc.bin")
                                    .string(),
                                &error)) {
            loadError_ = std::string("mozc.bin を作れない: ") + error;
            return;
        }
        text_ = MozcData::Load(textDir_->path().string(), &error);
        if (text_ == nullptr) {
            loadError_ = std::string("文字の経路で読み込めない: ") + error;
            return;
        }
        mmap_ = MozcData::Load(binDir_->path().string(), &error);
        if (mmap_ == nullptr) {
            loadError_ = std::string("mmap の経路で読み込めない: ") + error;
        }
    }

    static void TearDownTestSuite() {
        mmap_.reset();
        text_.reset();
        binDir_.reset();
        textDir_.reset();
    }

    void SetUp() override {
        if (source_.empty()) {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        ASSERT_TRUE(loadError_.empty()) << loadError_;
        ASSERT_NE(text_, nullptr);
        ASSERT_NE(mmap_, nullptr);
    }

    static std::string source_;
    static std::string loadError_;
    static std::unique_ptr<TempDir> textDir_;
    static std::unique_ptr<TempDir> binDir_;
    static std::unique_ptr<MozcData> text_;
    static std::unique_ptr<MozcData> mmap_;
};

std::string MozcDataBinRealDataTest::source_;
std::string MozcDataBinRealDataTest::loadError_;
std::unique_ptr<TempDir> MozcDataBinRealDataTest::textDir_;
std::unique_ptr<TempDir> MozcDataBinRealDataTest::binDir_;
std::unique_ptr<MozcData> MozcDataBinRealDataTest::text_;
std::unique_ptr<MozcData> MozcDataBinRealDataTest::mmap_;

TEST_F(MozcDataBinRealDataTest, EveryReadingMatchesTheTextData) {
    const std::vector<std::string> readings = AllReadings(source_);
    ASSERT_FALSE(readings.empty());
    for (const std::string& reading : readings) {
        const auto wordsText = text_->Find(reading);
        const auto wordsMmap = mmap_->Find(reading);
        ASSERT_EQ(wordsText.size(), wordsMmap.size()) << reading;
        for (size_t i = 0; i < wordsText.size(); ++i) {
            ExpectWordEqual(*text_, wordsText[i], *mmap_, wordsMmap[i]);
        }
    }
}

TEST_F(MozcDataBinRealDataTest, ThePrefixMatchesAndTheConnectionAndTheBoundaryRulesMatch) {
    // 前方一致。
    const std::vector<std::string> readings = AllReadings(source_);
    for (const std::string& prefix : PrefixesFor(readings)) {
        const std::vector<PrefixWord> textWords = CollectPrefix(*text_, prefix);
        const std::vector<PrefixWord> mmapWords = CollectPrefix(*mmap_, prefix);
        ASSERT_EQ(textWords.size(), mmapWords.size()) << prefix;
        for (size_t i = 0; i < textWords.size(); ++i) {
            EXPECT_EQ(textWords[i], mmapWords[i]) << prefix << " [" << i << "] " << textWords[i].reading;
        }
    }

    // つながり表(全部のマス)。最小 0・最大 15281 も確かめる(実データは int16 に収まる)。
    const int32_t n = text_->partOfSpeechCount();
    ASSERT_EQ(n, 2672);
    int32_t minCost = 1 << 30;
    int32_t maxCost = 0;
    for (int32_t rid = 0; rid < n; ++rid) {
        for (int32_t lid = 0; lid < n; ++lid) {
            const int32_t cost = mmap_->TransitionCost(rid, lid);
            EXPECT_EQ(text_->TransitionCost(rid, lid), cost) << rid << "," << lid;
            minCost = std::min(minCost, cost);
            maxCost = std::max(maxCost, cost);
        }
    }
    EXPECT_EQ(minCost, 0);
    EXPECT_EQ(maxCost, 15281);

    // 区切り規則。
    ASSERT_NE(text_->boundaryRules(), nullptr) << text_->boundaryRulesStatus();
    ASSERT_NE(mmap_->boundaryRules(), nullptr) << mmap_->boundaryRulesStatus();
    const BoundaryRules& rulesText = *text_->boundaryRules();
    const BoundaryRules& rulesMmap = *mmap_->boundaryRules();
    for (int32_t rid = 0; rid < n; ++rid) {
        for (int32_t lid = 0; lid < n; ++lid) {
            EXPECT_EQ(rulesText.IsBoundary(rid, lid), rulesMmap.IsBoundary(rid, lid)) << rid << "," << lid;
        }
    }
    for (int32_t i = 0; i < n; ++i) {
        EXPECT_EQ(rulesText.PrefixPenalty(i), rulesMmap.PrefixPenalty(i)) << i;
        EXPECT_EQ(rulesText.SuffixPenalty(i), rulesMmap.SuffixPenalty(i)) << i;
    }
}

TEST_F(MozcDataBinRealDataTest, TheConversionMatchesTheTextData) {
    // アドオンと同じ組み立て(SKK の辞書を格子に足す)。
    Dictionary textDictionary("data/SKK-JISYO.L");
    Dictionary mmapDictionary("data/SKK-JISYO.L");
    MozcSentenceConverter textSentence(*text_, &textDictionary);
    MozcSentenceConverter mmapSentence(*mmap_, &mmapDictionary);

    std::ifstream in("test/data/sentence_golden.tsv");
    ASSERT_TRUE(in.is_open()) << "test/data/sentence_golden.tsv";
    std::string line;
    size_t count = 0;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        const std::string reading = SplitTabs(line)[0];
        SCOPED_TRACE(reading);
        const std::vector<std::string> textConverted = textSentence.Convert(reading);
        const std::vector<std::string> mmapConverted = mmapSentence.Convert(reading);
        ASSERT_FALSE(textConverted.empty());  // 文字の経路が空を返すのは異常(1件以上ある)
        ASSERT_FALSE(mmapConverted.empty());
        ASSERT_LE(textConverted.size(), 5u);  // 上位5件の前提
        ASSERT_LE(mmapConverted.size(), 5u);
        EXPECT_EQ(textConverted, mmapConverted);
        EXPECT_EQ(textSentence.Conclusion(reading), mmapSentence.Conclusion(reading));
        ++count;
    }
    EXPECT_EQ(count, 18u);

    // 文節の切れ方も同じ(segment_golden.tsv の読みを、Split で比べる)。
    ConversionEngine textEngine(textDictionary, nullptr, &textSentence);
    ConversionEngine mmapEngine(mmapDictionary, nullptr, &mmapSentence);
    RomajiConverter romaji;
    SegmentedConverter textConverter(textEngine, nullptr, &textSentence, text_->boundaryRules(), romaji);
    SegmentedConverter mmapConverter(mmapEngine, nullptr, &mmapSentence, mmap_->boundaryRules(), romaji);

    std::ifstream segments("test/data/segment_golden.tsv");
    ASSERT_TRUE(segments.is_open()) << "test/data/segment_golden.tsv";
    size_t segmentLines = 0;
    while (std::getline(segments, line)) {
        if (line.empty()) {
            continue;
        }
        const std::string reading = SplitTabs(line)[0];
        SCOPED_TRACE(reading);
        const std::vector<SegmentSpec> textSegments = textConverter.Split(reading);
        const std::vector<SegmentSpec> mmapSegments = mmapConverter.Split(reading);
        ASSERT_EQ(textSegments.size(), mmapSegments.size());
        for (size_t i = 0; i < textSegments.size(); ++i) {
            EXPECT_EQ(textSegments[i].reading, mmapSegments[i].reading);
            EXPECT_EQ(textSegments[i].bestSurface, mmapSegments[i].bestSurface);
            // 文節の候補一覧(Entries。カタカナを含む)も 2経路で比べる。候補の並びが
            // 文字のデータとの照合。
            const std::vector<CandidateEntry> textEntries =
                textConverter.Entries(textSegments[i].reading, textSegments[i].bestSurface);
            const std::vector<CandidateEntry> mmapEntries =
                mmapConverter.Entries(mmapSegments[i].reading, mmapSegments[i].bestSurface);
            ASSERT_EQ(textEntries.size(), mmapEntries.size());
            for (size_t j = 0; j < textEntries.size(); ++j) {
                EXPECT_EQ(textEntries[j].text, mmapEntries[j].text);
                EXPECT_EQ(textEntries[j].learnable, mmapEntries[j].learnable);
            }
        }
        ++segmentLines;
    }
    EXPECT_EQ(segmentLines, 110u);  // test/data/segment_golden.tsv の行数(空行を除く)
}
