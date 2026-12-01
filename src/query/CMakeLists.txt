# Query layer: ranked query terms and Boolean query parsing. Depends on the
# analysis layer only; no VillageSQL SDK.

add_library(vts_query STATIC
  query.cc
  reference.cc
  text_matcher.cc
)

target_include_directories(vts_query PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(vts_query PUBLIC vts_analysis)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(vts_query PRIVATE -Wall -Wextra -Wpedantic)
endif()
