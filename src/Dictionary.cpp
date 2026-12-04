#include "../include/Dictionary.h"

#include "../include/MozcData.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace {

// text が prefix で始まるか。
bool StartsWith(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

Dictionary::Dictionary(const std::string& path) {
    Load(path);
}

void Dictionary::Load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Dictionary: failed to open file: " + path);
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line.rfind(";;", 0) == 0) {
            continue;  // 空行と、";;" で始まるコメントは飛ばす
        }

        // 形式: よみ /候補1/候補2/.../
        size_t space_pos = line.find(' ');
        if (space_pos == std::string::npos) {
            continue;  // 形の違う行は飛ばす
        }

        std::string reading = line.substr(0, space_pos);
        std::string rest = line.substr(space_pos + 1);

        std::vector<std::string> candidates;
        std::stringstream ss(rest);
        std::string candidate;
        while (std::getline(ss, candidate, '/')) {
            if (!candidate.empty()) {
                candidates.push_back(candidate);
            }
        }

        if (!candidates.empty()) {
            // 同じ読みがもうあれば(okuri-ari と okuri-nasi の両方にあるなど)、
            // 候補をまとめる。
            auto it = entries_.find(reading);
            if (it == entries_.end()) {
                entries_.emplace(reading, std::move(candidates));
            } else {
                it->second.insert(it->second.end(), candidates.begin(), candidates.end());
            }
        }
    }
}

std::vector<std::string> Dictionary::Lookup(const std::string& reading) const {
    auto userIt = userEntries_.find(reading);
    auto sysIt = entries_.find(reading);

    if (userIt == userEntries_.end()) {
        if (sysIt == entries_.end()) {
            return {};
        }
        return sysIt->second;
    }

    std::vector<std::string> result = userIt->second;
    if (sysIt == entries_.end()) {
        return result;
    }

    std::unordered_set<std::string> userSet(userIt->second.begin(),
                                            userIt->second.end());
    for (const std::string& candidate : sysIt->second) {
        if (userSet.find(candidate) == userSet.end()) {
            result.push_back(candidate);
        }
    }
    return result;
}

std::vector<std::string> Dictionary::LookupUser(const std::string& reading) const {
    auto it = userEntries_.find(reading);
    if (it == userEntries_.end()) {
        return {};
    }
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;
    for (const std::string& candidate : it->second) {
        if (seen.insert(candidate).second) {
            result.push_back(candidate);
        }
    }
    return result;
}

std::vector<std::string> Dictionary::LookupSystem(const std::string& reading) const {
    auto it = entries_.find(reading);
    if (it == entries_.end()) {
        return {};
    }
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;
    for (const std::string& candidate : it->second) {
        if (seen.insert(candidate).second) {
            result.push_back(candidate);
        }
    }
    return result;
}

size_t Dictionary::EntryCount() const {
    return entries_.size();
}

void Dictionary::SetUserDictionaryPath(const std::string& path) {
    userPath_ = path;
    userEntries_.clear();
    userStamp_ = UserDictStamp{};
    if (userPath_.empty()) {
        return;
    }
    try {
        userStamp_ = StatUserFile(userPath_);
        if (userStamp_.exists) {
            LoadUserDictionary();
        }
    } catch (...) {
        userEntries_.clear();
        userStamp_ = UserDictStamp{};
    }
}

bool Dictionary::RefreshUserDictionary() {
    if (userPath_.empty()) {
        return false;
    }
    try {
        const UserDictStamp current = StatUserFile(userPath_);
        if (current == userStamp_) {
            return false;
        }
        userEntries_.clear();
        userStamp_ = current;
        if (userStamp_.exists) {
            LoadUserDictionary();
        }
        return true;
    } catch (...) {
        return false;
    }
}

size_t Dictionary::UserEntryCount() const {
    return userEntries_.size();
}

