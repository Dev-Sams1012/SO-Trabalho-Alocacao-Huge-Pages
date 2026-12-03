add_library(core STATIC
  src/gerenciador_memoria.c
  src/operacoes_blocos.c
  src/calculo_estatisticas.c
  src/desfragmentacao.c
)
target_link_libraries(core PUBLIC modelos_memoria arena PRIVATE alocadores)
