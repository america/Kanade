#include "../include/MozcData.h"

#include "../include/MozcDataBin.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// mozc.bin のマッピング。定義はヘッダの前方宣言と対応する、大域名前空間に置く
// (無名の名前空間の型は、ヘッダの前方宣言と別の型になるため。設計書 4.2 の注)。
struct Mmap {
#ifdef _WIN32
    HANDLE file = INVALID_HANDLE_VALUE;
    HANDLE mappingHandle = nullptr;
    void* base = nullptr;
    size_t size = 0;

    ~Mmap() {
        if (base != nullptr) {
            UnmapViewOfFile(base);
        }
        if (mappingHandle != nullptr) {
            CloseHandle(mappingHandle);
        }
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
        }
    }

    static std::unique_ptr<Mmap> Open(const std::string& path, std::string* error) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        if (wlen <= 0) {
            if (error != nullptr) *error = "mozc.bin のパス変換に失敗";
            return nullptr;
        }
        std::wstring wpath(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wpath.data(), wlen);

        HANDLE hFile = CreateFileW(
            wpath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) {
            if (error != nullptr) *error = "mozc.bin を開けない";
            return nullptr;
        }
        LARGE_INTEGER fsize {};
        if (!GetFileSizeEx(hFile, &fsize) || fsize.QuadPart <= 0) {
            if (error != nullptr) *error = "mozc.bin の大きさを取れないか空";
            CloseHandle(hFile);
            return nullptr;
        }
        HANDLE hMap = CreateFileMappingW(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (hMap == nullptr) {
            if (error != nullptr) *error = "mozc.bin のファイルマッピングを作れない";
            CloseHandle(hFile);
            return nullptr;
        }
        void* view = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
        if (view == nullptr) {
            if (error != nullptr) *error = "mozc.bin を MapViewOfFile できない";
            CloseHandle(hMap);
            CloseHandle(hFile);
            return nullptr;
        }
        std::unique_ptr<Mmap> m(new Mmap());
        m->file = hFile;
        m->mappingHandle = hMap;
        m->base = view;
        m->size = static_cast<size_t>(fsize.QuadPart);
        return m;
    }
#else
    int fd = -1;
    void* base = nullptr;
    size_t size = 0;

    ~Mmap() {
        if (base != nullptr && base != MAP_FAILED) {
            munmap(base, size);
        }
        if (fd >= 0) {
            close(fd);
        }
    }

    // path を読み取り専用で開いて mmap する。失敗なら nullptr と理由。
    static std::unique_ptr<Mmap> Open(const std::string& path, std::string* error) {
        const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            if (error != nullptr) {
                *error = "mozc.bin を開けない: " + std::string(std::strerror(errno));
            }
            return nullptr;
        }
        struct stat status {};
        if (fstat(fd, &status) != 0) {
            if (error != nullptr) {
                *error = "mozc.bin の大きさを取れない: " + std::string(std::strerror(errno));
            }
            close(fd);
            return nullptr;
        }
        if (!S_ISREG(status.st_mode)) {
            if (error != nullptr) {
                *error = "mozc.bin が正規ファイルでない";
            }
            close(fd);
            return nullptr;
        }
        if (status.st_size <= 0) {
            if (error != nullptr) {
                *error = "mozc.bin が空";
            }
            close(fd);
            return nullptr;
        }
        const size_t size = static_cast<size_t>(status.st_size);
        void* base = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (base == MAP_FAILED) {
            if (error != nullptr) {
                *error = "mozc.bin を mmap できない: " + std::string(std::strerror(errno));
            }
            close(fd);
            return nullptr;
        }
        std::unique_ptr<Mmap> mapping(new Mmap());
        mapping->fd = fd;
        mapping->base = base;
        mapping->size = size;
        return mapping;
    }
#endif
};

