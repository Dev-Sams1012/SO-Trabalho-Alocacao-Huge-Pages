add_library(io STATIC src/interpretador.c src/roteiro.c)
target_include_directories(io PUBLIC include)
target_link_libraries(io PUBLIC modelos_memoria)
target_compile_definitions(io PRIVATE _POSIX_C_SOURCE=200809L)
