#!/usr/bin/env python3
"""文の変換(2段目: 文節ごとの選び直し)の参照実装。
設計書: Vault の 22_設計書/ime-project-segment.md(3.3、4.1、4.3、5.)

- 2つの .def(segmenter.def、boundary.def)を、Mozc のツール(src/converter/gen_segmenter_code.py、
  src/converter/gen_boundary_data.py。固定コミット 1527a4cd…)の規則のとおりに読む。Python の re を使う。
  segmenter.def の「番号の範囲」の作り方(GetRange)も、そのまま移す。special_pos.def が置き場所に無いときは、
  固定コミットの3件(特殊,郵便番号 / 特殊,短縮よみ / 特殊,サジェストのみ)を使う。
- 最良の1経路(sentence_reference.analyze。1段目の参照実装に、2段目で足した)を、segmenter.def の規則で、
  文節に切る(設計書 4.3 の CutSegments)。
- C++ の BoundaryRules は、ここが出す境界表と罰則の配列のダイジェストと、1つも違わないこと(設計書 5.)。

使い方(DATA_DIR は、14ファイルを置いたディレクトリ):
  python3 -I tools/segment_reference.py DATA_DIR --check       # 規則の読み方の確認(範囲の作り方 = 正規表現、文法、件数)
  python3 -I tools/segment_reference.py DATA_DIR --digests     # 境界表・罰則の配列のダイジェスト
  python3 -I tools/segment_reference.py DATA_DIR --sentence おっぱいがすいたい
  python3 -I tools/segment_reference.py DATA_DIR --gate OUT [--extra FILE]    # 18文(+ FILE の読み)の切れ方を、読める形で
  python3 -I tools/segment_reference.py DATA_DIR --golden OUT [--extra FILE]  # 期待値ファイル(設計書 5.)の形
オプション: --tp N(既定 -1000)
"""
import argparse
import os
import re
import struct
import sys

sys.dont_write_bytecode = True  # tools/__pycache__ を作らない
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sentence_reference as sr  # noqa: E402

BUILTIN_SPECIAL_POS = ["特殊,郵便番号", "特殊,短縮よみ", "特殊,サジェストのみ"]
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF


# ---------------------------------------------------------------------------
# 品詞名
# ---------------------------------------------------------------------------

def load_pos_names(data_dir, n):
    """品詞番号 i の品詞名(id.def の2列目)。名前の無い番号は空文字列。"""
    names = [""] * n
    for line in open(f"{data_dir}/id.def", encoding="utf-8"):
        fields = line.split()
        if len(fields) < 2:
            continue
        try:
            i = int(fields[0])
        except ValueError:
            continue
        if 0 <= i < n:
            names[i] = fields[1]
    return names


def load_special_pos(data_dir):
    path = f"{data_dir}/special_pos.def"
    if not os.path.exists(path):
        return list(BUILTIN_SPECIAL_POS), "固定コミットの3件(special_pos.def は置き場所に無い)"
    names = []
    for line in open(path, encoding="utf-8"):
        if len(line) <= 1 or line[0] == "#":
            continue
        names.append(line.split()[0])
    return names, f"{path}({len(names)}件)"


# ---------------------------------------------------------------------------
# パターンの文法(設計書 3.3)
# ---------------------------------------------------------------------------

def validate_pattern(pattern):
    """設計書 3.3 の文法に合わなければ、その理由。合えば None。"""
    body = pattern
    if body.startswith("^"):
        body = body[1:]
    if body.endswith("$"):
        body = body[:-1]
    if body == "":
        return "要素が1つも無いパターン"
    depth = 0
    group = ""
    for ch in body:
        if ch in "[]\\.+?{}":
            return f"使えない文字 {ch}"
        if ch in "^$":
            return f"先頭・末尾以外の {ch}"
        if ch == "(":
            if depth:
                return "入れ子のグループ"
            depth, group = 1, ""
        elif ch == ")":
            if not depth:
                return "対応しない )"
            depth = 0
            alternatives = group.split("|")
            if any(a == "" for a in alternatives):
                return "空のグループ・空の選択肢"
        elif ch == "|" and not depth:
            return "グループの外の |"
        elif depth:
            group += ch
    if depth:
        return "閉じていないグループ"
    return None


