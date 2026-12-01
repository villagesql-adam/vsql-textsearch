# Snowball stemmers (BSD-3-Clause, see COPYING and ../README.md).
file(GLOB SNOWBALL_STEMMERS ${CMAKE_CURRENT_SOURCE_DIR}/src_c/stem_UTF_8_*.c)

add_library(vts_snowball STATIC
  runtime/api.c
  runtime/utilities.c
  ${SNOWBALL_STEMMERS}
)

target_include_directories(vts_snowball PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/runtime
  ${CMAKE_CURRENT_SOURCE_DIR}/src_c
)

# Generated third-party code: keep its warnings out of our builds.
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(vts_snowball PRIVATE -w)
endif()
