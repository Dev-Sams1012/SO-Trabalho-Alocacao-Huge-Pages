#include "memoria_interna.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static ErroMemoria contar_blocos(EstadoMemoria estado, size_t *ocupada,
                                 size_t *alocados)
{
    size_t fim = 0;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        const BlocoMemoria *bloco = &estado.blocos[i];
        if (bloco->inicio != fim || bloco->tamanho == 0 ||
            bloco->tamanho > estado.tamanho_total - fim ||
            bloco->esta_alocado != (bloco->id != 0))
            return MEM_ESTADO_INVALIDO;

        fim += bloco->tamanho;
        if (bloco->esta_alocado) {
            *ocupada += bloco->tamanho;
            ++*alocados;
        }
    }
    return fim == estado.tamanho_total ? MEM_OK : MEM_ESTADO_INVALIDO;
}

static ErroMemoria escolher_divisao(const BlocoMemoria *alocados, size_t n,
                                    size_t livre, size_t ocupada, size_t *k)
{
    if (n == 0) {
        *k = 0;
        return MEM_OK;
    }
    if (n >= SIZE_MAX / sizeof(size_t))
        return MEM_OVERFLOW;

    size_t *custo_prefixo = malloc((n + 1) * sizeof *custo_prefixo);
    if (!custo_prefixo)
        return MEM_SEM_RECURSOS;

    size_t destino = 0;
    custo_prefixo[0] = 0;
    for (size_t i = 0; i < n; ++i) {
        custo_prefixo[i + 1] = custo_prefixo[i];
        if (destino != alocados[i].inicio)
            custo_prefixo[i + 1] += alocados[i].tamanho;
        destino += alocados[i].tamanho;
    }

    // Acumula o custo do sufixo ao percorrer k do maior para o menor.
    // Um empate mantém o k maior já encontrado.
    size_t custo_sufixo = 0;
    size_t melhor = custo_prefixo[n];
    *k = n;
    destino = ocupada + livre;
    for (size_t i = n; i > 0; --i) {
        const BlocoMemoria *bloco = &alocados[i - 1];
        destino -= bloco->tamanho;
        if (destino != bloco->inicio)
            custo_sufixo += bloco->tamanho;
        size_t custo = custo_prefixo[i - 1] + custo_sufixo;
        if (custo < melhor) {
            melhor = custo;
            *k = i - 1;
        }
    }

    free(custo_prefixo);
    return MEM_OK;
}

static ErroMemoria montar_layout(PlanoDesfragmentacao *plano, size_t livre,
                                 size_t total)
{
    BlocoMemoria *blocos = plano->blocos.dados;
    size_t n = plano->alocados;
    size_t k = plano->divisao;
    size_t destino = 0;
    if (livre > 0) {
        if (n > k)
            memmove(&blocos[k + 1], &blocos[k], (n - k) * sizeof *blocos);
        blocos[k] = (BlocoMemoria){.tamanho = livre};
    }

    ResultadoDesfragmentacao *resultado = &plano->resultado;
    plano->blocos.comprimento = n + (livre > 0);
    for (size_t i = 0; i < plano->blocos.comprimento; ++i) {
        BlocoMemoria *bloco = &blocos[i];
        if (bloco->tamanho > total - destino)
            return MEM_ESTADO_INVALIDO;

        if (bloco->esta_alocado && bloco->inicio != destino) {
            // O prefixo só pode ir para a esquerda, o sufixo para a direita.
            if ((i < k && destino > bloco->inicio) ||
                (i >= k && destino < bloco->inicio))
                return MEM_ESTADO_INVALIDO;
            if (!resultado->ids_movidos) {
                // n cabe em um vetor de BlocoMemoria, logo n IDs também cabem.
                resultado->ids_movidos = malloc(n * sizeof *resultado->ids_movidos);
                if (!resultado->ids_movidos)
                    return MEM_SEM_RECURSOS;
            }
            resultado->ids_movidos[resultado->blocos_movidos++] = bloco->id;
            resultado->memoria_deslocada += bloco->tamanho;
        }
        bloco->inicio = destino;
        destino += bloco->tamanho;
    }
    return destino == total ? MEM_OK : MEM_ESTADO_INVALIDO;
}

ErroMemoria planejar_desfragmentacao(EstadoMemoria estado, OpcaoDefrag opcao,
                                     PlanoDesfragmentacao *plano)
{
    if (opcao != DEFRAG_INIT && opcao != DEFRAG_END && opcao != DEFRAG_OPT)
        return MEM_OPCAO_INVALIDA;

    size_t ocupada = 0;
    PlanoDesfragmentacao candidato = {0};
    ErroMemoria erro = contar_blocos(estado, &ocupada, &candidato.alocados);
    if (erro != MEM_OK)
        return erro;

    size_t livre = estado.tamanho_total - ocupada;
    erro = reservar_blocos(&candidato.blocos, candidato.alocados + (livre > 0));
    if (erro != MEM_OK)
        return erro;

    size_t n = 0;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        if (estado.blocos[i].esta_alocado)
            candidato.blocos.dados[n++] = estado.blocos[i];
    }

    if (opcao == DEFRAG_END)
        candidato.divisao = n;
    else if (opcao == DEFRAG_OPT)
        erro = escolher_divisao(candidato.blocos.dados, n, livre, ocupada,
                                &candidato.divisao);

    if (erro == MEM_OK)
        erro = montar_layout(&candidato, livre, estado.tamanho_total);
    if (erro != MEM_OK) {
        free(candidato.blocos.dados);
        resultado_desfragmentacao_limpar(&candidato.resultado);
        return erro;
    }

    *plano = candidato;
    return MEM_OK;
}

static void mover(unsigned char *base, BlocoMemoria origem, BlocoMemoria destino)
{
    if (origem.inicio != destino.inicio)
        memmove(base + destino.inicio, base + origem.inicio, origem.tamanho);
}

void aplicar_desfragmentacao(unsigned char *base, EstadoMemoria estado,
                              const PlanoDesfragmentacao *plano)
{
    const BlocoMemoria *destinos = plano->blocos.dados;
    size_t k = plano->divisao;

    // Ordem crescente para os blocos que se deslocam à esquerda.
    size_t j = 0;
    for (size_t i = 0; i < estado.quantidade_blocos && j < k; ++i) {
        if (estado.blocos[i].esta_alocado)
            mover(base, estado.blocos[i], destinos[j++]);
    }

    // Ordem decrescente para os blocos que se deslocam à direita.
    size_t destino = plano->blocos.comprimento;
    j = plano->alocados;
    for (size_t i = estado.quantidade_blocos; i > 0 && j > k; --i) {
        if (estado.blocos[i - 1].esta_alocado) {
            mover(base, estado.blocos[i - 1], destinos[--destino]);
            --j;
        }
    }
}