def read_rule_lines(path):
    """読み飛ばす行(空白だけ、先頭が #)を除いた、(行番号, 列の並び)。"""
    rows = []
    for number, line in enumerate(open(path, encoding="utf-8"), start=1):
        line = line.rstrip("\n").rstrip("\r")
        if line.strip() == "" or line[0] == "#":
            continue
        rows.append((number, line.split()))
    return rows


# ---------------------------------------------------------------------------
# segmenter.def(gen_segmenter_code.py の規則)
# ---------------------------------------------------------------------------

def seg_regex(pattern):
    return pattern.replace("*", "[^,]+")


def ids_by_regex(names, pattern):
    """品詞ごとの正規表現(先頭から。re.match)で当たる番号の集合。"""
    if pattern == "*":
        return set(range(len(names)))
    compiled = re.compile(seg_regex(pattern))
    return {i for i, name in enumerate(names) if name and compiled.match(name)}


def ids_by_range(pos, n, pattern):
    """gen_segmenter_code.py の GetRange を、そのまま移したもの。当たる番号(n 未満)の集合。
    pos = {品詞名: 番号(文字列)}(id.def と special_pos.def)。当たる品詞が1つも無ければ None。"""
    if pattern == "*":
        return set(range(n))
    compiled = re.compile(seg_regex(pattern))
    min_id = max_i = -1
    id_range = []
    for p in sorted(pos.keys()):
        id_val = pos[p]
        if compiled.match(p):
            if min_id == -1:
                min_id = max_i = id_val
            else:
                max_i = id_val
        else:
            if min_id != -1:
                id_range.append([min_id, max_i])
                min_id = -1
    if min_id != -1:
        id_range.append([min_id, max_i])
    if not id_range:
        return None
    result = set()
    for low, high in id_range:
        result |= set(range(int(low), int(high) + 1))
    return {i for i in result if i < n}


class Rules:
    """segmenter.def と boundary.def を読んだもの。"""

    def __init__(self, data_dir, n):
        self.n = n
        self.names = load_pos_names(data_dir, n)
        special, self.special_source = load_special_pos(data_dir)

        # gen_segmenter_code.py の ReadPOSID
        self.pos = {}
        max_id = 0
        for i, name in enumerate(self.names):
            if name:
                self.pos[name] = str(i)
                max_id = max(max_id, i)
        max_id += 1
        for name in special:
            self.pos[name] = str(max_id)
            max_id += 1
        self.max_id = max_id

        # segmenter.def
        self.seg_rules = []  # (左のパターン, 右のパターン, 結果の真偽)
        for number, fields in read_rule_lines(f"{data_dir}/segmenter.def"):
            if len(fields) != 3 or fields[2].lower() not in ("true", "false"):
                raise SystemExit(f"失敗: segmenter.def {number}行目: 3列でない、または結果が true/false でない")
            for pattern in fields[:2]:
                reason = validate_pattern(pattern) if pattern != "*" else None
                if reason:
                    raise SystemExit(f"失敗: segmenter.def {number}行目: 文法に合わない({reason}): {pattern}")
            self.seg_rules.append((fields[0], fields[1], fields[2].lower() == "true"))

        # boundary.def
        self.prefix_rules = []
        self.suffix_rules = []
        for number, fields in read_rule_lines(f"{data_dir}/boundary.def"):
            if len(fields) != 3 or fields[0] not in ("PREFIX", "SUFFIX"):
                raise SystemExit(f"失敗: boundary.def {number}行目: 3列でない、またはラベルが違う")
            try:
                cost = int(fields[2])
            except ValueError:
                raise SystemExit(f"失敗: boundary.def {number}行目: コストが整数でない")
            if not 0 <= cost <= 0xFFFF:
                raise SystemExit(f"失敗: boundary.def {number}行目: コストが 0〜65535 でない")
            reason = validate_pattern(fields[1])
            if reason:
                raise SystemExit(f"失敗: boundary.def {number}行目: 文法に合わない({reason}): {fields[1]}")
            target = self.prefix_rules if fields[0] == "PREFIX" else self.suffix_rules
            target.append((re.compile(self.boundary_regexp(fields[1])), cost, fields[1]))

        self._build_matrix()
        self._build_penalties()

    @staticmethod
    def boundary_regexp(pattern):
        """gen_boundary_data.py の PatternToRegexp。"""
        regexp = "^" + pattern.replace("*", "[^,]+")
        if not regexp.endswith(","):
            regexp += "(?:,|$)"
        return regexp

    def _build_matrix(self):
        n = self.n
        full = (1 << n) - 1
        undecided = [full] * n  # 行(左の語の右の品詞番号 rid)ごとに、まだ決まっていない lid のビット
        true_bits = [0] * n
        # 品詞番号 0(文頭・文末)は、必ず区切る
        true_bits[0] = full
        undecided[0] = 0
        for rid in range(1, n):
            true_bits[rid] |= 1
            undecided[rid] &= ~1
        for left, right, result in self.seg_rules:
            lset = ids_by_range(self.pos, n, left)
            rset = ids_by_range(self.pos, n, right)
            if lset is None or rset is None:
                continue  # 実物には無い(--check が数える)
            rmask = 0
            for lid in rset:
                rmask |= 1 << lid
            for rid in lset:
                new = undecided[rid] & rmask
                if new:
                    if result:
                        true_bits[rid] |= new
                    undecided[rid] &= ~new
        for rid in range(n):
            true_bits[rid] |= undecided[rid]  # どれにも当たらなければ true
        self.true_bits = true_bits

    def _build_penalties(self):
        def first_cost(rules, name):
            if not name:
                return 0
            for compiled, cost, _ in rules:
                if compiled.match(name):
                    return cost
            return 0

        self.prefix = [first_cost(self.prefix_rules, name) for name in self.names]
        self.suffix = [first_cost(self.suffix_rules, name) for name in self.names]

    def is_boundary(self, rid, lid):
        if rid <= 0 or lid <= 0 or rid >= self.n or lid >= self.n:
            return True
        return bool((self.true_bits[rid] >> lid) & 1)

    # ---- ダイジェスト(設計書 5.)----
    def matrix_digest(self):
        """FNV-1a 64ビット。rid が外側、lid が内側の順で、1マス1バイト(0 か 1)。"""
        table = bytes.maketrans(b"01", b"\x00\x01")
        h = FNV_OFFSET
        true_cells = 0
        for rid in range(self.n):
            row = bin(self.true_bits[rid])[2:].zfill(self.n)[::-1].encode("ascii").translate(table)
            true_cells += row.count(1)
            for b in row:
                h = ((h ^ b) * FNV_PRIME) & MASK64
        return h, true_cells

    def penalty_digest(self):
        """FNV-1a 64ビット。番号の順に、PREFIX、SUFFIX を、それぞれ2バイト(リトルエンディアン)。"""
        h = FNV_OFFSET
        data = b"".join(struct.pack("<HH", p, s) for p, s in zip(self.prefix, self.suffix))
        for b in data:
            h = ((h ^ b) * FNV_PRIME) & MASK64
        return h


