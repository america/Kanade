cmake_minimum_required(VERSION 3.16)
project(KanadeWindowsTSF LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# VC++ ランタイムを静的リンク(/MT)し、クリーンな Windows 11 でも単体で動くようにする
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(KANADE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

set(CORE_SOURCES
    "${KANADE_ROOT}/src/Dictionary.cpp"
    "${KANADE_ROOT}/src/ConversionEngine.cpp"
    "${KANADE_ROOT}/src/LearningStore.cpp"
    "${KANADE_ROOT}/src/RomajiConverter.cpp"
    "${KANADE_ROOT}/src/KeyDispatch.cpp"
    "${KANADE_ROOT}/src/CandidateBuilder.cpp"
    "${KANADE_ROOT}/src/Okurigana.cpp"
    "${KANADE_ROOT}/src/MozcData.cpp"
    "${KANADE_ROOT}/src/SentenceConverter.cpp"
    "${KANADE_ROOT}/src/BoundaryRules.cpp"
    "${KANADE_ROOT}/src/ConversionSession.cpp"
    "${KANADE_ROOT}/src/SegmentedConverter.cpp"
    "${KANADE_ROOT}/src/Composition.cpp"
    "${KANADE_ROOT}/src/Suggester.cpp"
    "${KANADE_ROOT}/src/CandidatePager.cpp"
    "${KANADE_ROOT}/src/KanadeSession.cpp"
)

if(EXISTS "${KANADE_ROOT}/src/Punctuation.cpp")
    list(APPEND CORE_SOURCES "${KANADE_ROOT}/src/Punctuation.cpp")
endif()

add_library(kanade_tsf SHARED
    ${CORE_SOURCES}
    KanadeEngineHost.cpp
    CandidateWindow.cpp
    KanadeTextService.cpp
    DllMain.cpp
    kanade.rc
    kanade_tsf.def
)

target_include_directories(kanade_tsf PRIVATE
    "${KANADE_ROOT}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_definitions(kanade_tsf PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(kanade_tsf PRIVATE /utf-8 /W3 /EHsc)
endif()

target_link_libraries(kanade_tsf PRIVATE
    ole32
    oleaut32
    advapi32
    user32
    gdi32
    uuid
)

add_executable(build_mozc_bin
    "${KANADE_ROOT}/src/build_mozc_bin.cpp"
    "${KANADE_ROOT}/src/MozcDataBin.cpp"
    "${KANADE_ROOT}/src/BoundaryRules.cpp"
)

target_include_directories(build_mozc_bin PRIVATE "${KANADE_ROOT}/include")
if(MSVC)
    target_compile_options(build_mozc_bin PRIVATE /utf-8 /EHsc)
endif()
