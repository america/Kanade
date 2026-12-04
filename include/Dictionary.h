// Dictionary.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

// 読みの前方一致で引くときの、辞書の1語。
// mozc = true なら、lid・rid・cost は Mozc の辞書の値。false なら、個人用の辞書の語で、
// lid・rid・cost は使わない(Dictionary::PrefixMatches は、個人用の語では 0 を入れる)。
struct DictionaryWord {
    std::string reading;
    std::string surface;
    bool mozc = false;
    int32_t lid = 0;
    int32_t rid = 0;
    int32_t cost = 0;
};

class MozcData;

class Dictionary {
public:
    // 昔ながらの SKK の形式の辞書ファイルを読み込む:
    //   よみ /候補1/候補2/.../
    // ";;" で始まる行はコメントとして読み飛ばす。
    explicit Dictionary(const std::string& path);

    // 読みに対する漢字の候補を返す。読みが無ければ
    // 空のベクタ。
    std::vector<std::string> Lookup(const std::string& reading) const;

    // 個人用の辞書だけの候補(重複なし、ファイルの順)。見つからなければ空。
    std::vector<std::string> LookupUser(const std::string& reading) const;

    // SKK-JISYO.L だけの候補(重複なし、ファイルの順)。見つからなければ空。
    std::vector<std::string> LookupSystem(const std::string& reading) const;

    size_t EntryCount() const;

    // 個人用の辞書のパスを決めて、すぐ1回読む。path が空なら、個人用の辞書を使わない
    // (読んだ内容も、捨てる)。前に決めたパスの内容は、捨てる。例外を投げない。
    void SetUserDictionaryPath(const std::string& path);

    // 個人用の辞書のファイルの(更新時刻, サイズ)を調べて、前回読んだときと違えば、読み直して true。
    // 同じなら、何もせず false。パスが空のときも false。ファイルが現れた・消えた・変わったときは、
    // どれも「違う」。消えたときは、個人用の候補を空にして true。例外を投げない。
    bool RefreshUserDictionary();

    // 個人用の辞書の、読みの数(同じ読みの行は、1つと数える)。
    size_t UserEntryCount() const;

    // 読みが prefix で始まる語。Mozc の辞書の語
    // (品詞とコストつき)と、個人用の辞書の語。SKK-JISYO.L の語(entries_)は含まない(サジェストに
    // 使わない)。mozc は、Mozc の辞書(借りるだけ。nullptr なら、個人用の辞書の語だけ)。
    // 並びは、読みのバイト順、同じ読みの中は、Mozc の辞書の順、そのあと個人用の辞書の順。
    // prefix が空なら空。
    std::deque<DictionaryWord> PrefixMatches(const std::string& prefix, const MozcData* mozc) const;

    // 学習ファイルのパスから、個人用の辞書のパスを決める純粋関数。環境変数も、ファイルも見ない。
    static std::string UserDictionaryPathFor(const std::string& learningPath);

private:
    struct UserDictStamp {
        bool exists = false;
        std::filesystem::file_time_type mtime{};
        std::uintmax_t size = 0;

        bool operator==(const UserDictStamp& other) const {
            if (!exists && !other.exists) {
                return true;
            }
            return exists == other.exists && mtime == other.mtime &&
                   size == other.size;
        }

        bool operator!=(const UserDictStamp& other) const {
            return !(*this == other);
        }
    };

    void Load(const std::string& path);
    void LoadUserDictionary();
    static UserDictStamp StatUserFile(const std::string& path);

    std::unordered_map<std::string, std::vector<std::string>> entries_;
    std::string userPath_;
    std::unordered_map<std::string, std::vector<std::string>> userEntries_;
    UserDictStamp userStamp_;
};
