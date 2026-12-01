# Index layer: document records, segments, the memtable, DML and
# visibility rules. Sees durable storage only through Storage and
# transactions only through TrxOracle, so it builds and tests without the
# server.

add_library(vts_index STATIC
  blob_record_log.cc
  doc_record.cc
  manifest.cc
  record_log.cc
  segment.cc
  storage.cc
  text_index.cc
)

target_include_directories(vts_index PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(vts_index PUBLIC vts_analysis vts_query vts_scoring)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(vts_index PRIVATE -Wall -Wextra -Wpedantic)
endif()
