// MozcData.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "BoundaryRules.h"

// mozc.bin の読みの索引。読む側(src/MozcData.cpp)が、この型のポインタを持つ。
// ヘッダの循環(MozcDataBin.h が MozcData.h を読む)を避けるため、ここでは前方宣言だけ。
namespace MozcDataBin {
struct ReadingHead;
}  // namespace MozcDataBin

// mozc.bin のマッピング(fd・base・size)。定義は src/MozcData.cpp。
// std::unique_ptr<Mmap> の破棄に完全な型が要るので、~MozcData も src/MozcData.cpp に置く。
struct Mmap;

// 文の変換で使う、Mozc のオープンソース版の辞書とつながり表。
//
// 置き場所のディレクトリに、次の12ファイルが全部ある必要がある(余分なファイルは無視する):
//   id.def、connection_single_column.txt、dictionary00.txt 〜 dictionary09.txt
// 同じディレクトリに mozc.bin があれば、mmap で参照する。
class MozcData {
public:
    // 1つの語。表記は、辞書の表記をまとめた領域(文字の経路は surfaces_、mmap 経路は
    // mozc.bin の surface 区間)の中の位置で持つ。
    struct Word {
        uint32_t surfaceOffset;
        uint32_t surfaceLength;
        int32_t lid;  // 左の品詞番号
        int32_t rid;  // 右の品詞番号
        int32_t cost;
    };

    // Find の結果。語の並び(辞書の順)。空は「無い」。
    // 文字の読み込みでは entries_ の std::vector<Word> を、mmap では mozc.bin の words 区間を指す view。
    // 要素を指すメモリは、MozcData が生きている間だけ有効(範囲 for と、size・empty・[] で使う)。
    class WordList {
    public:
        WordList() = default;
        WordList(const std::vector<Word>* words) {
            if (words != nullptr && !words->empty()) {
                begin_ = words->data();
                end_ = begin_ + words->size();
            }
        }
        WordList(const Word* begin, const Word* end) : begin_(begin), end_(end) {}
        bool empty() const { return begin_ == end_; }
        size_t size() const {
            return begin_ == end_ ? 0 : static_cast<size_t>(end_ - begin_);
        }
        const Word& operator[](size_t i) const { return begin_[i]; }
        const Word* begin() const { return begin_; }
        const Word* end() const { return end_; }

    private:
        const Word* begin_ = nullptr;
        const Word* end_ = nullptr;
    };

    // dir から読み込む。失敗したら nullptr を返し、理由を *error に入れる(例外を投げない)。
    static std::unique_ptr<MozcData> Load(const std::string& dir, std::string* error);

    // 置き場所を決める純粋関数。環境変数も、ファイルも見ない。
    //   xdgDataHome が空でなければ xdgDataHome + "/kanade/mozc"
    //   そうでなければ home + "/.local/share/kanade/mozc"
    static std::string DefaultDir(const std::string& xdgDataHome, const std::string& home);

    ~MozcData();

    // 読み reading ちょうどの語(全部)。見つからなければ空。
    // reading は、読み込んだ辞書の読みと同じバイト列で引く。
    WordList Find(const std::string_view& reading) const;

    // 語の表記。文字の経路は surfaces_ の、mmap 経路は surface 区間の surfaceOffset から
    // surfaceLength バイト。mmap 経路は範囲外なら空文字列(文字の経路は std::out_of_range を投げる)。
    std::string SurfaceOf(const Word& word) const;

    // つながり表: 左の語(前の語)の右の品詞番号 leftRid から、
    // 右の語(次の語)の左の品詞番号 rightLid へのコスト。
    // mmap 経路は、範囲外(0 以上 N 未満でない)なら 0 を返す。
    int32_t TransitionCost(int32_t leftRid, int32_t rightLid) const;

    // 一般名詞(id.def の `名詞,一般,*,*,*,*,*` で始まる、最初の品詞)の番号。
    // 未知語と、SKK・個人用の語の品詞番号に使う。
    int32_t generalNoun() const { return generalNoun_; }

    // つながり表の大きさ N(品詞番号の範囲は 0 以上 N 未満)。
    int32_t partOfSpeechCount() const { return n_; }

    // 読み込んだ辞書の読みの、文字数(UTF-8 の文字数)の最大。
    size_t maxReadingLength() const { return maxReadingLength_; }

    // 辞書の語の数(行の数。同じ読み・同じ表記の行も、別に数える)。
    size_t wordCount() const { return wordCount_; }

    // サジェスト用。読みが prefix で始まる語を、読みのバイト順
    // (同じ読みの中は、辞書の順)に、visit(読み, 語) で渡す。Dictionary が、サジェストの候補に
    // 使う(文字の経路は、読みの順に並べた索引を、作るときに1回だけ作る。prefix が空なら何もしない)。
    void ForEachReadingWithPrefix(
        const std::string& prefix,
        const std::function<void(const std::string& reading, const Word&)>& visit) const;

    // 2つの .def(boundary.def・segmenter.def)が、2つとも在って、読めて、規則が正しいときだけ、非 nullptr。
    // 2つは任意(必須の12ファイルに足したもの)。
    const BoundaryRules* boundaryRules() const { return boundaryRules_.get(); }

    // boundaryRules() が nullptr のとき、その理由(「無い」「読めない」「規則が壊れている: …」)。
    // 非 nullptr のとき、空文字列。fcitx5 のログに出すために使う。
    const std::string& boundaryRulesStatus() const { return boundaryRulesStatus_; }

private:
    MozcData() = default;

    // Load の本体。例外を投げてよい(Load が受けて、失敗にする)。ローカルの関数を
    // ヘッダに出さないため、friend にして、ここで宣言する。
    friend std::unique_ptr<MozcData> LoadBody(
        const std::string& dir,
        const std::function<std::unique_ptr<MozcData>(const std::string&)>& fail);

    int32_t n_ = 0;
    int32_t generalNoun_ = -1;
    size_t maxReadingLength_ = 0;
    size_t wordCount_ = 0;
    std::unique_ptr<BoundaryRules> boundaryRules_;
    std::string boundaryRulesStatus_;

    // 文字の読み込み経路のデータ
    std::unordered_map<std::string, std::vector<Word>> entries_;
    std::vector<int32_t> connection_;                 // つながり表(int32)
    std::string surfaces_;
    // 読みのバイト順に並べた、entries_ の節へのポインタ
    std::vector<const std::pair<const std::string, std::vector<Word>>*> readingsOrdered_;

    // mmap(mozc.bin があるときだけ使う)
    std::unique_ptr<Mmap> mmap_;                      // 開いたファイルのマッピング(fd・base・size)
    const int16_t* connection16_ = nullptr;           // connection 区間
    const Word* words_ = nullptr;                     // words 区間
    size_t wordsCount_ = 0;
    const char* surface_ = nullptr;                   // surface 区間
    size_t surfaceSize_ = 0;
    const MozcDataBin::ReadingHead* readingIndex_ = nullptr;  // readingIndex 区間
    size_t readingCount_ = 0;
    const char* readingKeys_ = nullptr;               // readingKeys 区間
    size_t readingKeysSize_ = 0;
};

// Load の本体(例外を投げてよい。Load が受けて、nullptr と理由にする)。
// MozcData の非公開のメンバーを触るため、上のヘッダの friend 宣言で、この名前を許している。
// 使うのは src/MozcData.cpp だけ。
std::unique_ptr<MozcData> LoadBody(
    const std::string& dir,
    const std::function<std::unique_ptr<MozcData>(const std::string&)>& fail);
