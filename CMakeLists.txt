# CMake の最低の版を指定する
cmake_minimum_required(VERSION 3.10)

# プロジェクトの名前と版、言語
project(Kanade VERSION 1.0 LANGUAGES CXX)

# C++ の規格を指定する
set(CMAKE_CXX_STANDARD 17)

# Google Test を探す
find_package(GTest REQUIRED)

# GTest のヘッダの場所を足す
include_directories(${GTEST_INCLUDE_DIRS})

# このプロジェクトのヘッダの場所を足す
include_directories(include)

# コンパイルするソースを並べる
set(SOURCES
    src/Dictionary.cpp
    src/ConversionEngine.cpp
    src/LearningStore.cpp
    src/RomajiConverter.cpp
    src/KeyDispatch.cpp
    src/CandidateBuilder.cpp
    src/Okurigana.cpp
    src/MozcData.cpp
    src/SentenceConverter.cpp
    src/BoundaryRules.cpp
    src/ConversionSession.cpp
    src/SegmentedConverter.cpp
    src/Composition.cpp
    src/Suggester.cpp
    src/main.cpp
)

# テストのフォルダを足す
add_subdirectory(test)

# JNI ブリッジの受け入れテスト(android/test/KanadeJni_test.cpp)は、ソースをテキストとして読む
# ホストのテスト。Android のヘッダを使わないので、ホストの runTests にも入れて、`./build.sh` と
# 合否の `./build/test/runTests` で実行されるようにする。
# android/CMakeLists.txt 側にも、単独で実行できるターゲットを置いてある。
target_sources(runTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/android/test/KanadeJni_test.cpp")

# ソースから実行ファイルを作る
add_executable(kanade-cli ${SOURCES})

# mozc.bin を組み立てる実行ファイル。ビルドのときに1回使う(読む側は src/MozcData.cpp)。
add_executable(build_mozc_bin
    src/build_mozc_bin.cpp
    src/MozcDataBin.cpp
    src/BoundaryRules.cpp)

# 実機で使う kanade-cli だけを -O2 で作る(文の変換のデータの読み込みが、最適化なしでは約5秒かかる)。テストのターゲット(runTests など)は、カバレッジの正確さのため、
# 変えない。CMAKE_BUILD_TYPE は変えない(テスト側まで変わるため)。
# PRIVATE なので、このターゲットのコンパイルにだけ効く(kanade-cli をリンクするターゲットは無い)。
target_compile_options(kanade-cli PRIVATE -O2)

# GTest と pthread をリンクする
target_link_libraries(kanade-cli ${GTEST_LIBRARIES} pthread)

# fcitx5 のアドオンは、fcitx5 の開発ファイルがある環境でだけビルドする
# (fcitx5 を入れない CI では作らない)。
find_package(Fcitx5Core QUIET)
if(Fcitx5Core_FOUND)
    message(STATUS "Fcitx5Core found, building fcitx5 addon")
    add_subdirectory(fcitx5)
else()
    message(STATUS "Fcitx5Core not found, skipping fcitx5 addon")
endif()
