#ifndef ROTEIRO_H
#define ROTEIRO_H

#include <stdio.h>

#include "interpretador.h"

typedef struct {
    char *buffer;
    size_t capacidade;
    size_t numero_linha;
} LeitorRoteiro;

typedef enum { ROTEIRO_LINHA, ROTEIRO_FIM, ROTEIRO_ERRO } LeituraRoteiro;

// Inicialize leitor com {0}. A linha é emprestada até a próxima leitura ou
// limpeza do leitor. O fluxo de entrada continua pertencendo ao chamador.
LeituraRoteiro roteiro_ler_linha(LeitorRoteiro *leitor, FILE *entrada, TrechoTexto *linha);
void roteiro_limpar(LeitorRoteiro *leitor);

#endif
