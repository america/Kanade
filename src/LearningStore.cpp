#include "../include/LearningStore.h"

#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

const char* kHeader = ";; kanade learning v1\n";

// text が prefix で始まるか。
bool StartsWith(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

const uint32_t kMaxCount = std::numeric_limits<uint32_t>::max();

// 行をタブで分ける。標準ライブラリに split の関数は無い。
std::vector<std::string> SplitTabs(const std::string& line) {
    std::vector<std::string> columns;
    std::string current;
    for (char c : line) {
        if (c == '\t') {
            columns.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    columns.push_back(current);
    return columns;
}

// ASCII の数字(1文字以上)の並びを uint32_t に変える。
// それ以外(符号、空白、空文字列、UINT32_MAX を超える値)は
// false。例外を投げる std::stoul は使わない。
bool ParseCount(const std::string& text, uint32_t& value) {
    if (text.empty()) {
        return false;
    }
    uint64_t result = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        result = result * 10 + static_cast<uint64_t>(c - '0');
        if (result > kMaxCount) {
            return false;
        }
    }
    value = static_cast<uint32_t>(result);
    return true;
}

}  // namespace

bool LearningStore::Record(const std::string& reading,
                           const std::string& candidate) {
    if (reading.empty() || candidate.empty()) {
        return false;
    }
    if (reading.find_first_of("\t\n\r") != std::string::npos ||
        candidate.find_first_of("\t\n\r") != std::string::npos) {
        return false;
    }
    if (reading.compare(0, 2, ";;") == 0) {
        return false;
    }

    uint32_t& count = counts_[reading][candidate];
    if (count < kMaxCount) {
        ++count;
    }
    return true;
}

uint32_t LearningStore::Count(const std::string& reading,
                              const std::string& candidate) const {
    auto readingIt = counts_.find(reading);
    if (readingIt == counts_.end()) {
        return 0;
    }
    auto candidateIt = readingIt->second.find(candidate);
    if (candidateIt == readingIt->second.end()) {
        return 0;
    }
    return candidateIt->second;
}

// 読みが prefix で始まる記録。並びは読みのバイト順、同じ読みの中は表記のバイト順(std::map の順)。
std::deque<LearnedWord> LearningStore::PrefixMatches(const std::string& prefix) const {
    std::deque<LearnedWord> words;
    if (prefix.empty()) {
        return words;
    }
    for (auto it = counts_.lower_bound(prefix); it != counts_.end(); ++it) {
        if (!StartsWith(it->first, prefix)) {
            break;  // 読みの順なので、これより後ろに、prefix で始まる読みは無い
        }
        for (const auto& candidate : it->second) {
            LearnedWord word;
            word.reading = it->first;
            word.text = candidate.first;
            word.count = candidate.second;
            words.push_back(std::move(word));
        }
    }
    return words;
}

bool LearningStore::Load(const std::string& path) {
    counts_.clear();
    try {
        std::error_code ec;
        fs::file_status status = fs::status(path, ec);
        if (status.type() == fs::file_type::not_found) {
            return true;
        }
        if (!fs::is_regular_file(status)) {
            return false;
        }

        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) {
            return false;
        }

        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty() || line.compare(0, 2, ";;") == 0) {
                continue;
            }
            std::vector<std::string> columns = SplitTabs(line);
            if (columns.size() != 3) {
                continue;
            }
            const std::string& reading = columns[0];
            const std::string& candidate = columns[1];
            if (reading.empty() || candidate.empty()) {
                continue;
            }
            uint32_t value = 0;
            // 回数は 1 から。0 が保存されていたら、正しい行ではない。
            if (!ParseCount(columns[2], value) || value == 0) {
                continue;
            }
            // counts_ に触る前に全部を検査する。operator[] を使うと、
            // 無効な行でも 0 の項目ができてしまう。
            auto readingIt = counts_.find(reading);
            if (readingIt == counts_.end()) {
                readingIt = counts_.emplace(reading, std::map<std::string, uint32_t>())
                                .first;
            }
            auto it = readingIt->second.find(candidate);
            if (it == readingIt->second.end()) {
                readingIt->second.emplace(candidate, value);
            } else if (kMaxCount - it->second < value) {
                it->second = kMaxCount;
            } else {
                it->second += value;
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool LearningStore::Save(const std::string& path) const {
    if (path.empty()) {
        return false;
    }
    try {
        const fs::path target(path);
        const fs::path parent = target.parent_path();
        std::error_code ec;
        if (!parent.empty()) {
            fs::create_directories(parent, ec);
            if (ec) {
                return false;
            }
        }

        const fs::path tempPath = path + ".tmp";
        auto removeTemp = [&tempPath]() {
            std::error_code ignored;
            fs::remove(tempPath, ignored);
        };

        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            removeTemp();
            return false;
        }
        // このファイルは、利用者が打った内容の記録なので、
        // 持ち主だけが読み書きできるようにする。
        fs::permissions(tempPath, fs::perms::owner_read | fs::perms::owner_write,
                        fs::perm_options::replace, ec);
        if (ec) {
            out.close();
            removeTemp();
            return false;
        }

        std::string buffer = kHeader;
        for (const auto& reading : counts_) {
            for (const auto& candidate : reading.second) {
                buffer += reading.first;
                buffer += '\t';
                buffer += candidate.first;
                buffer += '\t';
                buffer += std::to_string(candidate.second);
                buffer += '\n';
            }
        }
        out.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        out.flush();
        if (!out) {
            out.close();
            removeTemp();
            return false;
        }
        out.close();
        if (out.fail()) {
            removeTemp();
            return false;
        }

        fs::rename(tempPath, target, ec);
        if (ec) {
            removeTemp();
            return false;
        }
        return true;
    } catch (...) {
        std::error_code ignored;
        fs::remove(fs::path(path + ".tmp"), ignored);
        return false;
    }
}

std::string LearningStore::DefaultPath(const std::string& xdgDataHome,
                                       const std::string& home) {
    try {
        fs::path base;
        if (!xdgDataHome.empty() && fs::path(xdgDataHome).is_absolute()) {
            base = xdgDataHome;
        } else if (!home.empty() && fs::path(home).is_absolute()) {
            base = fs::path(home) / ".local" / "share";
        } else {
            return std::string();
        }
        return (base / "kanade" / "learning.tsv").string();
    } catch (...) {
        return std::string();
    }
}
