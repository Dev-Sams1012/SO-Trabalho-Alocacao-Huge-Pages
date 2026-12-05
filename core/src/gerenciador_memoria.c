#include "memoria_interna.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "alocadores.h"
#include "arena_linux.h"

struct GerenciadorMemoria {
    VetorBlocos blocos;
    ArenaLinux arena;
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
        (void)arena_fechar(&memoria->arena, NULL);
        free(memoria->blocos.dados);
        free(memoria);
    }
}

ErroMemoria memoria_init(GerenciadorMemoria *memoria, size_t tamanho)
{
    return memoria_init_com_backend(memoria, tamanho, ARENA_NORMAL, NULL);
}

ErroMemoria memoria_init_com_backend(GerenciadorMemoria *memoria, size_t tamanho,
                                    BackendArena backend,
                                    DiagnosticoArena *diagnostico)
{
    ArenaLinux candidata = {0};
    ErroMemoria erro = arena_abrir(tamanho, backend, &candidata, diagnostico);
    if (erro != MEM_OK)
        return erro;

    VetorBlocos blocos = {0};
    erro = reservar_blocos(&blocos, 1);
    if (erro == MEM_OK)
        erro = arena_fechar(&memoria->arena, diagnostico);
    if (erro != MEM_OK) {
        free(blocos.dados);
        (void)arena_fechar(&candidata, NULL);
        return erro;
    }

    blocos.dados[0] = (BlocoMemoria){.tamanho = tamanho};
    blocos.comprimento = 1;
    free(memoria->blocos.dados);
    memoria->blocos = blocos;
    memoria->arena = candidata;
    memoria->proximo_id = 1;
    memoria->ponteiro_next_fit = 0;
    return MEM_OK;
}

ErroMemoria memoria_info_arena(const GerenciadorMemoria *memoria, InfoArena *info)
{
    if (memoria->arena.info.comprimento_mapeado == 0)
        return MEM_NAO_INICIALIZADA;

    *info = memoria->arena.info;
    return MEM_OK;
}

ErroMemoria memoria_inspecionar_arena(const GerenciadorMemoria *memoria,
                                     EvidenciaArena *evidencia)
{
    return arena_inspecionar(&memoria->arena, evidencia);
}

ErroMemoria memoria_alloc(GerenciadorMemoria *memoria, size_t tamanho,
                          FitAlg algoritmo, ResultadoAlocacao *resultado)
{
    if (memoria->arena.info.capacidade_logica == 0)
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

static const BlocoMemoria *buscar_bloco_id(const VetorBlocos *vetor, size_t id)
{
    if (id != 0) {
        for (size_t i = 0; i < vetor->comprimento; ++i) {
            if (vetor->dados[i].id == id)
                return &vetor->dados[i];
        }
    }
    return NULL;
}

ErroMemoria memoria_vista_dados(GerenciadorMemoria *memoria, size_t id,
                               unsigned char **dados, size_t *tamanho)
{
    if (memoria->arena.info.capacidade_logica == 0)
        return MEM_NAO_INICIALIZADA;

    const BlocoMemoria *bloco = buscar_bloco_id(&memoria->blocos, id);
    if (!bloco)
        return MEM_ID_INVALIDO;

    *dados = memoria->arena.base + bloco->inicio;
    *tamanho = bloco->tamanho;
    return MEM_OK;
}

static ErroMemoria intervalo_bloco(const GerenciadorMemoria *memoria, size_t id,
                                   size_t offset, size_t quantidade,
                                   size_t *inicio)
{
    if (memoria->arena.info.capacidade_logica == 0)
        return MEM_NAO_INICIALIZADA;

    const BlocoMemoria *bloco = buscar_bloco_id(&memoria->blocos, id);
    if (!bloco)
        return MEM_ID_INVALIDO;
    if (offset > bloco->tamanho || quantidade > bloco->tamanho - offset)
        return MEM_INTERVALO_INVALIDO;

    // Os blocos válidos cobrem somente a capacidade lógica. O limite acima
    // garante que a soma do início com o offset cabe nessa capacidade.
    *inicio = bloco->inicio + offset;
    return MEM_OK;
}

ErroMemoria memoria_ler(const GerenciadorMemoria *memoria, size_t id,
                       size_t offset, void *destino, size_t quantidade)
{
    size_t inicio;
    ErroMemoria erro = intervalo_bloco(memoria, id, offset, quantidade, &inicio);
    if (erro != MEM_OK || quantidade == 0)
        return erro;
    if (!destino)
        return MEM_BUFFER_INVALIDO;

    memcpy(destino, memoria->arena.base + inicio, quantidade);
    return MEM_OK;
}

ErroMemoria memoria_escrever(GerenciadorMemoria *memoria, size_t id,
                            size_t offset, const void *origem, size_t quantidade)
{
    size_t inicio;
    ErroMemoria erro = intervalo_bloco(memoria, id, offset, quantidade, &inicio);
    if (erro != MEM_OK || quantidade == 0)
        return erro;
    if (!origem)
        return MEM_BUFFER_INVALIDO;

    memcpy(memoria->arena.base + inicio, origem, quantidade);
    return MEM_OK;
}

ErroMemoria memoria_defrag(GerenciadorMemoria *memoria, OpcaoDefrag opcao,
                           ResultadoDesfragmentacao *resultado)
{
    EstadoMemoria estado = memoria_estado(memoria);
    if (estado.tamanho_total == 0)
        return MEM_NAO_INICIALIZADA;

    PlanoDesfragmentacao plano = {0};
    ErroMemoria erro = planejar_desfragmentacao(estado, opcao, &plano);
    if (erro != MEM_OK)
        return erro;

    aplicar_desfragmentacao(memoria->arena.base, estado, &plano);
    free(memoria->blocos.dados);
    memoria->blocos = plano.blocos;
    memoria->ponteiro_next_fit = 0;
    *resultado = plano.resultado;
    return MEM_OK;
}

void resultado_desfragmentacao_limpar(ResultadoDesfragmentacao *resultado)
{
    free(resultado->ids_movidos);
    *resultado = (ResultadoDesfragmentacao){0};
}

ErroMemoria memoria_free_id(GerenciadorMemoria *memoria, size_t id)
{
    if (memoria->arena.info.capacidade_logica == 0)
        return MEM_NAO_INICIALIZADA;

    const BlocoMemoria *bloco = buscar_bloco_id(&memoria->blocos, id);
    if (!bloco)
        return MEM_ID_INVALIDO;

    liberar_e_unir(&memoria->blocos, (size_t)(bloco - memoria->blocos.dados));
    return MEM_OK;
}

ErroMemoria memoria_free_addr(GerenciadorMemoria *memoria, size_t endereco)
{
    if (memoria->arena.info.capacidade_logica == 0)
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
        .tamanho_total = memoria->arena.info.capacidade_logica,
        .proximo_id = memoria->proximo_id,
        .ponteiro_next_fit = memoria->ponteiro_next_fit,
    };
}

