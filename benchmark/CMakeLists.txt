add_library(benchmark_metodo STATIC src/configuracao.c src/carga.c src/metricas.c)
target_include_directories(benchmark_metodo PUBLIC include)
target_compile_definitions(benchmark_metodo PUBLIC _POSIX_C_SOURCE=200809L)

add_executable(simulador_benchmark src/main.c src/experimento.c)
target_link_libraries(simulador_benchmark PRIVATE benchmark_metodo core)
