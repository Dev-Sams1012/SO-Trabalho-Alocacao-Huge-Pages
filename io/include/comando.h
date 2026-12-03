#ifndef COMANDO_H
#define COMANDO_H

#include "modelos_memoria.h"

typedef enum {
    COMANDO_INIT,
    COMANDO_ALLOC,
    COMANDO_FREE_ID,
    COMANDO_FREE_ADDR,
    COMANDO_DEFRAG,
    COMANDO_SHOW,
    COMANDO_STATS,
    COMANDO_ARENA,
    COMANDO_BLOCOS
} TipoComando;

typedef struct {
    TipoComando tipo;
    union {
        size_t tamanho;
        struct { size_t tamanho; FitAlg algoritmo; } alocacao;
        size_t id;
        size_t endereco;
        OpcaoDefrag opcao;
        size_t primeiro_bloco;
    } dados;
} Comando;

#endif
