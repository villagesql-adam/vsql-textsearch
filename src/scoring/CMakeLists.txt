# Scoring layer: BM25, length norms, posting cursors and top-k evaluation.
# Depends on nothing else in the project: it sees postings only through
# PostingCursor.

add_library(vts_scoring STATIC
  bm25.cc
  concat_cursor.cc
  memory_postings.cc
  top_k.cc
)

target_include_directories(vts_scoring PUBLIC ${PROJECT_SOURCE_DIR}/src)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(vts_scoring PRIVATE -Wall -Wextra -Wpedantic)
endif()
