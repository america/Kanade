import SwiftUI

@main
struct KanadeApp: App {
    @State private var text: String = ""

    var body: some Scene {
        WindowGroup {
            VStack(alignment: .leading, spacing: 16) {
                Text("Kanade")
                    .font(.largeTitle.bold())
                Text("設定 → 一般 → キーボード → キーボード → 新しいキーボードを追加 → Kanade を有効にして、下の欄で 🌐 キーから切り替えてください。")
                    .font(.subheadline)
                    .foregroundColor(.secondary)
                TextEditor(text: $text)
                    .frame(minHeight: 160)
                    .padding(8)
                    .overlay(
                        RoundedRectangle(cornerRadius: 10)
                            .stroke(Color.secondary.opacity(0.4), lineWidth: 1)
                    )
                Spacer()
            }
            .padding()
        }
    }
}
