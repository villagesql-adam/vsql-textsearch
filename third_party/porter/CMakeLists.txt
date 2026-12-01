# Martin Porter's reference C stemmer (see third_party/README.md).

add_library(vts_porter STATIC vts_porter.c)
target_include_directories(vts_porter PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(vts_porter PRIVATE -w)
endif()
