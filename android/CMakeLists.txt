# Android NDK (arm64-v8a) 向けの、Kanade コアの独立した CMake の根。
#
# ホストのビルド(トップレベルの CMakeLists.txt・build.sh・test/・fcitx5/)からは
# 参照しない。`cmake -S android` で、ホストとは別の根として単独に構成する。
#
# 構成の例(CMAKE_BUILD_TYPE は呼び出し側が与える):
#   cmake -S android -B android/build \
#     -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
#     -DANDROID_ABI=arm64-v8a \
#     -DCMAKE_BUILD_TYPE=Release

cmake_minimum_required(VERSION 3.13)

# API レベル(既定 android-24、呼び出し側で -DANDROID_PLATFORM=android-XX により上書き可)。
# NDK ツールチェーンは、これを設定しないと各 ABI の下限(arm64-v8a は 21)に落とす
# (build/cmake/adjust_api_level.cmake)。ツールチェーンは project() のときに読まれるので、
# project() より前に置く。
set(ANDROID_PLATFORM android-24 CACHE STRING "Minimum Android API level")

project(KanadeAndroid VERSION 1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)

# コアのソースと JNI ブリッジを、1 本の libkanade.so にまとめる。
# ターゲット名は kanade。PREFIX は触らないので、出力は libkanade.so になる
# (System.loadLibrary("kanade") がこれを読む)。
add_library(kanade SHARED
    ../src/Dictionary.cpp
    ../src/ConversionEngine.cpp
    ../src/LearningStore.cpp
    ../src/RomajiConverter.cpp
    ../src/KeyDispatch.cpp
    ../src/CandidateBuilder.cpp
    ../src/Okurigana.cpp
    ../src/MozcData.cpp
    ../src/SentenceConverter.cpp
    ../src/BoundaryRules.cpp
    ../src/ConversionSession.cpp
    ../src/SegmentedConverter.cpp
    ../src/Composition.cpp
    ../src/Suggester.cpp
    ../src/CandidatePager.cpp
    ../src/KanadeSession.cpp
    jni/kanade_jni.cpp)

# 実機の最適化(文の変換のデータの読み込みが、最適化なしでは約5秒かかる)。
target_compile_options(kanade PRIVATE -O2)

# Android 15+ の 16KB ページ要件。リンクのオプションなので target_link_options に書く。
target_link_options(kanade PRIVATE "-Wl,-z,max-page-size=16384")

# JNI のエラー(辞書が開けない、初期化に失敗した)を logcat に出すため。
target_link_libraries(kanade log)

# JNI ブリッジの受け入れテスト(android/test/KanadeJni_test.cpp)は、ソースをテキストとして
# 読むホストのテスト。NDK のクロスコンパイルには含めない(ツールチェーン側に GTest も無い)。
# ツールチェーン無しでこのディレクトリを構成したときだけ、GTest があれば登録する。
# このプロジェクトの kanade 自体は NDK のヘッダ(jni.h・android/log.h)を要するので、
# ホストでは次のように、テストのターゲットだけをビルドして、リポジトリの根から実行する:
#   cmake -S android -B <host-build>
#   cmake --build <host-build> --target kanadeJniTests
#   ./<host-build>/kanadeJniTests
if(NOT ANDROID)
    find_package(GTest QUIET)
    if(GTest_FOUND)
        enable_testing()
        add_executable(kanadeJniTests EXCLUDE_FROM_ALL test/KanadeJni_test.cpp)
        target_link_libraries(kanadeJniTests PRIVATE GTest::GTest GTest::Main pthread)
    endif()
endif()
