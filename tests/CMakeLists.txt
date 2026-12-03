add_executable(teste_memoria teste_memoria.c)
target_link_libraries(teste_memoria PRIVATE core alocadores)
foreach(caso IN ITEMS init alocacao fits nextfit liberacao)
  add_test(NAME memoria_${caso} COMMAND teste_memoria ${caso})
endforeach()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_executable(teste_recursos teste_recursos.c)
  target_link_libraries(teste_recursos PRIVATE core)
  target_compile_definitions(teste_recursos PRIVATE _GNU_SOURCE)
  target_link_options(teste_recursos PRIVATE
    -Wl,--wrap=malloc -Wl,--wrap=realloc
    -Wl,--wrap=mmap -Wl,--wrap=madvise -Wl,--wrap=munmap
  )
  add_test(NAME memoria_falha_de_recursos COMMAND teste_recursos)
endif()

add_executable(teste_arena teste_arena.c)
target_link_libraries(teste_arena PRIVATE core)
add_test(NAME arena_normal COMMAND teste_arena normal)
add_test(NAME arena_hugetlb_real COMMAND teste_arena hugetlb)
set_tests_properties(arena_hugetlb_real PROPERTIES SKIP_RETURN_CODE 77)

add_executable(teste_defrag teste_defrag.c)
target_include_directories(teste_defrag PRIVATE ../core/src)
target_link_libraries(teste_defrag PRIVATE core)
add_test(NAME memoria_defrag COMMAND teste_defrag)

add_executable(teste_comandos teste_comandos.c)
target_link_libraries(teste_comandos PRIVATE simulacao)
add_test(NAME comandos_parser COMMAND teste_comandos parser)
add_test(NAME comandos_executor COMMAND teste_comandos executor)

foreach(caso IN ITEMS entrada lote formato arquivo backend)
  add_test(NAME cli_${caso}
    COMMAND ${CMAKE_COMMAND}
      -DCLI=$<TARGET_FILE:simulador_cli>
      -DROTEIROS=${PROJECT_SOURCE_DIR}/scripts
      -DTRABALHO=${CMAKE_CURRENT_BINARY_DIR}
      -DCASO=${caso}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/verificar_cli.cmake
  )
endforeach()

add_executable(teste_benchmark teste_benchmark.c)
target_link_libraries(teste_benchmark PRIVATE benchmark_metodo core)
foreach(caso IN ITEMS configuracao carga metricas)
  add_test(NAME benchmark_${caso} COMMAND teste_benchmark ${caso})
endforeach()

foreach(caso IN ITEMS normal comparacao hugetlb_real)
  add_test(NAME benchmark_${caso} COMMAND ${CMAKE_COMMAND}
    -DBENCH=$<TARGET_FILE:simulador_benchmark>
    -DCASO=${caso}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/verificar_benchmark.cmake)
endforeach()
set_tests_properties(benchmark_hugetlb_real PROPERTIES
  SKIP_REGULAR_EXPRESSION "Comparação real pulada por HugeTLB indisponível")

add_executable(teste_sessao teste_sessao.c)
target_link_libraries(teste_sessao PRIVATE sessao)
add_test(NAME sessao_replay
  COMMAND teste_sessao normal ${PROJECT_SOURCE_DIR}/scripts/apresentacao.cmd)
add_test(NAME sessao_hugetlb_real
  COMMAND teste_sessao huge ${PROJECT_SOURCE_DIR}/scripts/apresentacao.cmd)
set_tests_properties(sessao_hugetlb_real PROPERTIES SKIP_RETURN_CODE 77)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_executable(teste_replay_falha teste_replay_falha.c)
  target_link_libraries(teste_replay_falha PRIVATE sessao)
  target_compile_definitions(teste_replay_falha PRIVATE _GNU_SOURCE)
  target_link_options(teste_replay_falha PRIVATE -Wl,--wrap=mmap -Wl,--wrap=munmap)
  add_test(NAME sessao_replay_falha
    COMMAND teste_replay_falha ${PROJECT_SOURCE_DIR}/scripts/apresentacao.cmd)
endif()

if(BUILD_TUI)
  add_executable(teste_visual teste_visual.c)
  target_link_libraries(teste_visual PRIVATE tui_visual)
  add_test(NAME tui_renderizacao
    COMMAND teste_visual ${PROJECT_SOURCE_DIR}/scripts/apresentacao.cmd)

  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME tui_pseudoterminal
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/verificar_tui.py
              $<TARGET_FILE:simulador_tui> ${PROJECT_SOURCE_DIR}/scripts/apresentacao.cmd)
    set_tests_properties(tui_pseudoterminal PROPERTIES TIMEOUT 25 SKIP_RETURN_CODE 77)
    add_test(NAME tui_backend_huge
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/verificar_tui.py
              $<TARGET_FILE:simulador_tui> ${PROJECT_SOURCE_DIR}/scripts/apresentacao.cmd huge)
    set_tests_properties(tui_backend_huge PROPERTIES TIMEOUT 15 SKIP_RETURN_CODE 77)
  endif()
endif()
