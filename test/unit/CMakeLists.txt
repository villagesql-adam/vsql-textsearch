# Unit tests: no server, no SDK. Uses an installed GoogleTest if there is
# one, otherwise fetches a pinned release.
find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
    GIT_SHALLOW TRUE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()

add_executable(vts_analysis_tests
  analyzer_spec_test.cc
  analyzer_test.cc
  filter_test.cc
  snowball_test.cc
  stopwords_test.cc
  tokenizer_test.cc
  unicode_test.cc
  utf8_test.cc
)

target_link_libraries(vts_analysis_tests PRIVATE vts_analysis GTest::gtest_main)
target_compile_definitions(vts_analysis_tests PRIVATE
  VTS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

add_executable(vts_query_tests
  query_test.cc
  reference_test.cc
  text_matcher_test.cc
)
target_link_libraries(vts_query_tests PRIVATE vts_query GTest::gtest_main)

add_executable(vts_scoring_tests
  bm25_test.cc
  concat_cursor_test.cc
  memory_postings_test.cc
  top_k_test.cc
)
target_link_libraries(vts_scoring_tests PRIVATE vts_scoring GTest::gtest_main)

add_executable(vts_index_tests
  doc_record_test.cc
  record_log_test.cc
  segment_test.cc
  storage_test.cc
  text_index_random_test.cc
  text_index_test.cc
)
target_link_libraries(vts_index_tests PRIVATE vts_index GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(vts_analysis_tests)
gtest_discover_tests(vts_query_tests)
gtest_discover_tests(vts_scoring_tests)
gtest_discover_tests(vts_index_tests)
