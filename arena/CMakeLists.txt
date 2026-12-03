add_library(arena STATIC src/arena_linux.c)
target_include_directories(arena PUBLIC include)
target_link_libraries(arena PRIVATE modelos_memoria)
target_compile_definitions(arena PRIVATE _GNU_SOURCE)
