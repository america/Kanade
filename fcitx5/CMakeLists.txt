include("${FCITX_INSTALL_CMAKECONFIG_DIR}/Fcitx5Utils/Fcitx5CompilerSettings.cmake")

add_library(kanade SHARED Engine.cpp CandidateNav.cpp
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
                                ../src/Suggester.cpp)
target_link_libraries(kanade PRIVATE Fcitx5::Core)
# 実機に入れる kanade だけを -O2 で作る(文の変換のデータの読み込みが、最適化なしでは約5秒かかる)。テストのターゲット(runEngineTests など)は、カバレッジの正確さの
# ため、変えない。CMAKE_BUILD_TYPE は変えない。PRIVATE のコンパイルの指定なので、このターゲットの
# コンパイルにだけ効く(リンクのオプションは、kanade をリンクする runEngineTests のリンクにも
# 伝わるので、足さない)。
target_compile_options(kanade PRIVATE -O2)
set_target_properties(kanade PROPERTIES PREFIX "")
install(TARGETS kanade DESTINATION "${FCITX_INSTALL_LIBDIR}/fcitx5")

configure_file(kanade-addon.conf.in kanade-addon.conf)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/kanade-addon.conf"
        RENAME kanade.conf
        DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon")

install(FILES "kanade.conf"
        DESTINATION "${FCITX_INSTALL_PKGDATADIR}/inputmethod")

# アドオンが実行時に読む辞書(Engine.cpp は、このインストール先の決まったパスから読む)。
install(FILES "${CMAKE_SOURCE_DIR}/data/SKK-JISYO.L"
        DESTINATION "${FCITX_INSTALL_PKGDATADIR}/kanade")

find_package(GTest REQUIRED)
add_executable(runFcitx5Tests test/CandidateNav_test.cpp CandidateNav.cpp test/CandidateNavSelect_test.cpp
                             test/CandidatePager_test.cpp ../src/CandidatePager.cpp)
target_link_libraries(runFcitx5Tests PRIVATE Fcitx5::Core GTest::GTest GTest::Main pthread)

# fcitx5 が、ビルドのフォルダの中でアドオンと入力メソッドを見つけるためのファイル
# (setupTestingEnvironment が、このフォルダを指す)。
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/addon")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/inputmethod")
configure_file(kanade-addon.conf.in
               "${CMAKE_CURRENT_BINARY_DIR}/addon/kanade.conf")
configure_file(kanade.conf
               "${CMAKE_CURRENT_BINARY_DIR}/inputmethod/kanade.conf"
               COPYONLY)

# fcitx5 のテスト用フロントエンドを通して、Engine を最初から最後まで確かめるテスト。
find_package(Fcitx5ModuleTestFrontend REQUIRED)
add_executable(runEngineTests test/Engine_test.cpp
                              ../src/MozcDataBin.cpp
                              ../src/BoundaryRules.cpp)
add_dependencies(runEngineTests kanade)
target_link_libraries(runEngineTests PRIVATE
                      Fcitx5::Core Fcitx5::Module::TestFrontend
                      GTest::GTest GTest::Main pthread)
target_compile_definitions(runEngineTests PRIVATE
                           FCITX5_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
                           KANADE_REPOSITORY_DICTIONARY="${CMAKE_SOURCE_DIR}/data/SKK-JISYO.L")
