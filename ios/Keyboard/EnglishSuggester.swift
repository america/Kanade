import Foundation

final class EnglishSuggester {
    private var words: [String] = []

    func loadFromBundle() {
        guard let path = Bundle.main.path(forResource: "en_words", ofType: "txt"),
              let text = try? String(contentsOfFile: path, encoding: .ascii) else {
            return
        }
        words = text.split(whereSeparator: \.isNewline).map(String.init)
    }

    func suggest(prefix: String, limit: Int = 6) -> [String] {
        guard !prefix.isEmpty, limit > 0, !words.isEmpty else { return [] }
        for scalar in prefix.unicodeScalars {
            let v = scalar.value
            if !((v >= 65 && v <= 90) || (v >= 97 && v <= 122)) {
                return []
            }
        }
        let allUpper = prefix.count >= 2 && prefix == prefix.uppercased()
        let firstUpper = !allUpper && (prefix.first?.isUppercase == true)
        let lower = prefix.lowercased()

        var out: [String] = []
        out.reserveCapacity(limit)
        var exact: String?
        for w in words {
            if w == lower {
                exact = formatCase(w, allUpper: allUpper, firstUpper: firstUpper)
            } else if w.hasPrefix(lower) {
                out.append(formatCase(w, allUpper: allUpper, firstUpper: firstUpper))
                if out.count >= limit { break }
            }
        }
        if let exact {
            out.insert(exact, at: 0)
            if out.count > limit { out.removeLast() }
        }
        return out
    }

    private func formatCase(_ word: String, allUpper: Bool, firstUpper: Bool) -> String {
        if allUpper { return word.uppercased() }
        if firstUpper, let first = word.first {
            return String(first).uppercased() + word.dropFirst()
        }
        return word
    }
}
