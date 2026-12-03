add_library(alocadores STATIC src/alocadores.c)
target_include_directories(alocadores PUBLIC include)
target_link_libraries(alocadores PUBLIC modelos_memoria)