# ---------------------------------------------------------------------------
# 文節に切る(設計書 4.3 の CutSegments)
# ---------------------------------------------------------------------------

def cut_segments(reading, tokens, is_boundary):
    """tokens = [(開始, 終了, 表記, 左の品詞番号, 右の品詞番号)]。[(文節の読み, 既定の表記)] を返す。
    隣り合う2語 a、b の間は、is_boundary(a の右の品詞番号, b の左の品詞番号) が true なら区切る。"""
    if not reading:
        return []
    if not tokens:
        return [(reading, "")]
    segments = []
    begin = tokens[0][0]
    surface = tokens[0][2]
    for a, b in zip(tokens, tokens[1:]):
        if is_boundary(a[4], b[3]):
            segments.append((reading[begin:a[1]], surface))
            begin, surface = b[0], b[2]
        else:
            surface += b[2]
    segments.append((reading[begin:tokens[-1][1]], surface))
    return segments


# ---------------------------------------------------------------------------
# 確認・出力
# ---------------------------------------------------------------------------

def check(rules):
    n = rules.n
    patterns = []
    for left, right, _ in rules.seg_rules:
        patterns += [left, right]
    print(f"segmenter.def: 規則 {len(rules.seg_rules)}行(true {sum(1 for r in rules.seg_rules if r[2])}、"
          f"false {sum(1 for r in rules.seg_rules if not r[2])})、パターン 延べ {len(patterns)}、重複を除いて {len(set(patterns))}")
    print(f"boundary.def: 規則 {len(rules.prefix_rules) + len(rules.suffix_rules)}行"
          f"(PREFIX {len(rules.prefix_rules)}、SUFFIX {len(rules.suffix_rules)})")
    print(f"special POS: {rules.special_source}。品詞番号 {n} 〜 {rules.max_id - 1}")
    print("id.def: 番号が行の順に並び、名前が空の番号の数:", sum(1 for name in rules.names if not name),
          "/ 名前が文字列順に並ぶ:", [x for x in rules.names if x] == sorted(x for x in rules.names if x))

    different = nomatch = 0
    for pattern in sorted(set(patterns)):
        by_range = ids_by_range(rules.pos, n, pattern)
        by_regex = ids_by_regex(rules.names, pattern)
        if by_range is None:
            nomatch += 1
            print("  どの品詞にも当たらないパターン:", pattern)
        elif by_range != by_regex:
            different += 1
            print("  範囲の作り方と正規表現が違うパターン:", pattern, len(by_range), len(by_regex))
    print(f"範囲の作り方(GetRange)と、品詞ごとの正規表現が、違うパターン: {different}(重複を除いた {len(set(patterns))} 件のうち)")
    print(f"segmenter.def の、どの品詞にも当たらないパターン: {nomatch}")

    unused = [pat for compiled, _, pat in rules.prefix_rules + rules.suffix_rules
              if not any(name and compiled.match(name) for name in rules.names)]
    print(f"boundary.def の、どの品詞にも当たらない規則: {len(unused)}")
    costs = [c for _, c, _ in rules.prefix_rules + rules.suffix_rules]
    print(f"boundary.def のコスト: {min(costs)} 〜 {max(costs)}")
    print("文法(設計書 3.3)に合わないパターン: 0(合わなければ、読み込みの時点で失敗している)")


