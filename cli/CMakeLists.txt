add_executable(simulador_cli src/main.c src/formatacao.c)
target_include_directories(simulador_cli PRIVATE include)
target_link_libraries(simulador_cli PRIVATE core io simulacao)
