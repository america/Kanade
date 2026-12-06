import UIKit

struct KanadeSkin {
    let name: String
    let bgImageName: String?
    let keyboardBg: UIColor
    let keyBg: UIColor
    let keyPressedBg: UIColor
    let keyText: UIColor
    let keyBorder: UIColor
    let funcBg: UIColor
    let funcText: UIColor
    let accentBg: UIColor
    let accentText: UIColor
    let candidateBg: UIColor
    let candidateText: UIColor
    let positionText: UIColor
    let previewBg: UIColor
    let previewText: UIColor

    private static func hex(_ rgb: UInt32, alpha: CGFloat = 1.0) -> UIColor {
        let r = CGFloat((rgb >> 16) & 0xFF) / 255.0
        let g = CGFloat((rgb >> 8) & 0xFF) / 255.0
        let b = CGFloat(rgb & 0xFF) / 255.0
        return UIColor(red: r, green: g, blue: b, alpha: alpha)
    }

    static let all: [KanadeSkin] = [
        // 0: Kanade 藍
        KanadeSkin(
            name: "Kanade 藍",
            bgImageName: nil,
            keyboardBg: hex(0x1B1E42),
            keyBg: hex(0x292D5C),
            keyPressedBg: hex(0x3C4282),
            keyText: hex(0xF3F5FF),
            keyBorder: hex(0xFFFFFF, alpha: 0.10),
            funcBg: hex(0x21254F),
            funcText: hex(0xBCC3EB),
            accentBg: hex(0x5860D8),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x252957),
            candidateText: hex(0xE4E7FF),
            positionText: hex(0xAAB2DF),
            previewBg: hex(0x5860D8),
            previewText: hex(0xFFFFFF)
        ),
        // 1: ミッドナイト・ダーク
        KanadeSkin(
            name: "ダーク",
            bgImageName: nil,
            keyboardBg: hex(0x16181E),
            keyBg: hex(0x262933),
            keyPressedBg: hex(0x3A3F4F),
            keyText: hex(0xF1F3F9),
            keyBorder: hex(0xFFFFFF, alpha: 0.08),
            funcBg: hex(0x1D2028),
            funcText: hex(0xA5ADC2),
            accentBg: hex(0x4C78FF),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x22252F),
            candidateText: hex(0xDDE2F0),
            positionText: hex(0x9AA3B8),
            previewBg: hex(0x4C78FF),
            previewText: hex(0xFFFFFF)
        ),
        // 2: クラシック・ライト
        KanadeSkin(
            name: "ライト",
            bgImageName: nil,
            keyboardBg: hex(0xE4E8F0),
            keyBg: hex(0xFFFFFF),
            keyPressedBg: hex(0xD2D9EC),
            keyText: hex(0x1C1F2B),
            keyBorder: hex(0x000000, alpha: 0.08),
            funcBg: hex(0xD3D9E6),
            funcText: hex(0x343B52),
            accentBg: hex(0x282A77),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0xFFFFFF),
            candidateText: hex(0x222638),
            positionText: hex(0x555E75),
            previewBg: hex(0x282A77),
            previewText: hex(0xFFFFFF)
        ),
        // 3: 抹茶・和紙
        KanadeSkin(
            name: "抹茶",
            bgImageName: nil,
            keyboardBg: hex(0xE7E4D8),
            keyBg: hex(0xFDFCF7),
            keyPressedBg: hex(0xD5DEC9),
            keyText: hex(0x2A2D24),
            keyBorder: hex(0x3B5B43, alpha: 0.14),
            funcBg: hex(0xD9D6C6),
            funcText: hex(0x454A3C),
            accentBg: hex(0x3B5B43),
            accentText: hex(0xFDFCF7),
            candidateBg: hex(0xFDFCF7),
            candidateText: hex(0x2E3328),
            positionText: hex(0x5D6352),
            previewBg: hex(0x3B5B43),
            previewText: hex(0xFFFFFF)
        ),
        // 4: サイバー・ネオン
        KanadeSkin(
            name: "サイバー",
            bgImageName: nil,
            keyboardBg: hex(0x0C0F16),
            keyBg: hex(0x131824),
            keyPressedBg: hex(0x1B2F45),
            keyText: hex(0xE4F8FF),
            keyBorder: hex(0x00D4FF, alpha: 0.30),
            funcBg: hex(0x10141F),
            funcText: hex(0x7FD9EC),
            accentBg: hex(0x00B8E6),
            accentText: hex(0x06131A),
            candidateBg: hex(0x131824),
            candidateText: hex(0xB8EEFB),
            positionText: hex(0x66C2D9),
            previewBg: hex(0x00B8E6),
            previewText: hex(0x06131A)
        ),
        // 5: 夕日（イラスト背景）
        KanadeSkin(
            name: "夕日",
            bgImageName: "skin_sunset",
            keyboardBg: hex(0x1B1626),
            keyBg: hex(0x161022, alpha: 0.56),
            keyPressedBg: hex(0xFF8A50, alpha: 0.60),
            keyText: hex(0xFFF7F0),
            keyBorder: hex(0xFFD2AA, alpha: 0.22),
            funcBg: hex(0x100C1C, alpha: 0.66),
            funcText: hex(0xFFD6B8),
            accentBg: hex(0xEB6C42, alpha: 0.88),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x161022, alpha: 0.62),
            candidateText: hex(0xFFF2E6),
            positionText: hex(0xFFD6B8),
            previewBg: hex(0xDC5C34, alpha: 0.92),
            previewText: hex(0xFFFFFF)
        ),
        // 6: 夜桜・月夜（イラスト背景）
        KanadeSkin(
            name: "夜桜",
            bgImageName: "skin_sakura",
            keyboardBg: hex(0x141830),
            keyBg: hex(0x12162C, alpha: 0.56),
            keyPressedBg: hex(0xF4A7C3, alpha: 0.60),
            keyText: hex(0xFFF5F8),
            keyBorder: hex(0xFFB8D0, alpha: 0.22),
            funcBg: hex(0x0E1224, alpha: 0.66),
            funcText: hex(0xFFCFE0),
            accentBg: hex(0xD96C98, alpha: 0.88),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x12162C, alpha: 0.62),
            candidateText: hex(0xFFEEF4),
            positionText: hex(0xFFCFE0),
            previewBg: hex(0xD96C98, alpha: 0.92),
            previewText: hex(0xFFFFFF)
        ),
        // 7: 浮世絵・青海波（イラスト背景）
        KanadeSkin(
            name: "青海波",
            bgImageName: "skin_wave",
            keyboardBg: hex(0x102034),
            keyBg: hex(0x0D1C30, alpha: 0.60),
            keyPressedBg: hex(0xD8B86A, alpha: 0.60),
            keyText: hex(0xFDF8EB),
            keyBorder: hex(0xE2C785, alpha: 0.25),
            funcBg: hex(0x0A1626, alpha: 0.70),
            funcText: hex(0xE8D7AC),
            accentBg: hex(0x2E5A88, alpha: 0.90),
            accentText: hex(0xFDF8EB),
            candidateBg: hex(0x0D1C30, alpha: 0.65),
            candidateText: hex(0xFDF8EB),
            positionText: hex(0xE8D7AC),
            previewBg: hex(0x2E5A88, alpha: 0.92),
            previewText: hex(0xFDF8EB)
        ),
        // 8: サイバーシティ（イラスト背景）
        KanadeSkin(
            name: "サイバー街",
            bgImageName: "skin_cybercity",
            keyboardBg: hex(0x0A0E18),
            keyBg: hex(0x0B101E, alpha: 0.56),
            keyPressedBg: hex(0x00D8FF, alpha: 0.60),
            keyText: hex(0xE8FAFF),
            keyBorder: hex(0x00D8FF, alpha: 0.28),
            funcBg: hex(0x080C18, alpha: 0.66),
            funcText: hex(0x8BE8FF),
            accentBg: hex(0xD938A8, alpha: 0.88),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x0B101E, alpha: 0.62),
            candidateText: hex(0xD6F7FF),
            positionText: hex(0x8BE8FF),
            previewBg: hex(0xD938A8, alpha: 0.92),
            previewText: hex(0xFFFFFF)
        ),
        // 9: 星空・天の川（イラスト背景）
        KanadeSkin(
            name: "星空",
            bgImageName: "skin_starry",
            keyboardBg: hex(0x0B1024),
            keyBg: hex(0x0D132B, alpha: 0.54),
            keyPressedBg: hex(0x7B8CFF, alpha: 0.60),
            keyText: hex(0xF2F5FF),
            keyBorder: hex(0xB6C4FF, alpha: 0.22),
            funcBg: hex(0x090E21, alpha: 0.65),
            funcText: hex(0xC2CEFF),
            accentBg: hex(0x6370E8, alpha: 0.88),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x0D132B, alpha: 0.62),
            candidateText: hex(0xE8EEFF),
            positionText: hex(0xC2CEFF),
            previewBg: hex(0x6370E8, alpha: 0.92),
            previewText: hex(0xFFFFFF)
        ),
        // 10: 月夜の猫（イラスト背景）
        KanadeSkin(
            name: "月夜の猫",
            bgImageName: "skin_cat",
            keyboardBg: hex(0x161A28),
            keyBg: hex(0x181624, alpha: 0.56),
            keyPressedBg: hex(0xE89B4C, alpha: 0.60),
            keyText: hex(0xFFF6EB),
            keyBorder: hex(0xF2C48D, alpha: 0.22),
            funcBg: hex(0x12101C, alpha: 0.66),
            funcText: hex(0xF5D5A8),
            accentBg: hex(0xD47E38, alpha: 0.88),
            accentText: hex(0xFFFFFF),
            candidateBg: hex(0x181624, alpha: 0.62),
            candidateText: hex(0xFFF2E2),
            positionText: hex(0xF5D5A8),
            previewBg: hex(0xD47E38, alpha: 0.92),
            previewText: hex(0xFFFFFF)
        ),
    ]

    static func of(_ index: Int) -> KanadeSkin {
        guard index >= 0, index < all.count else { return all[0] }
        return all[index]
    }
}
