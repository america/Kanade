import UIKit

final class KeyboardViewController: UIInputViewController {
    private let engineQueue = DispatchQueue(label: "dev.kanade.ime.engine")
    private var engineReady = false
    private var currentMode: KanadeMode = .kana
    private var skinIndex: Int = UserDefaults.standard.integer(forKey: "kanade_skin_index")
    private var lastPreedit: String = ""
    private var lastCursorByte: Int = 0
    private var showingCandidates: Bool = false
    private var enComposing: String = ""
    private let englishSuggester = EnglishSuggester()
    private var currentEnSuggestions: [String] = []

    private let feedback = UIImpactFeedbackGenerator(style: .light)
    private let bgImageView = UIImageView()
    private let bgScrimView = UIView()
    private let statusLabel = UILabel()
    private let skinButton = UIButton(type: .system)
    private let candidateScroll = UIScrollView()
    private let candidateStack = UIStackView()
    private let previewView = FlickPreviewView()
    private var keyViews: [[FlickKeyView]] = []

    private var currentSkin: KanadeSkin { KanadeSkin.of(skinIndex) }

    override func viewDidLoad() {
        super.viewDidLoad()
        setupUI()
        applySkin()
        initEngine()
    }

    override func textDidChange(_ textInput: UITextInput?) {
        super.textDidChange(textInput)
        let isSensitive = textDocumentProxy.isSecureTextEntry == true
        engineQueue.async {
            KanadeBridge.setSensitive(isSensitive)
        }
    }

    private func setupUI() {
        view.backgroundColor = UIColor(white: 0.90, alpha: 1.0)

        bgImageView.contentMode = .scaleAspectFill
        bgImageView.clipsToBounds = true
        bgImageView.isUserInteractionEnabled = false
        bgImageView.isHidden = true
        bgImageView.setContentHuggingPriority(.defaultLow, for: .vertical)
        bgImageView.setContentCompressionResistancePriority(.defaultLow, for: .vertical)
        bgImageView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(bgImageView)

        bgScrimView.backgroundColor = UIColor(red: 16/255.0, green: 12/255.0, blue: 26/255.0, alpha: 0.22)
        bgScrimView.isUserInteractionEnabled = false
        bgScrimView.isHidden = true
        bgScrimView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(bgScrimView)

        NSLayoutConstraint.activate([
            bgImageView.topAnchor.constraint(equalTo: view.topAnchor),
            bgImageView.bottomAnchor.constraint(equalTo: view.bottomAnchor),
            bgImageView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            bgImageView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            bgScrimView.topAnchor.constraint(equalTo: view.topAnchor),
            bgScrimView.bottomAnchor.constraint(equalTo: view.bottomAnchor),
            bgScrimView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            bgScrimView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
        ])

        let root = UIStackView()
        root.axis = .vertical
        root.spacing = 5
        root.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(root)

        NSLayoutConstraint.activate([
            root.topAnchor.constraint(equalTo: view.topAnchor, constant: 6),
            root.bottomAnchor.constraint(equalTo: view.bottomAnchor, constant: -6),
            root.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 5),
            root.trailingAnchor.constraint(equalTo: view.trailingAnchor, constant: -5),
        ])

        let topBar = UIStackView()
        topBar.axis = .horizontal
        topBar.alignment = .center
        topBar.spacing = 8

        statusLabel.font = .systemFont(ofSize: 12)
        statusLabel.text = "辞書を読み込み中..."
        topBar.addArrangedSubview(statusLabel)

