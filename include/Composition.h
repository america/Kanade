// Composition.h
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "RomajiConverter.h"

// 入力中の文字列(preedit)。画面の1文字のセル・保留・カーソル・英字のモードを持つ。
// fcitx5 に依存しない。
class Composition {
public:
    explicit Composition(const RomajiConverter &romaji);

    // 1キー足す。英字のモードの数字も、これ。
    void Type(char key);
    // 1文字をそのまま足す(UTF-8 の1文字)。保留があれば、先に画面の文字にする。
    void InsertLiteral(const std::string &ch);

    void Backspace();
    // 末尾の空白を消す。末尾は、画面の文字列(preedit)の末尾。末尾のセルが空白で、
    // 保留が画面の末尾にないときだけ、それを消す。保留が画面の末尾にあるとき(カーソルが
    // 末尾)は、消さない。カーソルが末尾でなければ、保留は画面の末尾ではないので、消す。
    // カーソルは動かさない(カーソルより右の空白を消したときは、カーソルが末尾に
    // なる)。モードは変えない(何も残らなければ、かな)。末尾が空白でなければ、何もしない。
    void RemoveTrailingBlank();
    void Delete();
    void MoveLeft();
    void MoveRight();
    void MoveHome();
    void MoveEnd();
    void Clear();

    // 入力中の表示。セルの文字列に、数字のあとの 、 。 ー の直し(Mozc の
    // TransformCharactersForNumbers。composer.cc:1227-1386)を掛けて、保留をカーソルの位置に挟む。
    // セルは変えない。カーソルのバイト数も変えない(直す字はどれも3バイト)。
    std::string Preedit() const;
    // 変換の読み。Preedit() を、Mozc の半角の表(fullwidthascii-halfwidthascii.tsv。95行)で
    // 半角にする。Enter の確定と学習は、これではなく Preedit() を使う。
    std::string Reading() const;
    size_t CursorByte() const;
    bool Empty() const;
    bool ContainsEnglish() const;
    bool ContainsDigit() const;
    bool EnglishMode() const;
    // 保留の、打ったままの綴り(`'` の判定とサジェストに使う)。
    const std::string &PendingRaw() const { return pendingRaw_; }
    // 保留の画面の文字(例: "ん"。英字の打ちかけなら "t")。
    const std::string &PendingText() const { return pendingText_; }

private:
    struct Cell {
        std::string text;  // UTF-8 の1文字
        bool english;      // 英字か(かな・句読点・ー・数字は false)
    };

    void TypeRomaji(char key);
    void SettlePending();
    void InsertCell(const std::string &text, bool english);
    void UpdateModeAfterEdit();

    const RomajiConverter &romaji_;
    std::vector<Cell> cells_;
    size_t cursor_ = 0;
    std::string pendingRaw_;
    std::string pendingText_;
    bool english_ = false;
    int shiftCount_ = 0;
};