namespace {

// 必須の12ファイル(この順に読む)。dictionary00〜09 の順は、読み込みの順(4.1)。
constexpr const char* kIdDef = "id.def";
constexpr const char* kConnection = "connection_single_column.txt";
constexpr int kDictionaryFiles = 10;
constexpr const char* kMozcBin = "mozc.bin";

// mozc.bin の形式(設計書 3.)。
constexpr uint32_t kBinHeaderSize = 140;
constexpr uint32_t kBinSectionCount = 6;
constexpr uint64_t kBinFooterSize = 8;
constexpr size_t kBinSectionTableOffset = 44;

// text が prefix で始まるか。
bool StartsWith(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

// id.def の「一般名詞」を表す品詞名の先頭。
constexpr const char* kGeneralNounPrefix = "名詞,一般,*,*,*,*,*";

// 任意の2ファイル(2段目の設計書 3.1)。2つとも在るときだけ読む。
constexpr const char* kBoundaryDef = "boundary.def";
constexpr const char* kSegmenterDef = "segmenter.def";

// ファイル全体を読む。開けなければ空(呼ぶ側で、ファイルの有無を別に確かめる)。
std::string ReadWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return std::string();
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// 空白(スペース・タブ・改行・\r)で区切られた整数を、順に読む。
// 整数として読めない値が1つでもあれば、false を返す(末尾の空白は許す)。
class IntegerReader {
public:
    explicit IntegerReader(const std::string& text) : text_(text) {}

    // 次の整数を1つ読む。読めれば true。
    bool Next(int32_t* value) {
        int64_t wide = 0;
        if (!NextRange(&wide, std::numeric_limits<int32_t>::min(),
                       std::numeric_limits<int32_t>::max())) {
            return false;
        }
        *value = static_cast<int32_t>(wide);
        return true;
    }

    // 次の整数を1つ、int64 で読む(つながり表の先頭行 N 用)。int64 に入らなければ false。
    bool Next64(int64_t* value) {
        return NextRange(value, std::numeric_limits<int64_t>::min(),
                         std::numeric_limits<int64_t>::max());
    }

    // 残りが、空白だけか。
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

    // 次の整数を1つ読み、[low, high] の範囲に入っていれば true。範囲の外(整数として
    // 読めない値、int64 からあふれる値を含む)なら false。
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

// UTF-8 の文字数を数える(先頭のバイトが 0b10xxxxxx の、続きのバイトは数えない)。
size_t Utf8Length(const std::string& text) {
    size_t count = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

// 行を、区切りの文字で分ける。末尾の \r は除く。
std::vector<std::string> SplitLine(const std::string& line, char delimiter) {
    std::vector<std::string> fields;
    std::string field;
    std::istringstream stream(line);
    while (std::getline(stream, field, delimiter)) {
        fields.push_back(field);
    }
    // 末尾に区切りがあるとき、最後の空の欄を残す(getline が捨てるため)。
    if (!line.empty() && line.back() == delimiter) {
        fields.push_back(std::string());
    }
    return fields;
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

// ヘッダの u32・u64 を読む(リトルエンディアン。設計書 3.)。
uint32_t ReadU32(const char* bytes) {
    uint32_t value = 0;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

uint64_t ReadU64(const char* bytes) {
    uint64_t value = 0;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

}  // namespace

std::string MozcData::DefaultDir(const std::string& xdgDataHome,
                                 const std::string& home) {
    if (!xdgDataHome.empty()) {
        return (std::filesystem::path(xdgDataHome) / "kanade" / "mozc").string();
    }
    return (std::filesystem::path(home) / ".local" / "share" / "kanade" / "mozc")
        .string();
}

std::unique_ptr<MozcData> MozcData::Load(const std::string& dir, std::string* error) {
    auto fail = [error](const std::string& reason) -> std::unique_ptr<MozcData> {
        if (error != nullptr) {
            *error = reason;
        }
        return nullptr;
    };

    // 設計書 5.1: 失敗したら nullptr と理由を返す(例外を投げない)。下の処理のどこで例外
    // (std::bad_alloc、std::length_error、std::stoll の std::invalid_argument など)が出ても、
    // ここで受けて、失敗にする。実際の読み込みは、LoadBody が行う。
    try {
        std::unique_ptr<MozcData> data = LoadBody(dir, fail);
        if (data != nullptr && error != nullptr) {
            error->clear();
        }
        return data;
    } catch (const std::exception& e) {
        return fail(std::string("読み込み中の例外: ") + e.what());
    }
}

MozcData::~MozcData() = default;

std::unique_ptr<MozcData> LoadBody(
    const std::string& dir,
    const std::function<std::unique_ptr<MozcData>(const std::string&)>& fail) {
    const std::filesystem::path base(dir);
    std::error_code ec;

    // 設計書 2.1: mozc.bin が正規ファイルなら mmap 経路。正規ファイルでない(ディレクトリ・
    // 壊れたシンボリックリンク・その他)なら「無い」として文字の経路。
    const std::filesystem::path binPath = base / kMozcBin;
    if (std::filesystem::is_regular_file(binPath, ec) && !ec) {
        std::string openError;
        std::unique_ptr<Mmap> mapping = Mmap::Open(binPath.string(), &openError);
        if (mapping == nullptr) {
            return fail(openError);
        }

        const char* bytes = static_cast<const char*>(mapping->base);
        const uint64_t fileSize = static_cast<uint64_t>(mapping->size);

        // 設計書 3. の、開くときの検査(語の表・読みの索引の中身は走査しない)。
        if (fileSize < static_cast<uint64_t>(kBinHeaderSize) + kBinFooterSize) {
            return fail("mozc.bin: ヘッダより短い");
        }
        if (std::memcmp(bytes, MozcDataBin::kMagic, 8) != 0) {
            return fail("mozc.bin: マジックが違う");
        }
        if (ReadU32(bytes + 8) != MozcDataBin::kFormatVersion) {
            return fail("mozc.bin: 形式の番号が違う");
        }
        if (ReadU32(bytes + 12) != kBinHeaderSize) {
            return fail("mozc.bin: ヘッダの大きさが違う");
        }
        const uint64_t headerTotalSize = ReadU64(bytes + 16);
        const uint32_t n32 = ReadU32(bytes + 24);
        const uint32_t wordCount32 = ReadU32(bytes + 28);
        const uint32_t maxReadingLength32 = ReadU32(bytes + 32);
        const uint32_t readingCount32 = ReadU32(bytes + 36);
        if (ReadU32(bytes + 40) != kBinSectionCount) {
            return fail("mozc.bin: 区間の数が違う");
        }
        if (headerTotalSize != fileSize) {
            return fail("mozc.bin: ヘッダの大きさが、ファイルの大きさと違う");
        }
        if (ReadU64(bytes + fileSize - kBinFooterSize) != fileSize) {
            return fail("mozc.bin: 末尾の大きさが、ファイルの大きさと違う");
        }
        if (n32 < 1) {
            return fail("mozc.bin: つながり表の N が1以上でない");
        }
        if (n32 > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
            return fail("mozc.bin: つながり表の N が int32 の範囲を超えている");
        }

        std::array<uint64_t, kBinSectionCount> offsets{};
        std::array<uint64_t, kBinSectionCount> sizes{};
        const uint64_t limit = fileSize - kBinFooterSize;  // 末尾の totalSize の手前まで
        for (uint32_t i = 0; i < kBinSectionCount; ++i) {
            const uint64_t offset = ReadU64(bytes + kBinSectionTableOffset + i * 16);
            const uint64_t size = ReadU64(bytes + kBinSectionTableOffset + i * 16 + 8);
            if (offset % 4 != 0) {
                return fail("mozc.bin: 区間の offset が 4 の倍数でない");
            }
            if (offset < kBinHeaderSize) {
                return fail("mozc.bin: 区間の offset がヘッダの中");
            }
            if (offset > limit || size > limit - offset) {
                return fail("mozc.bin: 区間がファイルの外");
            }
            offsets[i] = offset;
            sizes[i] = size;
        }

        // 区間の大きさが、ちょうど。ヘッダの値と区間の整合も兼ねる。
        const uint64_t n64 = n32;
        if (n64 > std::numeric_limits<uint64_t>::max() / n64) {
            return fail("mozc.bin: N×N が大きすぎる");
        }
        const uint64_t nSquared = n64 * n64;
        if (nSquared > std::numeric_limits<uint64_t>::max() / 2) {
            return fail("mozc.bin: つながり表が大きすぎる");
        }
        if (sizes[0] != nSquared * 2) {
            return fail("mozc.bin: connection 区間の大きさが違う");
        }
        const uint64_t wordCount = wordCount32;
        if (sizes[1] != wordCount * 20) {
            return fail("mozc.bin: words 区間の大きさが違う");
        }
        const uint64_t readingCount = readingCount32;
        if (sizes[3] != readingCount * 16) {
            return fail("mozc.bin: readingIndex 区間の大きさが違う");
        }

        // boundary 区間(設計書 3.)。
        const char* boundary = bytes + offsets[5];
        const uint64_t boundarySize = sizes[5];
        if (boundarySize < 8) {
            return fail("mozc.bin: boundary 区間が短い");
        }
        const uint32_t present = ReadU32(boundary);
        const uint32_t statusLength = ReadU32(boundary + 4);
        if (present != 0 && present != 1) {
            return fail("mozc.bin: boundary の present が 0 でも 1 でもない");
        }
        if (static_cast<uint64_t>(statusLength) > boundarySize - 8) {
            return fail("mozc.bin: boundary の status が区間の外");
        }
        uint64_t statusWithHeader = 8 + static_cast<uint64_t>(statusLength);
        const uint64_t pad = (8 - (statusWithHeader % 8)) % 8;
        statusWithHeader += pad;
        const uint64_t wordsPerRow = (n64 + 63) / 64;
        if (present == 0) {
            if (boundarySize != statusWithHeader) {
                return fail("mozc.bin: boundary 区間の大きさが違う");
            }
        } else {
            if (statusLength != 0) {
                return fail("mozc.bin: boundary の status が空でない");
            }
            const uint64_t required = statusWithHeader + n64 * wordsPerRow * 8 + n64 * 8;
            if (boundarySize != required) {
                return fail("mozc.bin: boundary 区間の大きさが違う");
            }
        }

        auto data = std::unique_ptr<MozcData>(new MozcData());
        data->n_ = static_cast<int32_t>(n32);
        data->wordCount_ = static_cast<size_t>(wordCount);
        data->maxReadingLength_ = static_cast<size_t>(maxReadingLength32);
        data->mmap_ = std::move(mapping);
        data->connection16_ =
            reinterpret_cast<const int16_t*>(bytes + offsets[0]);
        data->words_ = reinterpret_cast<const MozcData::Word*>(bytes + offsets[1]);
        data->wordsCount_ = static_cast<size_t>(wordCount);
        data->surface_ = bytes + offsets[2];
        data->surfaceSize_ = static_cast<size_t>(sizes[2]);
        data->readingIndex_ = reinterpret_cast<const MozcDataBin::ReadingHead*>(
            bytes + offsets[3]);
        data->readingCount_ = static_cast<size_t>(readingCount);
        data->readingKeys_ = bytes + offsets[4];
        data->readingKeysSize_ = static_cast<size_t>(sizes[4]);

        if (present == 1) {
            const char* table = boundary + statusWithHeader;
            const size_t bitCount = static_cast<size_t>(wordsPerRow * n64);
            std::vector<uint64_t> boundaryBits(bitCount);
            std::memcpy(boundaryBits.data(), table, bitCount * sizeof(uint64_t));
            const char* afterBits = table + bitCount * sizeof(uint64_t);
            std::vector<int32_t> prefixPenalties(static_cast<size_t>(n64));
            std::vector<int32_t> suffixPenalties(static_cast<size_t>(n64));
            std::memcpy(prefixPenalties.data(), afterBits,
                        static_cast<size_t>(n64) * sizeof(int32_t));
            std::memcpy(suffixPenalties.data(),
                        afterBits + static_cast<size_t>(n64) * sizeof(int32_t),
                        static_cast<size_t>(n64) * sizeof(int32_t));
            data->boundaryRules_ = BoundaryRules::FromBuilt(
                data->n_, boundaryBits, prefixPenalties, suffixPenalties);
            if (data->boundaryRules_ == nullptr) {
                return fail("mozc.bin: boundary 区間を読めない");
            }
            data->boundaryRulesStatus_.clear();
        } else {
            data->boundaryRules_.reset();
            data->boundaryRulesStatus_.assign(
                boundary + 8, static_cast<size_t>(statusLength));
        }

        // id.def(一般名詞)は、mozc.bin に入れず、ディレクトリから今までどおり読む(設計書 2.2)。
        const std::filesystem::path idPath = base / kIdDef;
        if (!std::filesystem::is_regular_file(idPath, ec) || ec) {
            return fail("必要なファイルが無い: " + idPath.string());
        }
        {
            const std::string text = ReadWholeFile(idPath);
            LineReader lines(text);
            std::string line;
            while (lines.Next(&line)) {
                const size_t space = line.find(' ');
                if (space == std::string::npos) {
                    continue;
                }
                int32_t number = 0;
                if (!ParseInt(line.substr(0, space), &number)) {
                    continue;
                }
                const std::string name = line.substr(space + 1);
                if (name.rfind(kGeneralNounPrefix, 0) == 0) {
                    data->generalNoun_ = number;
                    break;
                }
            }
            if (data->generalNoun_ < 0) {
                return fail("id.def に一般名詞が無い");
            }
        }
        return data;
    }

    // ---- 文字の経路(今の読み込み + 索引の直し。設計書 2.3) ----

    // 12ファイルが全部あるか(空のファイルは、あるものとして扱う)。
    std::array<std::string, 2 + kDictionaryFiles> names;
    names[0] = kIdDef;
    names[1] = kConnection;
    for (int i = 0; i < kDictionaryFiles; ++i) {
        std::ostringstream name;
        name << "dictionary" << (i < 10 ? "0" : "") << i << ".txt";
        names[2 + i] = name.str();
    }
    for (const std::string& name : names) {
        const std::filesystem::path path = base / name;
        if (!std::filesystem::is_regular_file(path, ec) || ec) {
            return fail("必要なファイルが無い: " + path.string());
        }
    }

    auto data = std::unique_ptr<MozcData>(new MozcData());

    // つながり表: 先頭行が N。続く値が、ちょうど N×N 個。
    {
        const std::string text = ReadWholeFile(base / kConnection);
        IntegerReader reader(text);
        // N は int64 で読む。int32 に丸めると、4294967297 が 1 になって、値が足りなくても
        // ちょうど合ってしまう(最終レビュー 2026-11-22 の必須1(b))。
        int64_t n64 = 0;
        if (!reader.Next64(&n64)) {
            return fail("つながり表の先頭行が整数でない");
        }
        if (n64 < 1) {
            return fail("つながり表の N が1以上でない");
        }
        if (n64 > std::numeric_limits<int32_t>::max()) {
            return fail("つながり表の N が int32 の範囲を超えている");
        }
        const int32_t n = static_cast<int32_t>(n64);
        const int64_t expected = n64 * n64;
        // 値が足りるかを、N×N 個の領域を取る前に確かめる。1個の値は、最低でも「1文字+区切り
        // 1文字」(最後の1個だけ区切りが無い)なので、ファイル全体が 2×N×N-1 バイトより短ければ、
        // 値は N×N 個に足りない。これで、N が極端に大きいときの、巨大な reserve と out_of_memory
        // を避ける。N の上限の固定値は使わない(最終レビュー 2026-11-22 の必須1(a))。
        const int64_t minimumBytes =
            expected > 0 ? 2 * expected - 1 : expected;
        if (static_cast<int64_t>(text.size()) < minimumBytes) {
            return fail("つながり表の値が N×N に足りない");
        }
        data->n_ = n;
        data->connection_.reserve(static_cast<size_t>(expected));
        int32_t value = 0;
        while (reader.Next(&value)) {
            if (data->connection_.size() >= static_cast<size_t>(expected)) {
                return fail("つながり表の値が多い");
            }
            data->connection_.push_back(value);
        }
        if (!reader.AtEnd()) {
            return fail("つながり表に、整数でない値がある");
        }
        if (data->connection_.size() != static_cast<size_t>(expected)) {
            return fail("つながり表の値が N×N と違う");
        }
    }

    // id.def: 「番号 品詞名」。分けられない行は読み飛ばす。一般名詞が無ければ失敗。
    {
        const std::string text = ReadWholeFile(base / kIdDef);
        LineReader lines(text);
        std::string line;
        while (lines.Next(&line)) {
            const size_t space = line.find(' ');
            if (space == std::string::npos) {
                continue;
            }
            int32_t number = 0;
            if (!ParseInt(line.substr(0, space), &number)) {
                continue;
            }
            const std::string name = line.substr(space + 1);
            if (name.rfind(kGeneralNounPrefix, 0) == 0) {
                data->generalNoun_ = number;
                break;
            }
        }
        if (data->generalNoun_ < 0) {
            return fail("id.def に一般名詞が無い");
        }
    }

    // 辞書: dictionary00〜09 の順に、1行ずつ。次の行は読み飛ばす(失敗にしない)。
    //   - 5列でない行(6列目つきの行、空行)
    //   - 左・右の品詞番号、コストが、整数として読めない行
    //   - 品詞番号が 0 以上 N 未満でない行
    for (int i = 0; i < kDictionaryFiles; ++i) {
        std::ostringstream name;
        name << "dictionary" << (i < 10 ? "0" : "") << i << ".txt";
        const std::string text = ReadWholeFile(base / name.str());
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
            if (lid < 0 || lid >= data->n_ || rid < 0 || rid >= data->n_) {
                continue;
            }
            MozcData::Word word;
            word.surfaceOffset = static_cast<uint32_t>(data->surfaces_.size());
            word.surfaceLength = static_cast<uint32_t>(fields[4].size());
            word.lid = lid;
            word.rid = rid;
            word.cost = cost;
            data->surfaces_ += fields[4];

            const std::string& reading = fields[0];
            data->entries_[reading].push_back(word);
            ++data->wordCount_;
            data->maxReadingLength_ =
                std::max(data->maxReadingLength_, Utf8Length(reading));
        }
    }

    // 任意の2ファイル(boundary.def・segmenter.def)。2つとも在るときだけ読む。
    // 無い・読めない・規則が壊れている: boundaryRules_ は nullptr で、理由を入れる。Load は成功のまま。
    {
        const std::filesystem::path boundaryPath = base / kBoundaryDef;
        const std::filesystem::path segmenterPath = base / kSegmenterDef;
        const bool hasBoundary = std::filesystem::is_regular_file(boundaryPath, ec) && !ec;
        const bool hasSegmenter = std::filesystem::is_regular_file(segmenterPath, ec) && !ec;
        if (!hasBoundary && !hasSegmenter) {
            data->boundaryRulesStatus_ =
                std::string(kBoundaryDef) + " と " + kSegmenterDef + " が無い";
        } else if (!hasBoundary) {
            data->boundaryRulesStatus_ = std::string(kBoundaryDef) + " が無い";
        } else if (!hasSegmenter) {
            data->boundaryRulesStatus_ = std::string(kSegmenterDef) + " が無い";
        } else {
            std::string boundaryText;
            std::string segmenterText;
            bool readable = true;
            for (const char* name : {kBoundaryDef, kSegmenterDef}) {
                std::ifstream in(base / name, std::ios::binary);
                if (!in.is_open()) {
                    readable = false;
                    data->boundaryRulesStatus_ = std::string("読めない: ") + name;
                    break;
                }
                std::ostringstream buffer;
                buffer << in.rdbuf();
                if (in.bad()) {
                    readable = false;
                    data->boundaryRulesStatus_ = std::string("読めない: ") + name;
                    break;
                }
                (std::string(name) == kBoundaryDef ? boundaryText : segmenterText) =
                    buffer.str();
            }
            if (readable) {
                // 品詞名は、id.def の2列目を、番号ごとに(N 以上は、読み飛ばす)。
                std::vector<std::string> posNames(static_cast<size_t>(data->n_));
                {
                    const std::string text = ReadWholeFile(base / kIdDef);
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
                        if (number < 0 || number >= data->n_) {
                            continue;
                        }
                        posNames[static_cast<size_t>(number)] = fields[1];
                    }
                }
                std::string parseError;
                data->boundaryRules_ =
                    BoundaryRules::Parse(posNames, boundaryText, segmenterText, &parseError);
                if (data->boundaryRules_ == nullptr) {
                    data->boundaryRulesStatus_ = "規則が壊れている: " + parseError;
                }
            }
        }
    }

    // サジェストの段: entries_ の節へのポインタを、読みのバイト順に並べる(設計書 2.3)。
    // 読みの文字列も語の並びも写さない(entries_ の中の物を指すだけ)。entries_ は、これから先、
    // 変えない(find だけ)ので、再ハッシュの後も節へのポインタは有効。
    data->readingsOrdered_.reserve(data->entries_.size());
    for (const auto& entry : data->entries_) {
        data->readingsOrdered_.push_back(&entry);
    }
    std::sort(data->readingsOrdered_.begin(), data->readingsOrdered_.end(),
              [](const std::pair<const std::string, std::vector<MozcData::Word>>* a,
                 const std::pair<const std::string, std::vector<MozcData::Word>>* b) {
                  return a->first < b->first;
              });

    // 成功: Load が error を空にする(ここには error が無い)。
    return data;
}

MozcData::WordList MozcData::Find(const std::string_view& reading) const {
    if (mmap_) {
        // 読みの索引を二分探索する。触った ReadingHead の位置と長さが範囲内かを確かめ、
        // 外れていれば「その読みは無い」にする(設計書 2.4)。
        const std::string key(reading);
        size_t low = 0;
        size_t high = readingCount_;
        while (low < high) {
            const size_t mid = low + (high - low) / 2;
            const MozcDataBin::ReadingHead& head = readingIndex_[mid];
            const uint64_t keyEnd =
                static_cast<uint64_t>(head.keyOffset) + head.keyLength;
            if (keyEnd > readingKeysSize_) {
                return WordList();
            }
            const int order = key.compare(0, key.size(), readingKeys_ + head.keyOffset,
                                          head.keyLength);
            if (order == 0) {
                const size_t offset = head.wordOffset;
                const size_t count = head.wordCount;
                if (offset > wordsCount_ || count > wordsCount_ - offset) {
                    return WordList();
                }
                return WordList(words_ + offset, words_ + offset + count);
            }
            if (order < 0) {
                high = mid;
            } else {
                low = mid + 1;
            }
        }
        return WordList();
    }

    const auto it = entries_.find(std::string(reading));
    if (it == entries_.end()) {
        return WordList();
    }
    return WordList(&it->second);
}

std::string MozcData::SurfaceOf(const Word& word) const {
    if (mmap_) {
        const uint64_t end =
            static_cast<uint64_t>(word.surfaceOffset) + word.surfaceLength;
        if (end > surfaceSize_) {
            return std::string();
        }
        return std::string(surface_ + word.surfaceOffset, word.surfaceLength);
    }
    return surfaces_.substr(word.surfaceOffset, word.surfaceLength);
}

void MozcData::ForEachReadingWithPrefix(
    const std::string& prefix,
    const std::function<void(const std::string&, const Word&)>& visit) const {
    if (prefix.empty()) {
        return;
    }
    if (mmap_) {
        // readingIndex は読みのバイト順。lower_bound を、範囲を確かめながら行う。
        size_t low = 0;
        size_t high = readingCount_;
        while (low < high) {
            const size_t mid = low + (high - low) / 2;
            const MozcDataBin::ReadingHead& head = readingIndex_[mid];
            const uint64_t keyEnd =
                static_cast<uint64_t>(head.keyOffset) + head.keyLength;
            if (keyEnd > readingKeysSize_) {
                return;
            }
            const std::string key(readingKeys_ + head.keyOffset, head.keyLength);
            if (key < prefix) {
                low = mid + 1;
            } else {
                high = mid;
            }
        }
        for (size_t i = low; i < readingCount_; ++i) {
            const MozcDataBin::ReadingHead& head = readingIndex_[i];
            const uint64_t keyEnd =
                static_cast<uint64_t>(head.keyOffset) + head.keyLength;
            if (keyEnd > readingKeysSize_) {
                return;
            }
            const std::string key(readingKeys_ + head.keyOffset, head.keyLength);
            if (!StartsWith(key, prefix)) {
                break;
            }
            const size_t offset = head.wordOffset;
            const size_t count = head.wordCount;
            if (offset > wordsCount_ || count > wordsCount_ - offset) {
                continue;
            }
            for (size_t j = 0; j < count; ++j) {
                visit(key, words_[offset + j]);
            }
        }
        return;
    }

    // 文字の経路: readingsOrdered_ は、読みのバイト順に並べた entries_ の節へのポインタ。
    const auto it = std::lower_bound(
        readingsOrdered_.begin(), readingsOrdered_.end(), prefix,
        [](const std::pair<const std::string, std::vector<Word>>* entry,
           const std::string& value) { return entry->first < value; });
    for (auto current = it; current != readingsOrdered_.end(); ++current) {
        if (!StartsWith((*current)->first, prefix)) {
            break;  // 読みの順なので、これより後ろに、prefix で始まる読みは無い
        }
        for (const Word& word : (*current)->second) {
            visit((*current)->first, word);
        }
    }
}

int32_t MozcData::TransitionCost(int32_t leftRid, int32_t rightLid) const {
    if (mmap_) {
        if (leftRid < 0 || rightLid < 0 || leftRid >= n_ || rightLid >= n_) {
            return 0;
        }
        return connection16_[static_cast<size_t>(leftRid) * static_cast<size_t>(n_) +
                            static_cast<size_t>(rightLid)];
    }
    return connection_[static_cast<size_t>(leftRid) * static_cast<size_t>(n_) +
                       static_cast<size_t>(rightLid)];
}
