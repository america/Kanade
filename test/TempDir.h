// TempDir.h
//
// テスト用の一時ディレクトリ。システムの一時ディレクトリ(TMPDIR、無ければ /tmp)の
// 下に専用のディレクトリを作り、デストラクタで中身ごと消す。
// 実際のホームディレクトリや test/data/ を、テストが汚さないために使う。
#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

class TempDir {
public:
    TempDir() {
        std::string pattern =
            (std::filesystem::temp_directory_path() / "kanade_test_XXXXXX")
                .string();
        std::vector<char> buffer(pattern.begin(), pattern.end());
        buffer.push_back('\0');
        if (mkdtemp(buffer.data()) == nullptr) {
            throw std::runtime_error("TempDir: mkdtemp failed");
        }
        path_ = buffer.data();
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }

    // 一時ディレクトリ直下(または相対パス)のファイルの、完全なパス。
    std::string File(const std::string& relative) const {
        return (path_ / relative).string();
    }

    // バイト列をそのまま書く(改行コードや NUL を変換しない)。
    void WriteFile(const std::string& relative, const std::string& content) const {
        std::ofstream out(File(relative), std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    std::string ReadFile(const std::string& relative) const {
        std::ifstream in(File(relative), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in),
                           std::istreambuf_iterator<char>());
    }

    // 一時ディレクトリ直下にあるエントリ(ファイル・ディレクトリ)の数。
    size_t EntryCount() const {
        size_t count = 0;
        for (const auto& entry : std::filesystem::directory_iterator(path_)) {
            (void)entry;
            ++count;
        }
        return count;
    }

private:
    std::filesystem::path path_;
};
