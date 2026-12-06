import CoreGraphics
import Foundation

enum KanadeMode: Int {
    case kana = 0
    case en = 1
    case num = 2
}

enum FlickDirection: Int {
    case tap = 0
    case left = 1
    case up = 2
    case right = 3
    case down = 4
}

enum KanadeFuncKey {
    case globe
    case backspace
    case left
    case right
    case space
    case enter
    case modeSwitch
    case numSwitch
    case caseOrVoicing
}

enum KanadeLayout {
    static let kanaKeys: [[String?]] = [
        ["あ", "い", "う", "え", "お"],
        ["か", "き", "く", "け", "こ"],
        ["さ", "し", "す", "せ", "そ"],
        ["た", "ち", "つ", "て", "と"],
        ["な", "に", "ぬ", "ね", "の"],
        ["は", "ひ", "ふ", "へ", "ほ"],
        ["ま", "み", "む", "め", "も"],
        ["や", "「", "ゆ", "」", "よ"],
        ["ら", "り", "る", "れ", "ろ"],
        ["わ", "を", "ん", "ー", nil],
        ["、", "。", "？", "！", nil],
    ]

    static let enKeys: [[String?]] = [
        ["@", "#", "/", "&", "_"],
        ["a", "b", "c", nil, nil],
        ["d", "e", "f", nil, nil],
        ["g", "h", "i", nil, nil],
        ["j", "k", "l", nil, nil],
        ["m", "n", "o", nil, nil],
        ["p", "q", "r", "s", nil],
        ["t", "u", "v", nil, nil],
        ["w", "x", "y", "z", nil],
        ["'", "-", nil, nil, nil],
        [".", ",", "?", "!", nil],
    ]

    static let numKeys: [[String?]] = [
        ["1", "@", "#", "/", "_"],
        ["2", "\"", "$", "¥", "\\"],
        ["3", "%", "&", "*", "+"],
        ["4", "=", "<", ">", "^"],
        ["5", "[", "]", "{", "}"],
        ["6", "(", ")", ":", ";"],
        ["7", "|", "~", "`", "'"],
        ["8", nil, nil, nil, nil],
        ["9", nil, nil, nil, nil],
        ["0", nil, nil, nil, nil],
        [".", ",", "-", "?", "!"],
    ]

    static let gridKana: [[String]] = [
        ["🌐", "あ", "か", "さ", "削除"],
        ["←", "た", "な", "は", "→"],
        ["123", "ま", "や", "ら", "空白\n変換"],
        ["ABC", "゛゜小", "わ", "、", "確定\n改行"],
    ]

    static let gridEn: [[String]] = [
        ["🌐", "@#/&_", "abc", "def", "del"],
        ["←", "ghi", "jkl", "mno", "→"],
        ["123", "pqrs", "tuv", "wxyz", "space"],
        ["かな", "a⇄A", "'-", ".,?!", "enter"],
    ]

    static let gridNum: [[String]] = [
        ["🌐", "1\n@ # / _", "2\n\" $ ¥ \\", "3\n% & * +", "del"],
        ["←", "4\n= < > ^", "5\n[ ] { }", "6\n( ) : ;", "→"],
        ["ABC", "7\n| ~ ` '", "8", "9", "space"],
        ["かな", "", "0", ".\n, - ? !", "enter"],
    ]

    static let keyIndex: [[Int]] = [
        [-1, 0, 1, 2, -1],
        [-1, 3, 4, 5, -1],
        [-1, 6, 7, 8, -1],
        [-1, -1, 9, 10, -1],
    ]

    static func charAt(mode: KanadeMode, key: Int, direction: FlickDirection) -> String? {
        let table: [[String?]]
        switch mode {
        case .kana: table = kanaKeys
        case .en: table = enKeys
        case .num: table = numKeys
        }
        guard key >= 0, key < table.count else { return nil }
        return table[key][direction.rawValue]
    }

