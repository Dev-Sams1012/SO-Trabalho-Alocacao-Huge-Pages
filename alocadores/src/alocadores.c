#include "alocadores.h"

#include <stdint.h>
#include <stdlib.h>

typedef void (*Estrategia)(EstadoMemoria, size_t, ResultadoBusca *);

static void escolher(ResultadoBusca *busca, size_t indice)
{
    busca->encontrado = true;
    busca->escolhido = indice;
}

static bool examinar(EstadoMemoria estado, size_t i, size_t tamanho,
                     ResultadoBusca *busca)
{
    if (estado.blocos[i].esta_alocado)
        return false;

    busca->examinados[busca->quantidade_examinados++] = i;
    return estado.blocos[i].tamanho >= tamanho;
}

static void first_fit(EstadoMemoria estado, size_t tamanho, ResultadoBusca *busca)
{
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        if (examinar(estado, i, tamanho, busca)) {
            escolher(busca, i);
            return;
        }
    }
}

static void buscar_extremo(EstadoMemoria estado, size_t tamanho,
                           ResultadoBusca *busca, bool menor)
{
    size_t melhor_tamanho = 0;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        if (!examinar(estado, i, tamanho, busca))
            continue;

        size_t candidato = estado.blocos[i].tamanho;
        if (!busca->encontrado ||
            (menor ? candidato < melhor_tamanho : candidato > melhor_tamanho)) {
            escolher(busca, i);
            melhor_tamanho = candidato;
        }
    }
}

static void best_fit(EstadoMemoria estado, size_t tamanho, ResultadoBusca *busca)
{
    buscar_extremo(estado, tamanho, busca, true);
}

static void worst_fit(EstadoMemoria estado, size_t tamanho, ResultadoBusca *busca)
{
    buscar_extremo(estado, tamanho, busca, false);
}

static void next_fit(EstadoMemoria estado, size_t tamanho, ResultadoBusca *busca)
{
    size_t n = estado.quantidade_blocos;
    size_t i = 0;

    // O fim é exclusivo. O buraco que contém o cursor é examinado inteiro.
    while (i < n) {
        const BlocoMemoria *bloco = &estado.blocos[i];
        if (!bloco->esta_alocado &&
            bloco->inicio + bloco->tamanho > estado.ponteiro_next_fit)
            break;
        ++i;
    }

    if (i == n)
        i = 0;

    for (size_t visitados = 0; visitados < n; ++visitados) {
        if (examinar(estado, i, tamanho, busca)) {
            escolher(busca, i);
            return;
        }
        if (++i == n)
            i = 0;
    }
}

ErroMemoria buscar_buraco(EstadoMemoria estado, size_t tamanho, FitAlg algoritmo,
                         ResultadoBusca *resultado)
{
    static const Estrategia estrategias[] = {
        [FIT_FIRST] = first_fit,
        [FIT_BEST] = best_fit,
        [FIT_WORST] = worst_fit,
        [FIT_NEXT] = next_fit,
    };
    if ((unsigned)algoritmo >= sizeof estrategias / sizeof estrategias[0])
        return MEM_ESTRATEGIA_INVALIDA;

    ResultadoBusca busca = {0};
    size_t buracos = 0;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        if (!estado.blocos[i].esta_alocado)
            ++buracos;
    }

    if (buracos > SIZE_MAX / sizeof *busca.examinados)
        return MEM_OVERFLOW;
    if (buracos > 0) {
        busca.examinados = malloc(buracos * sizeof *busca.examinados);
        if (!busca.examinados)
            return MEM_SEM_RECURSOS;
    }

    estrategias[algoritmo](estado, tamanho, &busca);
    *resultado = busca;
    return MEM_OK;
}