EstatisticasMemoria memoria_stats(const GerenciadorMemoria *memoria)
{
    return calcular_estatisticas(memoria_estado(memoria));
}

struct MementoMemoria {
    EstadoMemoria estado; // o vetor de blocos pertence ao memento
    BackendArena backend;
};

MementoMemoria *memoria_salvar(const GerenciadorMemoria *memoria)
{
    MementoMemoria *memento = malloc(sizeof *memento);
    if (!memento)
        return NULL;

    EstadoMemoria estado = memoria_estado(memoria);
    BlocoMemoria *blocos = NULL;
    if (estado.quantidade_blocos > 0) {
        // A contagem veio de um vetor válido de BlocoMemoria.
        size_t bytes = estado.quantidade_blocos * sizeof *blocos;
        blocos = malloc(bytes);
        if (!blocos) {
            free(memento);
            return NULL;
        }
        memcpy(blocos, estado.blocos, bytes);
    }
    estado.blocos = blocos;
    *memento = (MementoMemoria){.estado = estado, .backend = memoria->arena.info.backend};
    return memento;
}

void memento_destruir(MementoMemoria *memento)
{
    if (memento) {
        free((void *)memento->estado.blocos);
        free(memento);
    }
}

EstadoMemoria memento_estado(const MementoMemoria *memento)
{
    return memento->estado;
}

ErroMemoria memoria_restaurar(GerenciadorMemoria *memoria, const MementoMemoria *memento,
                             DiagnosticoArena *diagnostico)
{
    EstadoMemoria estado = memento->estado;
    VetorBlocos blocos = {0};
    ErroMemoria erro = MEM_OK;
    if (estado.quantidade_blocos > 0) {
        erro = reservar_blocos(&blocos, estado.quantidade_blocos);
        if (erro != MEM_OK)
            return erro;
        memcpy(blocos.dados, estado.blocos, estado.quantidade_blocos * sizeof *blocos.dados);
        blocos.comprimento = estado.quantidade_blocos;
    }

    // Só um init desfeito muda a capacidade e exige trocar o mapeamento.
    if (estado.tamanho_total != memoria->arena.info.capacidade_logica) {
        ArenaLinux candidata = {0};
        if (estado.tamanho_total > 0)
            erro = arena_abrir(estado.tamanho_total, memento->backend, &candidata, diagnostico);
        if (erro == MEM_OK)
            erro = arena_fechar(&memoria->arena, diagnostico);
        if (erro != MEM_OK) {
            free(blocos.dados);
            (void)arena_fechar(&candidata, NULL);
            return erro;
        }
        memoria->arena = candidata;
    }

    free(memoria->blocos.dados);
    memoria->blocos = blocos;
    memoria->proximo_id = estado.proximo_id;
    memoria->ponteiro_next_fit = estado.ponteiro_next_fit;
    return MEM_OK;
}
