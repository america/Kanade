# Specify the test source files
set(TEST_SOURCES
  Dictionary_test.cpp
  ConversionEngine_test.cpp
  RomajiConverter_test.cpp
  RomajiTable_test.cpp
  LearningStore_test.cpp
  CandidateBuilder_test.cpp
  KeyDispatch_test.cpp
  Punctuation_test.cpp
  Okurigana_test.cpp
  OkuriganaConversion_test.cpp
  UserDictionary_test.cpp
  SentenceConverter_test.cpp
  MozcData_test.cpp
  DictionaryLookupSplit_test.cpp
  ConversionEngineSentence_test.cpp
  BoundaryRules_test.cpp
  SentenceAnalyze_test.cpp
  ConversionEngineUsesSentence_test.cpp
  MozcDataBoundary_test.cpp
  MozcDataBin_test.cpp
  ConversionSession_test.cpp
  SegmentedConverter_test.cpp
  SegmentedConverterPathChoice_test.cpp
  SegmentRealData_test.cpp
  KeyDispatchSegment_test.cpp
  RomajiAdvance_test.cpp
  Composition_test.cpp
  KeyDispatchSuggest_test.cpp
  SuggestQuery_test.cpp
  Suggester_test.cpp
  SuggesterRealData_test.cpp
  KeyDispatchSymbol_test.cpp
  RenameKanade_test.cpp
  AndroidBuild_test.cpp
  CandidatePager_test.cpp
  KanadeSession_test.cpp
  KanadeSessionSuggest_test.cpp
  AndroidApp_test.cpp
)

set(CMAKE_CXX_FLAGS "--coverage")

# Create the test executable
add_executable(runTests ${TEST_SOURCES})

# Add the sources to the executable
target_sources(runTests PRIVATE ../src/Dictionary.cpp ../src/ConversionEngine.cpp ../src/LearningStore.cpp ../src/RomajiConverter.cpp ../src/KeyDispatch.cpp ../src/CandidateBuilder.cpp ../src/Punctuation.cpp ../src/Okurigana.cpp ../src/MozcData.cpp ../src/MozcDataBin.cpp ../src/SentenceConverter.cpp ../src/BoundaryRules.cpp ../src/ConversionSession.cpp ../src/SegmentedConverter.cpp ../src/Composition.cpp ../src/Suggester.cpp ../src/CandidatePager.cpp ../src/KanadeSession.cpp)

# Find Gtest package
find_package(GTest REQUIRED)

# Link the test executable with GTest and pthread libraries
target_link_libraries(runTests GTest::GTest GTest::Main pthread)
