# Extension layer: the only code that sees the VillageSQL SDK. Registers the
# DOC(n) type with its column store (src/storage), bm25_distance and the bm25
# index type, and adapts the index layer to VEF storage pages and
# transactions.

add_library(vsql_textsearch SHARED
  bm25_index.cc
  extension.cc
  page_storage.cc
  ${PROJECT_SOURCE_DIR}/src/storage/data_page.cc
  ${PROJECT_SOURCE_DIR}/src/storage/root_page.cc
  ${PROJECT_SOURCE_DIR}/src/storage/storage.cc
)

target_include_directories(vsql_textsearch PRIVATE
  ${PROJECT_SOURCE_DIR}/src
  ${VillageSQLExtensionFramework_INCLUDE_DIR}
)
target_link_libraries(vsql_textsearch PRIVATE vts_index)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  # The dev SDK's zero-argument function wrapper (detail/func_builder.h)
  # sets variables it never reads, which -Wall reports on GCC; the shared
  # extension CI builds with -Werror and treats only include/ as a system
  # path.
  target_compile_options(vsql_textsearch PRIVATE -Wall -Wextra
                         -Wno-unused-but-set-variable
                         -Wno-unused-but-set-parameter)
endif()