// 読みが prefix で始まる語。
// システムの SKK-JISYO.L(entries_)は、コストと品詞が無いので、使わない。
// Mozc の辞書の語は、引数で借りる MozcData から、読みの順の索引で引く。
//
// 並びは、読みのバイト順、同じ読みの中は、Mozc の辞書の順、そのあと個人用の辞書の順。
// 個人用の辞書の語は、読みの数が少ないので、これを読みの順に並べ替えてから、Mozc の語の列に、
// 読みの順に差し込む。
std::deque<DictionaryWord> Dictionary::PrefixMatches(const std::string& prefix,
                                                     const MozcData* mozcWords) const {
    std::deque<DictionaryWord> words;
    if (prefix.empty()) {
        return words;
    }
    // 同じ表記の語は、後で(Suggester が、順位の決まったあとに)、先の1件だけを残す。
    // ここで消すと、安い側の語が落ちて、順位が変わる。
    // 個人用の辞書の語。同じ読みの中は、ファイルの順。
    std::deque<DictionaryWord> userWords;
    for (const auto& entry : userEntries_) {
        const std::string& reading = entry.first;
        if (!StartsWith(reading, prefix)) {
            continue;
        }
        for (const std::string& surface : entry.second) {
            DictionaryWord word;
            word.reading = reading;
            word.surface = surface;
            word.mozc = false;
            userWords.push_back(std::move(word));
        }
    }
    // 同じ読みの中の順(ファイルの順)を保つので、stable_sort。
    std::stable_sort(userWords.begin(), userWords.end(),
                     [](const DictionaryWord& a, const DictionaryWord& b) {
                         return a.reading < b.reading;
                     });
    size_t nextUser = 0;
    if (const MozcData* mozc = mozcWords) {
        mozc->ForEachReadingWithPrefix(
            prefix, [&](const std::string& reading, const MozcData::Word& word) {
                // 個人用の語のうち、この読みより前の物は、先に出す。
                while (nextUser < userWords.size() && userWords[nextUser].reading < reading) {
                    words.push_back(std::move(userWords[nextUser]));
                    ++nextUser;
                }
                DictionaryWord converted;
                converted.reading = reading;
                converted.surface = mozc->SurfaceOf(word);
                converted.mozc = true;
                converted.lid = word.lid;
                converted.rid = word.rid;
                converted.cost = word.cost;
                words.push_back(std::move(converted));
            });
    }
    for (; nextUser < userWords.size(); ++nextUser) {
        words.push_back(std::move(userWords[nextUser]));
    }
    return words;
}

std::string Dictionary::UserDictionaryPathFor(const std::string& learningPath) {
    if (learningPath.empty()) {
        return {};
    }
    return (std::filesystem::path(learningPath).parent_path() / "user-dict.txt").string();
}

Dictionary::UserDictStamp Dictionary::StatUserFile(const std::string& path) {
    UserDictStamp stamp;
    if (path.empty()) {
        return stamp;
    }
    std::error_code ec;
    const std::filesystem::file_status st = std::filesystem::status(path, ec);
    if (ec || !std::filesystem::is_regular_file(st)) {
        return stamp;
    }
    const auto mtime = std::filesystem::last_write_time(path, ec);
    if (ec) {
        return stamp;
    }
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) {
        return stamp;
    }
    stamp.exists = true;
    stamp.mtime = mtime;
    stamp.size = size;
    return stamp;
}

void Dictionary::LoadUserDictionary() {
    std::ifstream file(userPath_, std::ios::binary);
    if (!file.is_open()) {
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.rfind(";;", 0) == 0) {
            continue;
        }

        size_t space_pos = line.find(' ');
        if (space_pos == std::string::npos || space_pos == 0) {
            continue;
        }

        std::string reading = line.substr(0, space_pos);
        std::string rest = line.substr(space_pos + 1);

        std::vector<std::string> candidates;
        std::stringstream ss(rest);
        std::string candidate;
        while (std::getline(ss, candidate, '/')) {
            if (!candidate.empty()) {
                candidates.push_back(candidate);
            }
        }

        if (!candidates.empty()) {
            auto it = userEntries_.find(reading);
            if (it == userEntries_.end()) {
                userEntries_.emplace(std::move(reading), std::move(candidates));
            } else {
                it->second.insert(it->second.end(), candidates.begin(),
                                  candidates.end());
            }
        }
    }
}
