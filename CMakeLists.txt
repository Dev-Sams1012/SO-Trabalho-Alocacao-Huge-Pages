cmake_minimum_required(VERSION 3.20)
project(alocacao_huge_pages LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Contratos de dados partilhados pelo gerenciador e pelas estratégias.
add_library(modelos_memoria INTERFACE)
target_include_directories(modelos_memoria INTERFACE core/include)

add_subdirectory(arena)
add_subdirectory(alocadores)
add_subdirectory(core)

add_subdirectory(io)
add_subdirectory(simulacao)
add_subdirectory(cli)

add_subdirectory(benchmark)

option(BUILD_TUI "Compila a interface visual de terminal" ON)
if(BUILD_TUI)
  add_subdirectory(app)
endif()

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
