#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

#include "../include/ConversionEngine.h"
#include "../include/Dictionary.h"
#include "../include/MozcData.h"
#include "../include/RomajiConverter.h"
#include "../include/SentenceConverter.h"

namespace {

// 文の変換のデータの置き場所: KANADE_MOZC_DATA が設定されていて空でなければ、それ。
// なければ、MozcData::DefaultDir() の決め方。
std::string MozcPathFromEnvironment() {
    const char* path = std::getenv("KANADE_MOZC_DATA");
    if (path != nullptr && path[0] != '\0') {
        return path;
    }
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    return MozcData::DefaultDir(xdg != nullptr ? xdg : "",
                                home != nullptr ? home : "");
}

}  // namespace

int main() {
    const std::string dict_path = "data/SKK-JISYO.L";

    std::cout << "辞書を読み込んでいます: " << dict_path << std::endl;
    Dictionary dictionary(dict_path);
    std::cout << dictionary.EntryCount() << " 件の読みを読み込みました。" << std::endl;

    // 文の変換のデータと変換器は、ConversionEngine より先に作る(エンジンは、変換器を借りる)。
    std::string mozc_error;
    std::unique_ptr<MozcData> mozc_data =
        MozcData::Load(MozcPathFromEnvironment(), &mozc_error);
    std::unique_ptr<MozcSentenceConverter> sentence_converter;
    if (mozc_data == nullptr) {
        std::cout << "文の変換を使いません: " << mozc_error << std::endl;
    } else {
        sentence_converter =
            std::make_unique<MozcSentenceConverter>(*mozc_data, &dictionary);
        std::cout << "文の変換のデータを読み込みました。" << std::endl;
    }

    ConversionEngine engine(dictionary, nullptr, sentence_converter.get());
    RomajiConverter romaji_converter;

    std::cout << "ローマ字で入力してください（終了するには q）:" << std::endl;

    std::string input;
    while (true) {
        std::cout << "> ";
        if (!std::getline(std::cin, input)) {
            break;  // EOF
        }
        if (input == "q") {
            break;
        }
        if (input.empty()) {
            continue;
        }

        std::string reading = romaji_converter.ToHiragana(input);
        std::cout << "  (" << reading << ")" << std::endl;

        std::vector<std::string> candidates = engine.Convert(reading);
        if (candidates.empty()) {
            std::cout << "（候補なし）" << std::endl;
        } else {
            for (size_t i = 0; i < candidates.size(); ++i) {
                std::cout << (i + 1) << ": " << candidates[i] << "  ";
            }
            std::cout << std::endl;
        }
    }

    return 0;
}
