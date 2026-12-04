// mozc.bin を組み立てる側。
// 文字の Mozc データ(connection_single_column.txt・dictionary00〜09.txt。任意で id.def・
// boundary.def・segmenter.def)を読み、mozc.bin を書く。読む側は src/MozcData.cpp。
#include "../include/MozcDataBin.h"

#include "../include/BoundaryRules.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

constexpr const char* kIdDef = "id.def";
constexpr const char* kConnection = "connection_single_column.txt";
constexpr int kDictionaryFiles = 10;
constexpr const char* kBoundaryDef = "boundary.def";
constexpr const char* kSegmenterDef = "segmenter.def";

// 形式。
constexpr uint32_t kHeaderSize = 140;
constexpr uint32_t kSectionCount = 6;
constexpr uint64_t kFooterSize = 8;

bool Fail(std::string* error, const std::string& reason) {
    if (error != nullptr) {
        *error = reason;
    }
    return false;
}

// 途中で作った一時ファイル(outPath の隣)を、失敗のときに片付ける。
// 片付けの中で例外が出ても、外へは出さない(元の失敗の理由を返すため)。
void RemoveTemporaryQuietly(const std::string& outPath) {
    try {
        std::string temporary = outPath;
        temporary += ".tmp";
        std::error_code removeError;
        std::filesystem::remove(temporary, removeError);
    } catch (...) {
    }
}

// ファイル全体を読む。開けなければ false。
bool ReadWholeFile(const std::filesystem::path& path, std::string* text) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad()) {
        return false;
    }
    *text = buffer.str();
    return true;
}

// 空白(スペース・タブ・改行・\r)で区切られた整数を、順に読む(src/MozcData.cpp と同じ)。
class IntegerReader {
public:
    explicit IntegerReader(const std::string& text) : text_(text) {}

    bool Next(int64_t* value) {
        return NextRange(value, std::numeric_limits<int64_t>::min(),
                         std::numeric_limits<int64_t>::max());
    }

    bool AtEnd() const {
        for (size_t i = pos_; i < text_.size(); ++i) {
            if (!IsSpace(text_[i])) {
                return false;
            }
        }
        return true;
    }

private:
    static bool IsSpace(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
               c == '\v';
    }

    bool NextRange(int64_t* value, int64_t low, int64_t high) {
        size_t i = pos_;
        while (i < text_.size() && IsSpace(text_[i])) {
            ++i;
        }
        if (i >= text_.size()) {
            pos_ = i;
            return false;
        }
        const size_t start = i;
        if (text_[i] == '+' || text_[i] == '-') {
            ++i;
        }
        const size_t digitsStart = i;
        while (i < text_.size() && text_[i] >= '0' && text_[i] <= '9') {
            ++i;
        }
        if (i == digitsStart) {
            pos_ = i;
            return false;
        }
        if (i < text_.size() && !IsSpace(text_[i])) {
            pos_ = i;
            return false;
        }
        long long parsed = 0;
        try {
            parsed = std::stoll(text_.substr(start, i - start));
        } catch (...) {
            pos_ = i;
            return false;
        }
        pos_ = i;
        if (parsed < low || parsed > high) {
            return false;
        }
        *value = static_cast<int64_t>(parsed);
        return true;
    }

    const std::string& text_;
    size_t pos_ = 0;
};

