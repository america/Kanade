import UIKit

final class FlickPreviewView: UIView {
    private let cells: [FlickDirection: UILabel]

    override init(frame: CGRect) {
        var map: [FlickDirection: UILabel] = [:]
        for dir in [FlickDirection.tap, .left, .up, .right, .down] {
            let lbl = UILabel()
            lbl.textAlignment = .center
            lbl.font = .systemFont(ofSize: 20, weight: .semibold)
            lbl.layer.cornerRadius = 8
            lbl.clipsToBounds = true
            map[dir] = lbl
        }
        self.cells = map
        super.init(frame: frame)
        isUserInteractionEnabled = false
        for lbl in map.values {
            addSubview(lbl)
        }
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    func show(mode: KanadeMode, keyIndex: Int, active: FlickDirection, skin: KanadeSkin, anchorCenter: CGPoint, in bounds: CGRect) {
        let cellSize: CGFloat = 42
        let w = cellSize * 3
        let h = cellSize * 3
        let x = min(max(anchorCenter.x - w / 2, 4), bounds.width - w - 4)
        let y = max(anchorCenter.y - h / 2, 2)
        frame = CGRect(x: x, y: y, width: w, height: h)

        let positions: [FlickDirection: (Int, Int)] = [
            .up: (1, 0),
            .left: (0, 1),
            .tap: (1, 1),
            .right: (2, 1),
            .down: (1, 2),
        ]

        for (dir, pos) in positions {
            guard let lbl = cells[dir] else { continue }
            let ch = KanadeLayout.charAt(mode: mode, key: keyIndex, direction: dir)
            lbl.isHidden = (ch == nil)
            lbl.text = ch
            lbl.frame = CGRect(x: CGFloat(pos.0) * cellSize + 2,
                               y: CGFloat(pos.1) * cellSize + 2,
                               width: cellSize - 4,
                               height: cellSize - 4)
            if dir == active {
                lbl.backgroundColor = skin.previewBg
                lbl.textColor = skin.previewText
                lbl.layer.borderWidth = 0
            } else {
                lbl.backgroundColor = skin.keyBg
                lbl.textColor = skin.keyText
                lbl.layer.borderColor = skin.keyBorder.cgColor
                lbl.layer.borderWidth = 1
            }
        }
        isHidden = false
    }

    func hide() {
        isHidden = true
    }
}

final class FlickKeyView: UIView {
    let row: Int
    let col: Int
    var onFlickCommit: ((Int, Int, FlickDirection) -> Void)?
    var onFlickHover: ((Int, Int, FlickDirection?, CGPoint) -> Void)?
    var onFuncTap: ((Int, Int) -> Void)?
    var isRepeatable: Bool = false

    private let label = UILabel()
    private var startPoint: CGPoint = .zero
    private var currentDirection: FlickDirection = .tap
    private var isCharacterKey: Bool = false
    private var isPrimaryKey: Bool = false
    private var skin: KanadeSkin = KanadeSkin.all[0]
    private var repeatTimer: Timer?
    private var initialRepeatTimer: Timer?

    init(row: Int, col: Int) {
        self.row = row
        self.col = col
        super.init(frame: .zero)
        layer.cornerRadius = 8
        clipsToBounds = true

        label.textAlignment = .center
        label.numberOfLines = 2
        label.adjustsFontSizeToFitWidth = true
        label.minimumScaleFactor = 0.6
        label.translatesAutoresizingMaskIntoConstraints = false
        addSubview(label)
        NSLayoutConstraint.activate([
            label.topAnchor.constraint(equalTo: topAnchor, constant: 2),
            label.bottomAnchor.constraint(equalTo: bottomAnchor, constant: -2),
            label.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 2),
            label.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -2),
        ])
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    func configure(text: String, isCharacter: Bool, isPrimary: Bool, skin: KanadeSkin) {
        self.isCharacterKey = isCharacter
        self.isPrimaryKey = isPrimary
        self.skin = skin
        label.text = text
        isHidden = text.isEmpty
        if text.contains("\n") {
            label.font = .systemFont(ofSize: 13, weight: .medium)
        } else if text.count >= 3 {
            label.font = .systemFont(ofSize: 14, weight: .medium)
        } else {
            label.font = .systemFont(ofSize: 20, weight: .regular)
        }
        setPressed(false)
    }

    private func setPressed(_ pressed: Bool) {
        if pressed {
            backgroundColor = skin.keyPressedBg
            label.textColor = skin.keyText
            layer.borderWidth = 0
        } else if isPrimaryKey {
            backgroundColor = skin.accentBg
            label.textColor = skin.accentText
            layer.borderWidth = 0
        } else if isCharacterKey {
            backgroundColor = skin.keyBg
            label.textColor = skin.keyText
            layer.borderColor = skin.keyBorder.cgColor
            layer.borderWidth = 1
        } else {
            backgroundColor = skin.funcBg
            label.textColor = skin.funcText
            layer.borderColor = skin.keyBorder.cgColor
            layer.borderWidth = 1
        }
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let touch = touches.first else { return }
        startPoint = touch.location(in: self)
        currentDirection = .tap
        setPressed(true)

        if isCharacterKey {
            onFlickHover?(row, col, .tap, centerPointInSuperview())
        } else {
            onFuncTap?(row, col)
            if isRepeatable {
                startRepeat()
            }
        }
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard isCharacterKey, let touch = touches.first else { return }
        let p = touch.location(in: self)
        let dir = KanadeLayout.direction(dx: p.x - startPoint.x, dy: p.y - startPoint.y)
        if dir != currentDirection {
            currentDirection = dir
            onFlickHover?(row, col, dir, centerPointInSuperview())
        }
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        stopRepeat()
        setPressed(false)
        if isCharacterKey {
            onFlickHover?(row, col, nil, .zero)
            onFlickCommit?(row, col, currentDirection)
        }
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        stopRepeat()
        setPressed(false)
        if isCharacterKey {
            onFlickHover?(row, col, nil, .zero)
        }
    }

    private func centerPointInSuperview() -> CGPoint {
        return CGPoint(x: bounds.midX, y: bounds.midY)
    }

    private func startRepeat() {
        stopRepeat()
        initialRepeatTimer = Timer.scheduledTimer(withTimeInterval: 0.4, repeats: false) { [weak self] _ in
            guard let self else { return }
            self.repeatTimer = Timer.scheduledTimer(withTimeInterval: 0.07, repeats: true) { [weak self] _ in
                guard let self else { return }
                self.onFuncTap?(self.row, self.col)
            }
        }
    }

    private func stopRepeat() {
        initialRepeatTimer?.invalidate()
        initialRepeatTimer = nil
        repeatTimer?.invalidate()
        repeatTimer = nil
    }
}
