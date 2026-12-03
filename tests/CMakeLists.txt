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
