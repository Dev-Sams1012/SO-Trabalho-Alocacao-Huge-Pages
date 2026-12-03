add_library(tui_visual STATIC src/visual.c)
target_include_directories(tui_visual PUBLIC include)
target_link_libraries(tui_visual PUBLIC sessao apresentacao_textual)

add_executable(simulador_tui src/main.c)
target_link_libraries(simulador_tui PRIVATE tui_visual)
target_compile_definitions(simulador_tui PRIVATE _POSIX_C_SOURCE=200809L)
