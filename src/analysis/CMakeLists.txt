# Analysis layer: tokenizers, token filters, stemmers and analyzers.
# Must not include the VillageSQL SDK: this target
# gets no SDK include path, so such an include fails to compile.

set(STOPWORD_DIR ${PROJECT_SOURCE_DIR}/third_party/stopwords)
file(GLOB STOPWORD_FILES CONFIGURE_DEPENDS ${STOPWORD_DIR}/*.stop)
set(STOPWORDS_DATA ${CMAKE_CURRENT_BINARY_DIR}/stopwords_data.cc)

add_custom_command(
  OUTPUT ${STOPWORDS_DATA}
  COMMAND ${CMAKE_COMMAND} -DSTOP_DIR=${STOPWORD_DIR} -DOUT=${STOPWORDS_DATA}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/gen_stopwords.cmake
  DEPENDS ${STOPWORD_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/gen_stopwords.cmake
  COMMENT "Embedding stopword lists"
)

add_library(vts_analysis STATIC
  analyzer.cc
  analyzer_spec.cc
  snowball_stemmer.cc
  stopwords.cc
  token_filter.cc
  tokenizer.cc
  unicode.cc
  utf8.cc
  ${STOPWORDS_DATA}
)

target_include_directories(vts_analysis PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(vts_analysis PRIVATE vts_snowball vts_porter)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(vts_analysis PRIVATE -Wall -Wextra -Wpedantic)
endif()