    static func gridLabel(mode: KanadeMode, row: Int, col: Int) -> String {
        switch mode {
        case .kana: return gridKana[row][col]
        case .en: return gridEn[row][col]
        case .num: return gridNum[row][col]
        }
    }

    static func keyIndexAt(row: Int, col: Int) -> Int {
        return keyIndex[row][col]
    }

    static func funcKeyAt(row: Int, col: Int) -> KanadeFuncKey? {
        switch (row, col) {
        case (0, 0): return .globe
        case (0, 4): return .backspace
        case (1, 0): return .left
        case (1, 4): return .right
        case (2, 0): return .numSwitch
        case (2, 4): return .space
        case (3, 0): return .modeSwitch
        case (3, 1): return .caseOrVoicing
        case (3, 4): return .enter
        default: return nil
        }
    }

    static func isPunctuation(_ ch: String) -> Bool {
        return ["、", "。", "？", "！", "「", "」"].contains(ch)
    }

    static func direction(dx: CGFloat, dy: CGFloat, threshold: CGFloat = 22) -> FlickDirection {
        let ax = abs(dx)
        let ay = abs(dy)
        if max(ax, ay) < threshold {
            return .tap
        }
        if ax >= ay {
            return dx < 0 ? .left : .right
        } else {
            return dy < 0 ? .up : .down
        }
    }
}

enum KanadeVoicing {
    private static let table: [String: String] = [
        "あ": "ぁ", "ぁ": "あ",
        "い": "ぃ", "ぃ": "い",
        "う": "ぅ", "ぅ": "ゔ", "ゔ": "う",
        "え": "ぇ", "ぇ": "え",
        "お": "ぉ", "ぉ": "お",
        "か": "が", "が": "か",
        "き": "ぎ", "ぎ": "き",
        "く": "ぐ", "ぐ": "く",
        "け": "げ", "げ": "け",
        "こ": "ご", "ご": "こ",
        "さ": "ざ", "ざ": "さ",
        "し": "じ", "じ": "し",
        "す": "ず", "ず": "す",
        "せ": "ぜ", "ぜ": "せ",
        "そ": "ぞ", "ぞ": "そ",
        "た": "だ", "だ": "た",
        "ち": "ぢ", "ぢ": "ち",
        "つ": "っ", "っ": "づ", "づ": "つ",
        "て": "で", "で": "て",
        "と": "ど", "ど": "と",
        "は": "ば", "ば": "ぱ", "ぱ": "は",
        "ひ": "び", "び": "ぴ", "ぴ": "ひ",
        "ふ": "ぶ", "ぶ": "ぷ", "ぷ": "ふ",
        "へ": "べ", "べ": "ぺ", "ぺ": "へ",
        "ほ": "ぼ", "ぼ": "ぽ", "ぽ": "ほ",
        "や": "ゃ", "ゃ": "や",
        "ゆ": "ゅ", "ゅ": "ゆ",
        "よ": "ょ", "ょ": "よ",
        "わ": "ゎ", "ゎ": "わ",
    ]

    static func next(_ ch: String) -> String? {
        return table[ch]
    }

    static func nextCharBeforeCursor(preedit: String, cursorByte: Int) -> String? {
        guard cursorByte > 0 else { return nil }
        let utf8 = Array(preedit.utf8)
        guard cursorByte <= utf8.count else { return nil }
        guard let prefix = String(bytes: utf8[0..<cursorByte], encoding: .utf8),
              let last = prefix.last else {
            return nil
        }
        return next(String(last))
    }
}

enum KanadeLetterCase {
    static func toggle(_ s: String?) -> String? {
        guard let s, s.count == 1, let ch = s.first, let ascii = ch.asciiValue else {
            return nil
        }
        if ascii >= 97 && ascii <= 122 {
            return String(UnicodeScalar(ascii - 32))
        }
        if ascii >= 65 && ascii <= 90 {
            return String(UnicodeScalar(ascii + 32))
        }
        return nil
    }
}
