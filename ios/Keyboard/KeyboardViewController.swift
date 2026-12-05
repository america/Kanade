import UIKit

final class KeyboardViewController: UIInputViewController {
    private let engineQueue = DispatchQueue(label: "dev.kanade.ime.engine")
    private var engineReady = false
    private var currentPreedit = ""

    private let statusLabel = UILabel()
    private let candidateScroll = UIScrollView()
    private let candidateStack = UIStackView()
    private let gridStack = UIStackView()

    private let rows: [[(title: String, action: String)]] = [
        [("あ", "ch:あ"), ("か", "ch:か"), ("さ", "ch:さ"), ("削除", "bs")],
        [("た", "ch:た"), ("な", "ch:な"), ("は", "ch:は"), ("変換", "space")],
        [("ま", "ch:ま"), ("や", "ch:や"), ("ら", "ch:ら"), ("確定", "enter")],
        [("🌐", "next"), ("わ", "ch:わ"), ("、", "ch:、"), ("改行", "ret")],
    ]

    override func viewDidLoad() {
        super.viewDidLoad()
        setupUI()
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
        view.backgroundColor = UIColor(white: 0.92, alpha: 1.0)

        let root = UIStackView()
        root.axis = .vertical
        root.spacing = 6
        root.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(root)

        NSLayoutConstraint.activate([
            root.topAnchor.constraint(equalTo: view.topAnchor, constant: 6),
            root.bottomAnchor.constraint(equalTo: view.bottomAnchor, constant: -6),
            root.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 6),
            root.trailingAnchor.constraint(equalTo: view.trailingAnchor, constant: -6),
        ])

        statusLabel.font = .systemFont(ofSize: 13)
        statusLabel.textColor = .secondaryLabel
        statusLabel.text = "辞書を読み込み中..."
        root.addArrangedSubview(statusLabel)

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

        gridStack.axis = .vertical
        gridStack.distribution = .fillEqually
        gridStack.spacing = 6
        for row in rows {
            let rowStack = UIStackView()
            rowStack.axis = .horizontal
            rowStack.distribution = .fillEqually
            rowStack.spacing = 6
            rowStack.heightAnchor.constraint(equalToConstant: 48).isActive = true
            for key in row {
                let btn = UIButton(type: .system)
                btn.setTitle(key.title, for: .normal)
                btn.titleLabel?.font = .systemFont(ofSize: 18, weight: .medium)
                btn.backgroundColor = .white
                btn.setTitleColor(.label, for: .normal)
                btn.layer.cornerRadius = 8
                btn.accessibilityIdentifier = key.action
                btn.addTarget(self, action: #selector(handleKeyTap(_:)), for: .touchUpInside)
                rowStack.addArrangedSubview(btn)
            }
            gridStack.addArrangedSubview(rowStack)
        }
        root.addArrangedSubview(gridStack)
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
            let ok = KanadeBridge.initialize(withDictionaryPath: skkPath,
                                             userDataDir: userDir,
                                             mozcDataDir: mozcDir)
            DispatchQueue.main.async {
                guard let self else { return }
                self.engineReady = ok
                self.statusLabel.text = ok ? "Kanade 準備完了" : "辞書の読み込みに失敗しました"
            }
        }
    }

    @objc private func handleKeyTap(_ sender: UIButton) {
        guard let action = sender.accessibilityIdentifier else { return }
        if action == "next" {
            advanceToNextInputMode()
            return
        }
        guard engineReady else { return }

        if action.hasPrefix("ch:") {
            let ch = String(action.dropFirst(3))
            let kind: KanadeKeyKind = (ch == "、") ? .punctuation : .letter
            sendKey(kind: kind, text: ch)
        } else if action == "bs" {
            sendKey(kind: .backspace, text: nil)
        } else if action == "space" {
            sendKey(kind: .space, text: nil)
        } else if action == "enter" {
            sendKey(kind: .enter, text: nil)
        } else if action == "ret" {
            textDocumentProxy.insertText("\n")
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

        if !currentPreedit.isEmpty {
            for _ in 0..<currentPreedit.count {
                textDocumentProxy.deleteBackward()
            }
        }
        if !output.committed.isEmpty {
            textDocumentProxy.insertText(output.committed)
        }
        currentPreedit = output.preedit
        if !currentPreedit.isEmpty {
            textDocumentProxy.insertText(currentPreedit)
        }

        statusLabel.text = currentPreedit.isEmpty ? "Kanade" : "入力中: \(currentPreedit) \(output.positionText)"
        updateCandidates(candidates: output.candidates, suggestions: output.suggestions)
    }

    private func updateCandidates(candidates: [String], suggestions: [String]) {
        for v in candidateStack.arrangedSubviews {
            candidateStack.removeArrangedSubview(v)
            v.removeFromSuperview()
        }
        let items = !candidates.isEmpty ? candidates : suggestions
        let isSuggestion = candidates.isEmpty && !suggestions.isEmpty
        for (idx, word) in items.enumerated() {
            let btn = UIButton(type: .system)
            btn.setTitle("  \(word)  ", for: .normal)
            btn.backgroundColor = .white
            btn.setTitleColor(.label, for: .normal)
            btn.layer.cornerRadius = 6
            btn.tag = idx
            btn.accessibilityIdentifier = isSuggestion ? "sug" : "cand"
            btn.addTarget(self, action: #selector(handleCandidateTap(_:)), for: .touchUpInside)
            candidateStack.addArrangedSubview(btn)
        }
    }

    @objc private func handleCandidateTap(_ sender: UIButton) {
        guard engineReady else { return }
        let idx = sender.tag
        if sender.accessibilityIdentifier == "sug" {
            engineQueue.async { [weak self] in
                let out = KanadeBridge.selectSuggestion(at: idx)
                DispatchQueue.main.async {
                    self?.apply(output: out, fallbackKind: .other)
                }
            }
        } else {
            // 候補ページ内 1〜9 番を数字キー選択で確定
            if idx < 9 {
                engineQueue.async { [weak self] in
                    let out = KanadeBridge.processKey(with: .digit, text: nil, digit: idx + 1, keypad: false)
                    DispatchQueue.main.async {
                        self?.apply(output: out, fallbackKind: .digit)
                    }
                }
            }
        }
    }
}
