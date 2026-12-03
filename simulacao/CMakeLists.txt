add_library(simulacao STATIC src/executor_comandos.c)
target_include_directories(simulacao PUBLIC include)
target_link_libraries(simulacao PUBLIC core io)

add_library(apresentacao_textual STATIC src/formatacao.c)
target_link_libraries(apresentacao_textual PUBLIC simulacao)
target_include_directories(apresentacao_textual PUBLIC include)

add_library(sessao STATIC src/sessao.c)
target_link_libraries(sessao PUBLIC simulacao)
target_include_directories(sessao PUBLIC include)
