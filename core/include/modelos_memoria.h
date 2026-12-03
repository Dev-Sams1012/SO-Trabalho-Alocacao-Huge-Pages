#ifndef MODELOS_MEMORIA_H
#define MODELOS_MEMORIA_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    size_t id;
    size_t inicio;
    size_t tamanho;
    bool esta_alocado;
} BlocoMemoria;

typedef struct {
    const BlocoMemoria *blocos;
    size_t quantidade_blocos;
    size_t tamanho_total;
    size_t proximo_id;
    size_t ponteiro_next_fit;
} EstadoMemoria;

typedef enum {
    FIT_FIRST, FIT_BEST, FIT_WORST, FIT_NEXT
} FitAlg;

typedef enum {
    DEFRAG_INIT, DEFRAG_END, DEFRAG_OPT
} OpcaoDefrag;

typedef enum {
    MEM_OK,
    MEM_NAO_INICIALIZADA,
    MEM_TAMANHO_INVALIDO,
    MEM_SEM_ESPACO_CONTIGUO,
    MEM_ID_INVALIDO,
    MEM_ENDERECO_INVALIDO,
    MEM_ESTRATEGIA_INVALIDA,
    MEM_SEM_RECURSOS,
    MEM_OVERFLOW,
    MEM_BACKEND_INVALIDO,
    MEM_FALHA_ARENA,
    MEM_INTERVALO_INVALIDO,
    MEM_BUFFER_INVALIDO,
    MEM_INSPECAO_INDISPONIVEL,
    MEM_OPCAO_INVALIDA,
    MEM_ESTADO_INVALIDO
} ErroMemoria;

#endif
