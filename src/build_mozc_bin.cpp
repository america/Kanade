// mozc.bin を組み立てる実行ファイル。
//   build_mozc_bin <入力のディレクトリ>
//     → <入力のディレクトリ>/mozc.bin を作る。失敗したら終了コード 1 と理由。
#include "../include/MozcDataBin.h"

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "使い方: build_mozc_bin <入力のディレクトリ>" << std::endl;
        return 1;
    }
    try {
        const std::filesystem::path dir(argv[1]);
        const std::string outPath = (dir / "mozc.bin").string();
        std::string error;
        if (!MozcDataBin::Build(dir.string(), outPath, &error)) {
            std::cerr << error << std::endl;
            return 1;
        }
        return 0;
    } catch (const std::exception& e) {
        // Build は例外を投げないが、入口のパスの組み立てなどの保険。
        std::cerr << "mozc.bin の組み立てに失敗した: " << e.what() << std::endl;
        return 1;
    } catch (...) {
        std::cerr << "mozc.bin の組み立てに失敗した" << std::endl;
        return 1;
    }
}