// UTF-8 の文字数(src/MozcData.cpp と同じ)。
size_t Utf8Length(const std::string& text) {
    size_t count = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

// 行末の \r を除いた行を、順に返す。
class LineReader {
public:
    explicit LineReader(const std::string& text) : stream_(text) {}

    bool Next(std::string* line) {
        if (!std::getline(stream_, *line)) {
            return false;
        }
        if (!line->empty() && line->back() == '\r') {
            line->pop_back();
        }
        return true;
    }

private:
    std::istringstream stream_;
};

// 行を、区切りの文字で分ける(src/MozcData.cpp と同じ)。
std::vector<std::string> SplitLine(const std::string& line, char delimiter) {
    std::vector<std::string> fields;
    std::string field;
    std::istringstream stream(line);
    while (std::getline(stream, field, delimiter)) {
        fields.push_back(field);
    }
    if (!line.empty() && line.back() == delimiter) {
        fields.push_back(std::string());
    }
    return fields;
}

// 整数として読めるか(前後の空白は許さない)。
bool ParseInt(const std::string& text, int32_t* value) {
    if (text.empty()) {
        return false;
    }
    try {
        size_t consumed = 0;
        const long parsed = std::stol(text, &consumed);
        if (consumed != text.size()) {
            return false;
        }
        *value = static_cast<int32_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

void AppendU32(std::string* out, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out->push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

void WriteU32(char* out, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out[i] = static_cast<char>((value >> (8 * i)) & 0xFF);
    }
}

void WriteU64(char* out, uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        out[i] = static_cast<char>((value >> (8 * i)) & 0xFF);
    }
}

// 品詞名(id.def の2列目)を、番号ごとに読む(src/MozcData.cpp の文字の経路と同じ)。
std::vector<std::string> ReadPosNames(const std::string& text, int32_t n) {
    std::vector<std::string> posNames(static_cast<size_t>(n));
    LineReader lines(text);
    std::string line;
    while (lines.Next(&line)) {
        std::vector<std::string> fields;
        std::istringstream stream(line);
        std::string field;
        while (stream >> field) {
            fields.push_back(field);
        }
        if (fields.size() < 2) {
            continue;
        }
        int32_t number = 0;
        if (!ParseInt(fields[0], &number)) {
            continue;
        }
        if (number < 0 || number >= n) {
            continue;
        }
        posNames[static_cast<size_t>(number)] = fields[1];
    }
    return posNames;
}

}  // namespace

namespace MozcDataBin {

namespace {

bool BuildImpl(const std::filesystem::path& base, const std::string& outPath,
               std::string* error) {
    // ---- つながり表(int16) ----
    std::string connectionText;
    if (!ReadWholeFile(base / kConnection, &connectionText)) {
        return Fail(error, std::string("必要なファイルが無い: ") +
                                (base / kConnection).string());
    }
    int64_t n64 = 0;
    {
        IntegerReader reader(connectionText);
        if (!reader.Next(&n64)) {
            return Fail(error, "つながり表の先頭行が整数でない");
        }
        if (n64 < 1) {
            return Fail(error, "つながり表の N が1以上でない");
        }
        if (n64 > std::numeric_limits<int32_t>::max()) {
            return Fail(error, "つながり表の N が int32 の範囲を超えている");
        }
    }
    const uint32_t n32 = static_cast<uint32_t>(n64);
    std::vector<int16_t> connection;
    {
        IntegerReader reader(connectionText);
        int64_t unused = 0;
        reader.Next(&unused);  // N を読み飛ばす
        const uint64_t expected = static_cast<uint64_t>(n32) * static_cast<uint64_t>(n32);
        if (expected > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
            return Fail(error, "つながり表が大きすぎる");
        }
        // 値が N×N 個に足りるかを、reserve の前に、ファイル全体の長さで確かめる
        // (src/MozcData.cpp の文字の経路と同じ)。1個の値は、最低でも「1文字+区切り1文字」
        // (最後の1個だけ区切りが無い)なので、ファイル全体が 2×N×N-1 バイトより短ければ、
        // 値は N×N 個に足りない。これで、N が極端に大きいときの、巨大な reserve と
        // out_of_memory を避ける。
        const uint64_t minimumBytes = expected > 0 ? 2 * expected - 1 : expected;
        if (static_cast<uint64_t>(connectionText.size()) < minimumBytes) {
            return Fail(error, "つながり表の値が N×N に足りない");
        }
        connection.reserve(static_cast<size_t>(expected));
        int64_t value = 0;
        while (reader.Next(&value)) {
            if (connection.size() >= expected) {
                return Fail(error, "つながり表の値が多い");
            }
            if (value < std::numeric_limits<int16_t>::min() ||
                value > std::numeric_limits<int16_t>::max()) {
                return Fail(error, "つながり表の値が int16 に収まらない");
            }
            connection.push_back(static_cast<int16_t>(value));
        }
        if (!reader.AtEnd()) {
            return Fail(error, "つながり表に、整数でない値がある");
        }
        if (connection.size() != expected) {
            return Fail(error, "つながり表の値が N×N と違う");
        }
    }

    // ---- 辞書(読みごとにまとめて、同じ読みの中は辞書の順) ----
    std::map<std::string, std::vector<MozcData::Word>> grouped;
    std::string surface;
    uint64_t totalWords = 0;
    size_t maxReadingLength = 0;
    for (int i = 0; i < kDictionaryFiles; ++i) {
        std::ostringstream name;
        name << "dictionary" << (i < 10 ? "0" : "") << i << ".txt";
        std::string text;
        if (!ReadWholeFile(base / name.str(), &text)) {
            return Fail(error, std::string("必要なファイルが無い: ") +
                                    (base / name.str()).string());
        }
        LineReader lines(text);
        std::string line;
        while (lines.Next(&line)) {
            const std::vector<std::string> fields = SplitLine(line, '\t');
            if (fields.size() != 5) {
                continue;
            }
            int32_t lid = 0;
            int32_t rid = 0;
            int32_t cost = 0;
            if (!ParseInt(fields[1], &lid) || !ParseInt(fields[2], &rid) ||
                !ParseInt(fields[3], &cost)) {
                continue;
            }
            if (lid < 0 || static_cast<uint32_t>(lid) >= n32 || rid < 0 ||
                static_cast<uint32_t>(rid) >= n32) {
                continue;
            }
            if (surface.size() + fields[4].size() >
                std::numeric_limits<uint32_t>::max()) {
                return Fail(error, "表記が uint32 の範囲を超えている");
            }
            MozcData::Word word{};
            word.surfaceOffset = static_cast<uint32_t>(surface.size());
            word.surfaceLength = static_cast<uint32_t>(fields[4].size());
            word.lid = lid;
            word.rid = rid;
            word.cost = cost;
            surface += fields[4];

            const std::string& reading = fields[0];
            grouped[reading].push_back(word);
            ++totalWords;
            maxReadingLength = std::max(maxReadingLength, Utf8Length(reading));
        }
    }
    if (totalWords > std::numeric_limits<uint32_t>::max()) {
        return Fail(error, "語の数が uint32 の範囲を超えている");
    }
    if (grouped.size() > std::numeric_limits<uint32_t>::max()) {
        return Fail(error, "読みの種類が uint32 の範囲を超えている");
    }
    if (maxReadingLength > std::numeric_limits<uint32_t>::max()) {
        return Fail(error, "読みの長さが uint32 の範囲を超えている");
    }

    // 読みのバイト順(std::string の operator< と同じ比較)に、語と索引を並べる。
    std::vector<MozcData::Word> words;
    words.reserve(static_cast<size_t>(totalWords));
    std::string readingKeys;
    std::vector<ReadingHead> readingIndex;
    readingIndex.reserve(grouped.size());
    for (const auto& entry : grouped) {
        if (words.size() > std::numeric_limits<uint32_t>::max() ||
            readingKeys.size() + entry.first.size() >
                std::numeric_limits<uint32_t>::max()) {
            return Fail(error, "読みの索引が uint32 の範囲を超えている");
        }
        ReadingHead head{};
        head.keyOffset = static_cast<uint32_t>(readingKeys.size());
        head.keyLength = static_cast<uint32_t>(entry.first.size());
        head.wordOffset = static_cast<uint32_t>(words.size());
        head.wordCount = static_cast<uint32_t>(entry.second.size());
        readingKeys += entry.first;
        words.insert(words.end(), entry.second.begin(), entry.second.end());
        readingIndex.push_back(head);
    }

    // ---- 区切り規則 ----
    // 文字の経路と同じ BoundaryRules::Parse で組み立てる。無い・読めない・壊れているときは、
    // 文字の経路と同じ status 文字列を記録して present = 0 にする。
    uint32_t present = 0;
    std::string status;
    std::vector<uint64_t> boundaryBits;
    std::vector<int32_t> prefixPenalties;
    std::vector<int32_t> suffixPenalties;
    {
        std::error_code ec;
        const bool hasId = std::filesystem::is_regular_file(base / kIdDef, ec) && !ec;
        const bool hasBoundary =
            std::filesystem::is_regular_file(base / kBoundaryDef, ec) && !ec;
        const bool hasSegmenter =
            std::filesystem::is_regular_file(base / kSegmenterDef, ec) && !ec;
        if (!hasBoundary && !hasSegmenter) {
            status = std::string(kBoundaryDef) + " と " + kSegmenterDef + " が無い";
        } else if (!hasBoundary) {
            status = std::string(kBoundaryDef) + " が無い";
        } else if (!hasSegmenter) {
            status = std::string(kSegmenterDef) + " が無い";
        } else if (!hasId) {
            status = std::string(kIdDef) + " が無い";
        } else {
            std::string boundaryText;
            std::string segmenterText;
            std::string idText;
            bool readable = true;
            if (!ReadWholeFile(base / kBoundaryDef, &boundaryText)) {
                status = std::string("読めない: ") + kBoundaryDef;
                readable = false;
            } else if (!ReadWholeFile(base / kSegmenterDef, &segmenterText)) {
                status = std::string("読めない: ") + kSegmenterDef;
                readable = false;
            } else if (!ReadWholeFile(base / kIdDef, &idText)) {
                status = std::string("読めない: ") + kIdDef;
                readable = false;
            }
            if (readable) {
                const std::vector<std::string> posNames = ReadPosNames(idText, n32);
                std::string parseError;
                std::unique_ptr<BoundaryRules> rules =
                    BoundaryRules::Parse(posNames, boundaryText, segmenterText, &parseError);
                if (rules == nullptr) {
                    status = "規則が壊れている: " + parseError;
                } else {
                    present = 1;
                    boundaryBits = rules->boundaryBits();
                    prefixPenalties = rules->prefixPenalties();
                    suffixPenalties = rules->suffixPenalties();
                }
            }
        }
    }

    std::string boundary;
    AppendU32(&boundary, present);
    AppendU32(&boundary, static_cast<uint32_t>(status.size()));
    boundary += status;
    while (boundary.size() % 8 != 0) {
        boundary.push_back('\0');
    }
    if (present == 1) {
        boundary.append(reinterpret_cast<const char*>(boundaryBits.data()),
                        boundaryBits.size() * sizeof(uint64_t));
        boundary.append(reinterpret_cast<const char*>(prefixPenalties.data()),
                        prefixPenalties.size() * sizeof(int32_t));
        boundary.append(reinterpret_cast<const char*>(suffixPenalties.data()),
                        suffixPenalties.size() * sizeof(int32_t));
    }

    // ---- 区間の大きさと位置(各区間は 4 バイト整列) ----
    struct Section {
        const char* data;
        uint64_t size;
    };
    std::array<Section, kSectionCount> sections{{
        {reinterpret_cast<const char*>(connection.data()),
         static_cast<uint64_t>(connection.size()) * sizeof(int16_t)},
        {reinterpret_cast<const char*>(words.data()),
         static_cast<uint64_t>(words.size()) * sizeof(MozcData::Word)},
        {surface.data(), static_cast<uint64_t>(surface.size())},
        {reinterpret_cast<const char*>(readingIndex.data()),
         static_cast<uint64_t>(readingIndex.size()) * sizeof(ReadingHead)},
        {readingKeys.data(), static_cast<uint64_t>(readingKeys.size())},
        {boundary.data(), static_cast<uint64_t>(boundary.size())},
    }};
    std::array<uint64_t, kSectionCount> offsets{};
    uint64_t totalSize = kHeaderSize;
    for (uint32_t i = 0; i < kSectionCount; ++i) {
        totalSize = (totalSize + 3) & ~uint64_t{3};
        offsets[i] = totalSize;
        totalSize += sections[i].size;
    }
    totalSize += kFooterSize;

    std::array<char, kHeaderSize> header{};
    std::memcpy(header.data(), kMagic, 8);
    WriteU32(header.data() + 8, kFormatVersion);
    WriteU32(header.data() + 12, kHeaderSize);
    WriteU64(header.data() + 16, totalSize);
    WriteU32(header.data() + 24, n32);
    WriteU32(header.data() + 28, static_cast<uint32_t>(words.size()));
    WriteU32(header.data() + 32, static_cast<uint32_t>(maxReadingLength));
    WriteU32(header.data() + 36, static_cast<uint32_t>(readingIndex.size()));
    WriteU32(header.data() + 40, kSectionCount);
    for (uint32_t i = 0; i < kSectionCount; ++i) {
        WriteU64(header.data() + 44 + i * 16, offsets[i]);
        WriteU64(header.data() + 44 + i * 16 + 8, sections[i].size);
    }

    // ---- 書く(一時ファイルは outPath の隣。書き終わってから outPath に置く) ----
    const std::string temporary = outPath + ".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return Fail(error, "mozc.bin を書けない: " + temporary);
    }
    const auto removeTemporary = [&temporary]() {
        std::error_code removeError;
        std::filesystem::remove(temporary, removeError);
    };

    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    uint64_t position = kHeaderSize;
    for (uint32_t i = 0; i < kSectionCount && out.good(); ++i) {
        while (position < offsets[i]) {
            out.put('\0');
            ++position;
        }
        out.write(sections[i].data, static_cast<std::streamsize>(sections[i].size));
        position += sections[i].size;
    }
    if (out.good()) {
        std::array<char, kFooterSize> footer{};
        WriteU64(footer.data(), totalSize);
        out.write(footer.data(), static_cast<std::streamsize>(footer.size()));
    }
    out.flush();
    const bool wrote = out.good();
    out.close();
    if (!wrote) {
        removeTemporary();
        return Fail(error, "mozc.bin の書き込みに失敗した");
    }

    std::error_code renameError;
    std::filesystem::rename(temporary, outPath, renameError);
    if (renameError) {
        removeTemporary();
        return Fail(error, "mozc.bin を置けない: " + outPath + ": " +
                                renameError.message());
    }
    return true;
}

}  // namespace

// 失敗なら false と *error(例外を投げない)。中断の理由(巨大な入力・
// 壊れた入力)で std::bad_alloc などが外へ出ないよう、全体を受け止める。
bool Build(const std::string& dir, const std::string& outPath, std::string* error) {
    try {
        return BuildImpl(std::filesystem::path(dir), outPath, error);
    } catch (const std::bad_alloc&) {
        RemoveTemporaryQuietly(outPath);
        return Fail(error, "メモリが足りない");
    } catch (const std::exception& e) {
        RemoveTemporaryQuietly(outPath);
        return Fail(error, std::string("mozc.bin の組み立てに失敗した: ") + e.what());
    } catch (...) {
        RemoveTemporaryQuietly(outPath);
        return Fail(error, "mozc.bin の組み立てに失敗した");
    }
}

}  // namespace MozcDataBin
