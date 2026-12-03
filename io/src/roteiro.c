#include "roteiro.h"

#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

LeituraRoteiro roteiro_ler_linha(LeitorRoteiro *leitor, FILE *entrada, TrechoTexto *linha)
{
    ssize_t n = getline(&leitor->buffer, &leitor->capacidade, entrada);
    if (n < 0)
        return feof(entrada) && !ferror(entrada) ? ROTEIRO_FIM : ROTEIRO_ERRO;

    *linha = (TrechoTexto){leitor->buffer, (size_t)n};
    if (leitor->numero_linha++ == 0 && linha->tamanho >= 3 &&
        memcmp(linha->dados, "\xEF\xBB\xBF", 3) == 0) {
        linha->dados += 3;
        linha->tamanho -= 3;
    }
    return ROTEIRO_LINHA;
}

void roteiro_limpar(LeitorRoteiro *leitor)
{
    free(leitor->buffer);
    *leitor = (LeitorRoteiro){0};
}