        skinButton.titleLabel?.font = .systemFont(ofSize: 12, weight: .medium)
        skinButton.contentEdgeInsets = UIEdgeInsets(top: 2, left: 8, bottom: 2, right: 8)
        skinButton.layer.cornerRadius = 6
        skinButton.setContentHuggingPriority(.required, for: .horizontal)
        skinButton.addTarget(self, action: #selector(cycleSkin), for: .touchUpInside)
        topBar.addArrangedSubview(skinButton)
        root.addArrangedSubview(topBar)

        candidateScroll.showsHorizontalScrollIndicator = false
        candidateScroll.heightAnchor.constraint(equalToConstant: 36).isActive = true
        candidateStack.axis = .horizontal
        candidateStack.spacing = 6
        candidateStack.translatesAutoresizingMaskIntoConstraints = false
        candidateScroll.addSubview(candidateStack)
        NSLayoutConstraint.activate([
            candidateStack.topAnchor.constraint(equalTo: candidateScroll.topAnchor),
            candidateStack.bottomAnchor.constraint(equalTo: candidateScroll.bottomAnchor),
            candidateStack.leadingAnchor.constraint(equalTo: candidateScroll.leadingAnchor),
            candidateStack.trailingAnchor.constraint(equalTo: candidateScroll.trailingAnchor),
            candidateStack.heightAnchor.constraint(equalTo: candidateScroll.heightAnchor),
        ])
        root.addArrangedSubview(candidateScroll)

        let grid = UIStackView()
        grid.axis = .vertical
        grid.distribution = .fillEqually
        grid.spacing = 5

        for r in 0..<4 {
            let rowStack = UIStackView()
            rowStack.axis = .horizontal
            rowStack.distribution = .fillEqually
            rowStack.spacing = 5
            rowStack.heightAnchor.constraint(equalToConstant: 52).isActive = true
            var rowKeys: [FlickKeyView] = []
            for c in 0..<5 {
                let kv = FlickKeyView(row: r, col: c)
                let fn = KanadeLayout.funcKeyAt(row: r, col: c)
                kv.isRepeatable = (fn == .backspace || fn == .left || fn == .right)
                kv.onFlickCommit = { [weak self] row, col, dir in
                    self?.handleFlickCommit(row: row, col: col, direction: dir)
                }
                kv.onFlickHover = { [weak self] row, col, dir, localCenter in
                    self?.handleFlickHover(row: row, col: col, direction: dir, localCenter: localCenter)
                }
                kv.onFuncTap = { [weak self] row, col in
                    self?.handleFuncTap(row: row, col: col)
                }
                rowStack.addArrangedSubview(kv)
                rowKeys.append(kv)
            }
            keyViews.append(rowKeys)
            grid.addArrangedSubview(rowStack)
        }
        root.addArrangedSubview(grid)

        previewView.isHidden = true
        view.addSubview(previewView)
    }

    @objc private func cycleSkin() {
        feedback.impactOccurred()
        skinIndex = (skinIndex + 1) % KanadeSkin.all.count
        UserDefaults.standard.set(skinIndex, forKey: "kanade_skin_index")
        applySkin()
    }

    private func applySkin() {
        let s = currentSkin
        view.backgroundColor = s.keyboardBg
        if let name = s.bgImageName,
           let path = Bundle.main.path(forResource: name, ofType: "jpg"),
           let img = UIImage(contentsOfFile: path) {
            bgImageView.image = img
            bgImageView.isHidden = false
            bgScrimView.isHidden = false
        } else {
            bgImageView.isHidden = true
            bgScrimView.isHidden = true
        }
        statusLabel.textColor = s.positionText
        skinButton.setTitle("🎨 \(s.name)", for: .normal)
        skinButton.backgroundColor = s.funcBg
        skinButton.setTitleColor(s.funcText, for: .normal)
        refreshKeyLabels()
    }

    private func refreshKeyLabels() {
        let s = currentSkin
        for r in 0..<4 {
            for c in 0..<5 {
                let label = KanadeLayout.gridLabel(mode: currentMode, row: r, col: c)
                let keyIdx = KanadeLayout.keyIndexAt(row: r, col: c)
                let isChar = (keyIdx >= 0 && !label.isEmpty)
                let isPrimary = (r == 3 && c == 4)
                keyViews[r][c].configure(text: label, isCharacter: isChar, isPrimary: isPrimary, skin: s)
            }
        }
    }

