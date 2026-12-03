#include "memoria_interna.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

ErroMemoria reservar_blocos(VetorBlocos *vetor, size_t necessario)
{
    if (necessario <= vetor->capacidade)
        return MEM_OK;

    size_t limite = SIZE_MAX / sizeof *vetor->dados;
    if (necessario > limite)
        return MEM_OVERFLOW;

    size_t capacidade = vetor->capacidade <= limite / 2
                         ? vetor->capacidade * 2 : limite;
    if (capacidade < necessario)
        capacidade = necessario;

    BlocoMemoria *dados = realloc(vetor->dados, capacidade * sizeof *dados);
    if (!dados)
        return MEM_SEM_RECURSOS;

    vetor->dados = dados;
    vetor->capacidade = capacidade;
    return MEM_OK;
}

void dividir_buraco(VetorBlocos *vetor, size_t indice, size_t tamanho)
{
    BlocoMemoria *blocos = vetor->dados;
    BlocoMemoria buraco = blocos[indice];

    if (buraco.tamanho > tamanho) {
        size_t seguintes = vetor->comprimento - indice - 1;
        if (seguintes > 0)
            memmove(&blocos[indice + 2], &blocos[indice + 1],
                    seguintes * sizeof *blocos);

        blocos[indice + 1] = (BlocoMemoria){
            .inicio = buraco.inicio + tamanho,
            .tamanho = buraco.tamanho - tamanho,
        };
        ++vetor->comprimento;
    }

    blocos[indice].tamanho = tamanho;
}

static void remover_bloco(VetorBlocos *vetor, size_t indice)
{
    size_t seguintes = vetor->comprimento - indice - 1;
    if (seguintes > 0)
        memmove(&vetor->dados[indice], &vetor->dados[indice + 1],
                seguintes * sizeof *vetor->dados);
    --vetor->comprimento;
}

void liberar_e_unir(VetorBlocos *vetor, size_t indice)
{
    BlocoMemoria *blocos = vetor->dados;
    blocos[indice].id = 0;
    blocos[indice].esta_alocado = false;

    // Primeiro a direita. A eventual fusão à esquerda absorve o bloco atual.
    if (indice + 1 < vetor->comprimento && !blocos[indice + 1].esta_alocado) {
        blocos[indice].tamanho += blocos[indice + 1].tamanho;
        remover_bloco(vetor, indice + 1);
    }

    if (indice > 0 && !blocos[indice - 1].esta_alocado) {
        blocos[indice - 1].tamanho += blocos[indice].tamanho;
        remover_bloco(vetor, indice);
    }
}
