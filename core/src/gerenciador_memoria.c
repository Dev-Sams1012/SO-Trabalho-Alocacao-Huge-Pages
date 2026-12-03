#include "memoria_interna.h"

#include <stdint.h>
#include <stdlib.h>

#include "alocadores.h"

struct GerenciadorMemoria {
    VetorBlocos blocos;
    size_t tamanho_total;
    size_t proximo_id;
    size_t ponteiro_next_fit;
};

GerenciadorMemoria *memoria_criar(void)
{
    GerenciadorMemoria *memoria = malloc(sizeof *memoria);
    if (memoria)
        *memoria = (GerenciadorMemoria){.proximo_id = 1};
    return memoria;
}

void memoria_destruir(GerenciadorMemoria *memoria)
{
    if (memoria) {
        free(memoria->blocos.dados);
        free(memoria);
    }
}

ErroMemoria memoria_init(GerenciadorMemoria *memoria, size_t tamanho)
{
    if (tamanho == 0)
        return MEM_TAMANHO_INVALIDO;

    ErroMemoria erro = reservar_blocos(&memoria->blocos, 1);
    if (erro != MEM_OK)
        return erro;

    memoria->blocos.dados[0] = (BlocoMemoria){.tamanho = tamanho};
    memoria->blocos.comprimento = 1;
    memoria->tamanho_total = tamanho;
    memoria->proximo_id = 1;
    memoria->ponteiro_next_fit = 0;
    return MEM_OK;
}

ErroMemoria memoria_alloc(GerenciadorMemoria *memoria, size_t tamanho,
                          FitAlg algoritmo, ResultadoAlocacao *resultado)
{
    if (memoria->tamanho_total == 0)
        return MEM_NAO_INICIALIZADA;
    if (tamanho == 0)
        return MEM_TAMANHO_INVALIDO;

    ResultadoBusca busca = {0};
    ErroMemoria erro = buscar_buraco(memoria_estado(memoria), tamanho,
                                    algoritmo, &busca);
    if (erro != MEM_OK)
        return erro;

    if (!busca.encontrado) {
        free(busca.examinados);
        return MEM_SEM_ESPACO_CONTIGUO;
    }
    if (memoria->proximo_id == SIZE_MAX) {
        free(busca.examinados);
        return MEM_OVERFLOW;
    }

    VetorBlocos *vetor = &memoria->blocos;
    size_t indice = busca.escolhido;
    size_t inicio = vetor->dados[indice].inicio;

    // Aumentar a capacidade pode invalidar os endereços dos elementos.
    if (vetor->dados[indice].tamanho > tamanho) {
        // comprimento é limitado por SIZE_MAX / sizeof(BlocoMemoria).
        erro = reservar_blocos(vetor, vetor->comprimento + 1);
        if (erro != MEM_OK) {
            free(busca.examinados);
            return erro;
        }
    }

    // Reutiliza o vetor do resultado da busca para guardar offsets estáveis.
    for (size_t i = 0; i < busca.quantidade_examinados; ++i)
        busca.examinados[i] = vetor->dados[busca.examinados[i]].inicio;

    dividir_buraco(vetor, indice, tamanho);
    vetor->dados[indice].id = memoria->proximo_id++;
    vetor->dados[indice].esta_alocado = true;
    memoria->ponteiro_next_fit = inicio + tamanho;

    *resultado = (ResultadoAlocacao){
        .id = vetor->dados[indice].id,
        .inicio = inicio,
        .tamanho = tamanho,
        .buraco_escolhido = inicio,
        .buracos_examinados = busca.examinados,
        .quantidade_examinados = busca.quantidade_examinados,
    };
    return MEM_OK;
}

void resultado_alocacao_limpar(ResultadoAlocacao *resultado)
{
    free(resultado->buracos_examinados);
    *resultado = (ResultadoAlocacao){0};
}

ErroMemoria memoria_free_id(GerenciadorMemoria *memoria, size_t id)
{
    if (memoria->tamanho_total == 0)
        return MEM_NAO_INICIALIZADA;

    for (size_t i = 0; i < memoria->blocos.comprimento; ++i) {
        const BlocoMemoria *bloco = &memoria->blocos.dados[i];
        if (bloco->esta_alocado && bloco->id == id) {
            liberar_e_unir(&memoria->blocos, i);
            return MEM_OK;
        }
    }
    return MEM_ID_INVALIDO;
}

ErroMemoria memoria_free_addr(GerenciadorMemoria *memoria, size_t endereco)
{
    if (memoria->tamanho_total == 0)
        return MEM_NAO_INICIALIZADA;

    for (size_t i = 0; i < memoria->blocos.comprimento; ++i) {
        const BlocoMemoria *bloco = &memoria->blocos.dados[i];
        if (bloco->esta_alocado && bloco->inicio == endereco) {
            liberar_e_unir(&memoria->blocos, i);
            return MEM_OK;
        }
    }
    return MEM_ENDERECO_INVALIDO;
}

EstadoMemoria memoria_estado(const GerenciadorMemoria *memoria)
{
    return (EstadoMemoria){
        .blocos = memoria->blocos.dados,
        .quantidade_blocos = memoria->blocos.comprimento,
        .tamanho_total = memoria->tamanho_total,
        .proximo_id = memoria->proximo_id,
        .ponteiro_next_fit = memoria->ponteiro_next_fit,
    };
}

EstatisticasMemoria memoria_stats(const GerenciadorMemoria *memoria)
{
    return calcular_estatisticas(memoria_estado(memoria));
}
