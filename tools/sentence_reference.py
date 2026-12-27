#!/usr/bin/env python3
"""文の変換(1段目)の参照実装。設計書: Vault の 22_設計書/ime-project-sentence.md

Mozc の辞書とつながり表だけを使う(SKK・個人用の辞書は使わない)。C++ の実装は、
この実装と、同じ上位5件(文字列と順番)を出す。受け入れテスト用の期待値ファイルは、
この実装が書き出す。

使い方:
  python3 -I tools/sentence_reference.py DATA_DIR --sentence おっぱいがすいたい
  python3 -I tools/sentence_reference.py DATA_DIR --golden test/data/sentence_golden.tsv
  python3 -I tools/sentence_reference.py DATA_DIR --sweep      # 1語ごとの罰則 tp を変えた比較
  python3 -I tools/sentence_reference.py DATA_DIR --analyze おっぱいがすいたい   # 最良の1経路の語の並び(2段目)
オプション: --tp N(既定 -1000)

経路の順序は、2段目で、(語の数)(語ごとの組)の2項目を足した(設計書 ime-project-segment.md 4.2 の I5)。
足した項目は、同じ文字列・同じコストの経路の代表を決めるだけで、上位5件の文字列と順番は、1段目と同じ
(test/data/sentence_golden.tsv が、そのまま通る)。
"""
import argparse
import sys
from array import array

K = 5
UNKNOWN_COST = 12000
GENERAL_NOUN_PREFIX = "名詞,一般,*,*,*,*,*"

# 18文: (読み, 正解)。期待値は設計担当が決めた(Mozc 本体との照合はしていない)。
SENTENCES = [
    ("おっぱいがすいたい", "おっぱいが吸いたい"),
    ("おっぱいがのみたい", "おっぱいが飲みたい"),
    ("きょうはてんきがいい", "今日は天気がいい"),
    ("わたしはほんをよむ", "私は本を読む"),
    ("あしたはあめがふるでしょう", "明日は雨が降るでしょう"),
    ("かんじをへんかんする", "漢字を変換する"),
    ("きょうはいいてんきですね", "今日はいい天気ですね"),
    ("あしたかいしゃにいきます", "明日会社に行きます"),
    ("このほんをよみたい", "この本を読みたい"),
    ("ごはんをたべにいこう", "ご飯を食べに行こう"),
    ("いまなんじですか", "今何時ですか"),
    ("でんしゃがおくれています", "電車が遅れています"),
    ("にほんごをべんきょうする", "日本語を勉強する"),
    ("そらがあおい", "空が青い"),
    ("ともだちとあそびにいった", "友達と遊びに行った"),
    ("むすめがうまれた", "娘が生まれた"),
    ("おふろにはいりたい", "お風呂に入りたい"),
    ("みずをのみたい", "水を飲みたい"),
]


class Data:
    """設計書 4.1 の規則で読み込む。"""

    def __init__(self, directory):
        # 一般名詞の番号: id.def の先頭から見て、最初に見つかった行
        self.general_noun = None
        for line in open(f"{directory}/id.def", encoding="utf-8"):
            parts = line.rstrip("\n").split(" ", 1)
            if len(parts) == 2 and parts[1].startswith(GENERAL_NOUN_PREFIX):
                try:
                    self.general_noun = int(parts[0])
                except ValueError:
                    continue
                break
        if self.general_noun is None:
            raise SystemExit("失敗: id.def に一般名詞が無い")

        with open(f"{directory}/connection_single_column.txt", encoding="utf-8") as f:
            self.n = int(f.readline())
            if self.n < 1:
                raise SystemExit("失敗: つながり表の N が1未満")
            self.matrix = array("i", (int(x) for x in f))
        if len(self.matrix) != self.n * self.n:
            raise SystemExit(f"失敗: つながり表の個数が N×N と違う ({len(self.matrix)} / {self.n * self.n})")

        self.entries = {}
        self.max_len = 0
        for k in range(10):
            for line in open(f"{directory}/dictionary{k:02d}.txt", encoding="utf-8"):
                cols = line.rstrip("\n").split("\t")
                if len(cols) != 5:
                    continue
                try:
                    lid, rid, cost = int(cols[1]), int(cols[2]), int(cols[3])
                except ValueError:
                    continue
                if not (0 <= lid < self.n and 0 <= rid < self.n):
                    continue
                self.entries.setdefault(cols[0], []).append((lid, rid, cost, cols[4]))
                self.max_len = max(self.max_len, len(cols[0]))

    def conn(self, left_rid, right_lid):
        return self.matrix[left_rid * self.n + right_lid]


# 経路 = (コスト, 文字列, 語の並び)。語 = (開始, 終了, 表記, 左の品詞番号, 右の品詞番号)。
# 開始・終了は、読みの中の文字の位置(C++ のバイト位置と、大小の関係が同じ)。
#
# 経路の順序(設計書 ime-project-segment.md 4.2 の I5)。上から順に比べて、最初に差が出た項目で小さい方が前:
#   (1) 総コスト  (2) 表記をつなげた文字列の UTF-8 のバイト順(Python の str の比較と同じ)
#   (3) 語の数(少ない方)  (4) 語を先頭から順に、(終了位置、表記のバイト数、左の品詞番号、右の品詞番号) の組
# 1段目の順序は、(1)(2) だけだった。(3)(4) は、同じ表記・同じコストの経路の代表を決めるだけで、表記の列を変えない。
def _detail_key(tokens):
    """順序の (3)(4)。"""
    return (len(tokens), tuple((t[1], len(t[2].encode("utf-8")), t[3], t[4]) for t in tokens))


