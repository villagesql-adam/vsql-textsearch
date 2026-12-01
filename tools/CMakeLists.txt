# Tools built on the libraries, without the server.

add_executable(vts_beir_eval beir_eval.cc)
target_link_libraries(vts_beir_eval PRIVATE vts_index)