    private func initEngine() {
        guard let dictDir = Bundle.main.resourceURL?.appendingPathComponent("dict") else {
            statusLabel.text = "辞書フォルダが見つかりません"
            return
        }
        let skkPath = dictDir.appendingPathComponent("SKK-JISYO.L").path
        let mozcDir = dictDir.path
        let userDir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first?.path ?? ""

        engineQueue.async { [weak self] in
            self?.englishSuggester.loadFromBundle()
            let ok = KanadeBridge.initialize(withDictionaryPath: skkPath,
                                             userDataDir: userDir,
                                             mozcDataDir: mozcDir)
            DispatchQueue.main.async {
                guard let self else { return }
                self.engineReady = ok
                self.statusLabel.text = ok ? "Kanade" : "辞書の読み込みに失敗しました"
            }
        }
    }

    private func handleFlickHover(row: Int, col: Int, direction: FlickDirection?, localCenter: CGPoint) {
        guard let dir = direction else {
            previewView.hide()
            return
        }
        let keyIdx = KanadeLayout.keyIndexAt(row: row, col: col)
        guard keyIdx >= 0 else { return }
        let kv = keyViews[row][col]
        let pt = kv.convert(localCenter, to: view)
        previewView.show(mode: currentMode, keyIndex: keyIdx, active: dir, skin: currentSkin, anchorCenter: pt, in: view.bounds)
    }

    private func handleFlickCommit(row: Int, col: Int, direction: FlickDirection) {
        feedback.impactOccurred()
        let keyIdx = KanadeLayout.keyIndexAt(row: row, col: col)
        guard keyIdx >= 0,
              let ch = KanadeLayout.charAt(mode: currentMode, key: keyIdx, direction: direction) else {
            return
        }

        if currentMode == .kana {
            guard engineReady else { return }
            let kind: KanadeKeyKind = KanadeLayout.isPunctuation(ch) ? .punctuation : .letter
            sendKey(kind: kind, text: ch)
        } else if currentMode == .en {
            if KanadeLetterCase.toggle(ch) != nil {
                enComposing.append(ch)
                textDocumentProxy.setMarkedText(enComposing, selectedRange: NSRange(location: enComposing.utf16.count, length: 0))
                updateEnglishSuggestions()
            } else {
                commitEnComposing()
                textDocumentProxy.insertText(ch)
            }
        } else {
            textDocumentProxy.insertText(ch)
        }
    }

    private func handleFuncTap(row: Int, col: Int) {
        feedback.impactOccurred()
        guard let fn = KanadeLayout.funcKeyAt(row: row, col: col) else { return }

        switch fn {
        case .globe:
            advanceToNextInputMode()
        case .modeSwitch:
            let nextMode: KanadeMode = (currentMode == .kana) ? .en : .kana
            switchMode(to: nextMode)
        case .numSwitch:
            let nextMode: KanadeMode = (currentMode == .num) ? .en : .num
            switchMode(to: nextMode)
        case .caseOrVoicing:
            handleCaseOrVoicing()
        case .backspace:
            if currentMode == .en && !enComposing.isEmpty {
                enComposing.removeLast()
                if enComposing.isEmpty {
                    textDocumentProxy.setMarkedText("", selectedRange: NSRange(location: 0, length: 0))
                    textDocumentProxy.unmarkText()
                } else {
                    textDocumentProxy.setMarkedText(enComposing, selectedRange: NSRange(location: enComposing.utf16.count, length: 0))
                }
                updateEnglishSuggestions()
            } else if currentMode == .kana && engineReady && !lastPreedit.isEmpty {
                sendKey(kind: .backspace, text: nil)
            } else {
                textDocumentProxy.deleteBackward()
            }
        case .left:
            commitEnComposing()
            if currentMode == .kana && engineReady && !lastPreedit.isEmpty {
                sendKey(kind: .left, text: nil)
            } else {
                textDocumentProxy.adjustTextPosition(byCharacterOffset: -1)
            }
        case .right:
            commitEnComposing()
            if currentMode == .kana && engineReady && !lastPreedit.isEmpty {
                sendKey(kind: .right, text: nil)
            } else {
                textDocumentProxy.adjustTextPosition(byCharacterOffset: 1)
            }
        case .space:
            if currentMode == .kana && engineReady {
                sendKey(kind: .space, text: nil)
            } else {
                commitEnComposing()
                textDocumentProxy.insertText(" ")
            }
        case .enter:
            if currentMode == .en && !enComposing.isEmpty {
                commitEnComposing()
            } else if currentMode == .kana && engineReady && !lastPreedit.isEmpty {
                sendKey(kind: .enter, text: nil)
            } else {
                textDocumentProxy.insertText("\n")
            }
        }
    }