def read_lines(path):
    return [line.rstrip("\n") for line in open(path, encoding="utf-8") if line.strip()]


def all_readings(extra):
    readings = [reading for reading, _ in sr.SENTENCES]
    if extra:
        readings += read_lines(extra)
    return readings


def short_pos(name):
    return ",".join(name.split(",")[:2]) if name else "?"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("data_dir")
    parser.add_argument("--tp", type=int, default=-1000)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--digests", action="store_true")
    parser.add_argument("--sentence")
    parser.add_argument("--gate")
    parser.add_argument("--golden")
    parser.add_argument("--extra")
    args = parser.parse_args()

    data = sr.Data(args.data_dir)
    rules = Rules(args.data_dir, data.n)

    if args.check:
        check(rules)

    if args.digests:
        matrix, true_cells = rules.matrix_digest()
        print(f"境界表: N={rules.n}、true のマス {true_cells}、FNV-1a 64 = {matrix:016x}")
        print(f"罰則: PREFIX の合計 {sum(rules.prefix)}、SUFFIX の合計 {sum(rules.suffix)}、"
              f"0 でない PREFIX {sum(1 for x in rules.prefix if x)}、0 でない SUFFIX {sum(1 for x in rules.suffix if x)}、"
              f"FNV-1a 64 = {rules.penalty_digest():016x}")

    def segments_of(reading):
        tokens = sr.analyze(data, reading, args.tp, rules.prefix, rules.suffix)
        return tokens, cut_segments(reading, tokens, rules.is_boundary)

    if args.sentence:
        tokens, segments = segments_of(args.sentence)
        print("語:", " ".join(f"{t[2]}[{short_pos(rules.names[t[3]])}→{short_pos(rules.names[t[4]])}]" for t in tokens))
        print("文節:", " / ".join(f"({r}, {s})" for r, s in segments))

    if args.gate:
        readings = all_readings(args.extra)
        with open(args.gate, "w", encoding="utf-8") as out:
            for number, reading in enumerate(readings, start=1):
                tokens, segments = segments_of(reading)
                out.write(f"[{number:03d}] {reading}\n")
                out.write("  → " + " / ".join(f"({r}, {s})" for r, s in segments) + "\n")
                out.write("  語: " + " ".join(
                    f"{t[2]}[{short_pos(rules.names[t[3]])}]" for t in tokens) + "\n")
        print(f"書き出し: {args.gate}({len(readings)}文)")

    if args.golden:
        readings = all_readings(args.extra)
        with open(args.golden, "w", encoding="utf-8") as out:
            for reading in readings:
                _, segments = segments_of(reading)
                columns = [reading]
                for r, s in segments:
                    columns += [r, s]
                out.write("\t".join(columns) + "\n")
        print(f"書き出し: {args.golden}({len(readings)}行)")


if __name__ == "__main__":
    sys.exit(main())