def path_key(path):
    """順序の全体 (1)〜(4)。"""
    return (path[0], path[1]) + _detail_key(path[2])


def _better_same_text(a, b):
    """同じ文字列の2つの経路で、a が b より前か。"""
    if a[0] != b[0]:
        return a[0] < b[0]
    return _detail_key(a[2]) < _detail_key(b[2])


def search(data, reading, tp, k=K, prefix_penalty=None, suffix_penalty=None):
    """上位 k 件の経路 (コスト, 文字列, 語の並び) を、順序の順に返す。"""
    n = len(reading)
    # ends[j][rid] = 読みの先頭 j 文字で終わる、右の品詞番号が rid の経路。順序の順に、上位 k 件。
    ends = [dict() for _ in range(n + 1)]
    ends[0][0] = [(0, "", ())]
    for i in range(n):
        if not ends[i]:
            continue
        nodes = []
        for length in range(1, min(data.max_len, n - i) + 1):
            for (lid, rid, cost, surface) in data.entries.get(reading[i:i + length], ()):
                nodes.append((i + length, lid, rid, cost, surface))
        # 未知語: 辞書の語があるかどうかに関係なく、必ず足す
        nodes.append((i + 1, data.general_noun, data.general_noun, UNKNOWN_COST, reading[i]))
        for (j, lid, rid, cost, surface) in nodes:
            pp = prefix_penalty[lid] if (i == 0 and prefix_penalty is not None and lid < len(prefix_penalty)) else 0
            best = {}  # 文字列 -> 経路(同じ文字列は、順序で前の方だけ)
            for prid, paths in ends[i].items():
                c = data.conn(prid, lid)
                for (pcost, ptext, ptokens) in paths:
                    text = ptext + surface
                    path = (pcost + c + cost + pp + tp, text, ptokens + ((i, j, surface, lid, rid),))
                    old = best.get(text)
                    if old is None or _better_same_text(path, old):
                        best[text] = path
            state = ends[j].setdefault(rid, [])
            merged = {p[1]: p for p in state}
            for text, path in best.items():
                old = merged.get(text)
                if old is None or _better_same_text(path, old):
                    merged[text] = path
            ends[j][rid] = sorted(merged.values(), key=path_key)[:k]
    final = {}
    for prid, paths in ends[n].items():
        c = data.conn(prid, 0)
        sp = suffix_penalty[prid] if (suffix_penalty is not None and prid < len(suffix_penalty)) else 0
        for (pcost, ptext, ptokens) in paths:
            path = (pcost + c + sp, ptext, ptokens)
            old = final.get(ptext)
            if old is None or _better_same_text(path, old):
                final[ptext] = path
    return sorted(final.values(), key=path_key)[:k]


def nbest(data, reading, tp, prefix_penalty=None, suffix_penalty=None):
    """上位 K 件の (文字列, コスト) を返す。経路の順序は、上の (1)〜(4)。表記の列は、1段目と同じ。"""
    return [(p[1], p[0]) for p in search(data, reading, tp, prefix_penalty=prefix_penalty, suffix_penalty=suffix_penalty)]


def analyze(data, reading, tp, prefix_penalty=None, suffix_penalty=None):
    """最良の1経路の、語の並び [(開始, 終了, 表記, 左の品詞番号, 右の品詞番号)]。無ければ空。"""
    paths = search(data, reading, tp, prefix_penalty=prefix_penalty, suffix_penalty=suffix_penalty)
    return list(paths[0][2]) if paths else []


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("data_dir")
    parser.add_argument("--tp", type=int, default=-1000)
    parser.add_argument("--sentence")
    parser.add_argument("--golden")
    parser.add_argument("--sweep", action="store_true")
    parser.add_argument("--analyze")
    args = parser.parse_args()
    data = Data(args.data_dir)
    prefix_penalty = suffix_penalty = None
    import os
    if os.path.isfile(os.path.join(args.data_dir, "boundary.def")):
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import segment_reference as segr
        rules = segr.Rules(args.data_dir, data.n)
        prefix_penalty, suffix_penalty = rules.prefix, rules.suffix

    if args.analyze:
        for (begin, end, surface, lid, rid) in analyze(data, args.analyze, args.tp, prefix_penalty, suffix_penalty):
            print(f"{begin}\t{end}\t{surface}\t{lid}\t{rid}")

    if args.sentence:
        for text, cost in nbest(data, args.sentence, args.tp, prefix_penalty, suffix_penalty):
            print(f"{cost}\t{text}")

    if args.golden:
        with open(args.golden, "w", encoding="utf-8") as out:
            for reading, _ in SENTENCES:
                texts = [t for t, _ in nbest(data, reading, args.tp, prefix_penalty, suffix_penalty)]
                out.write("\t".join([reading] + texts) + "\n")
        print(f"書き出し: {args.golden} ({len(SENTENCES)}行, tp={args.tp})")

    if args.sweep or not (args.sentence or args.golden or args.analyze):
        for tp in ([0, -500, -1000, -1500, -2500] if args.sweep else [args.tp]):
            first = top5 = 0
            for reading, expect in SENTENCES:
                texts = [t for t, _ in nbest(data, reading, tp, prefix_penalty, suffix_penalty)]
                first += texts[0] == expect
                top5 += expect in texts
            print(f"tp={tp}: 先頭が正解 {first}/{len(SENTENCES)}、上位5件に正解 {top5}/{len(SENTENCES)}")


if __name__ == "__main__":
    sys.exit(main())