    private func commitEnComposing() {
        guard !enComposing.isEmpty else { return }
        enComposing = ""
        textDocumentProxy.unmarkText()
        clearEnglishSuggestions()
    }

    private func updateEnglishSuggestions() {
        let isSensitive = textDocumentProxy.isSecureTextEntry == true
        if currentMode != .en || isSensitive || enComposing.isEmpty {
            clearEnglishSuggestions()
            return
        }
        let items = englishSuggester.suggest(prefix: enComposing, limit: 6)
        currentEnSuggestions = items
        for v in candidateStack.arrangedSubviews {
            candidateStack.removeArrangedSubview(v)
            v.removeFromSuperview()
        }
        let s = currentSkin
        for (idx, word) in items.enumerated() {
            let btn = UIButton(type: .system)
            btn.setTitle("  \(word)  ", for: .normal)
            btn.titleLabel?.font = .systemFont(ofSize: 16, weight: .regular)
            btn.backgroundColor = s.candidateBg
            btn.setTitleColor(s.candidateText, for: .normal)
            btn.layer.cornerRadius = 6
            btn.tag = idx
            btn.accessibilityIdentifier = "en_sug"
            btn.addTarget(self, action: #selector(handleCandidateTap(_:)), for: .touchUpInside)
            candidateStack.addArrangedSubview(btn)
        }
    }

    private func clearEnglishSuggestions() {
        guard !currentEnSuggestions.isEmpty else { return }
        currentEnSuggestions = []
        for v in candidateStack.arrangedSubviews {
            candidateStack.removeArrangedSubview(v)
            v.removeFromSuperview()
        }
    }

    private func switchMode(to next: KanadeMode) {
        commitEnComposing()
        if currentMode == .kana && engineReady && !lastPreedit.isEmpty {
            engineQueue.async { [weak self] in
                let out = KanadeBridge.processKey(with: .enter, text: nil, digit: -1, keypad: false)
                DispatchQueue.main.async {
                    self?.apply(output: out, fallbackKind: .enter)
                    self?.currentMode = next
                    self?.refreshKeyLabels()
                }
            }
        } else {
            currentMode = next
            refreshKeyLabels()
        }
    }

    private func handleCaseOrVoicing() {
        if currentMode == .kana {
            guard engineReady, !showingCandidates,
                  let nextCh = KanadeVoicing.nextCharBeforeCursor(preedit: lastPreedit, cursorByte: lastCursorByte) else {
                return
            }
            engineQueue.async { [weak self] in
                _ = KanadeBridge.processKey(with: .backspace, text: nil, digit: -1, keypad: false)
                let out = KanadeBridge.processKey(with: .letter, text: nextCh, digit: -1, keypad: false)
                DispatchQueue.main.async {
                    self?.apply(output: out, fallbackKind: .letter)
                }
            }
        } else if currentMode == .en {
            guard !enComposing.isEmpty,
                  let last = enComposing.last,
                  let toggled = KanadeLetterCase.toggle(String(last)) else {
                return
            }
            enComposing.removeLast()
            enComposing.append(toggled)
            textDocumentProxy.setMarkedText(enComposing, selectedRange: NSRange(location: enComposing.utf16.count, length: 0))
            updateEnglishSuggestions()
        }
    }

    private func sendKey(kind: KanadeKeyKind, text: String?) {
        engineQueue.async { [weak self] in
            let out = KanadeBridge.processKey(with: kind, text: text, digit: -1, keypad: false)
            DispatchQueue.main.async {
                self?.apply(output: out, fallbackKind: kind)
            }
        }
    }

    private func apply(output: KanadeOutput, fallbackKind: KanadeKeyKind) {
        if !output.consumed {
            if fallbackKind == .backspace {
                textDocumentProxy.deleteBackward()
            } else if fallbackKind == .enter {
                textDocumentProxy.insertText("\n")
            }
            return
        }

        if !output.committed.isEmpty {
            // insertText は現在の markedText を置き換えて確定する
            textDocumentProxy.insertText(output.committed)
        }

        lastPreedit = output.preedit
        lastCursorByte = output.cursorByte
        showingCandidates = !output.segments.isEmpty

        if !output.preedit.isEmpty {
            let utf16Loc = utf16Offset(in: output.preedit, utf8ByteOffset: output.cursorByte)
            textDocumentProxy.setMarkedText(output.preedit, selectedRange: NSRange(location: utf16Loc, length: 0))
        } else if output.committed.isEmpty {
            textDocumentProxy.setMarkedText("", selectedRange: NSRange(location: 0, length: 0))
            textDocumentProxy.unmarkText()
        }

        statusLabel.text = output.positionText.isEmpty ? "Kanade" : "Kanade  \(output.positionText)"
        updateCandidates(candidates: output.candidates,
                         selectedIndex: output.selectedIndex,
                         suggestions: output.suggestions)
    }

    private func utf16Offset(in s: String, utf8ByteOffset: Int) -> Int {
        let bytes = Array(s.utf8)
        let clamped = max(0, min(utf8ByteOffset, bytes.count))
        guard let prefix = String(bytes: bytes[0..<clamped], encoding: .utf8) else {
            return s.utf16.count
        }
        return prefix.utf16.count
    }

    private func updateCandidates(candidates: [String], selectedIndex: Int, suggestions: [String]) {
        for v in candidateStack.arrangedSubviews {
            candidateStack.removeArrangedSubview(v)
            v.removeFromSuperview()
        }
        let items = !candidates.isEmpty ? candidates : suggestions
        let isSuggestion = candidates.isEmpty && !suggestions.isEmpty
        let pageSelected = (!isSuggestion && selectedIndex >= 0) ? (selectedIndex % 9) : -1

        let s = currentSkin
        for (idx, word) in items.enumerated() {
            let btn = UIButton(type: .system)
            btn.setTitle("  \(word)  ", for: .normal)
            btn.titleLabel?.font = .systemFont(ofSize: 16, weight: idx == pageSelected ? .bold : .regular)
            btn.backgroundColor = (idx == pageSelected) ? s.accentBg : s.candidateBg
            btn.setTitleColor((idx == pageSelected) ? s.accentText : s.candidateText, for: .normal)
            btn.layer.cornerRadius = 6
            btn.tag = idx
            btn.accessibilityIdentifier = isSuggestion ? "sug" : "cand"
            btn.addTarget(self, action: #selector(handleCandidateTap(_:)), for: .touchUpInside)
            candidateStack.addArrangedSubview(btn)
        }
    }

    @objc private func handleCandidateTap(_ sender: UIButton) {
        feedback.impactOccurred()
        let idx = sender.tag
        if sender.accessibilityIdentifier == "en_sug" {
            guard idx >= 0, idx < currentEnSuggestions.count else { return }
            let word = currentEnSuggestions[idx]
            enComposing = ""
            textDocumentProxy.insertText(word)
            clearEnglishSuggestions()
            return
        }
        guard engineReady else { return }
        if sender.accessibilityIdentifier == "sug" {
            engineQueue.async { [weak self] in
                let out = KanadeBridge.selectSuggestion(at: idx)
                DispatchQueue.main.async {
                    self?.apply(output: out, fallbackKind: .other)
                }
            }
        } else if idx < 9 {
            engineQueue.async { [weak self] in
                let out = KanadeBridge.processKey(with: .digit, text: nil, digit: idx + 1, keypad: false)
                DispatchQueue.main.async {
                    self?.apply(output: out, fallbackKind: .digit)
                }
            }
        }
    }
}
