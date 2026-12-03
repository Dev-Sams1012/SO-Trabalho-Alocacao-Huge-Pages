#include "formatacao.h"

#include <string.h>

enum { LIMITE_MAPA = 256, BLOCOS_POR_PAGINA = 32 };

static void imprimir_token(FILE *saida, TrechoTexto token)
{
    for (size_t i = 0; i < token.tamanho; ++i) {
        if (token.dados[i] == '\0')
            fputs("\\0", saida);
        else
            fputc((unsigned char)token.dados[i], saida);
    }
}

void imprimir_erro_sintaxe(FILE *saida, DiagnosticoSintaxe erro)
{
    fputs("Erro: ", saida);
    switch (erro.codigo) {
    case SINTAXE_COMANDO_DESCONHECIDO:
        fputs("comando desconhecido: '", saida);
        imprimir_token(saida, erro.token);
        fputs("'\n", saida);
        break;
    case SINTAXE_ARIDADE:
        fprintf(saida, "uso: %s\n", erro.campo);
        break;
    case SINTAXE_NUMERO_INVALIDO:
        fprintf(saida, "%s inválido: '", erro.campo);
        imprimir_token(saida, erro.token);
        fprintf(saida, "' (use um inteiro %s)\n",
                erro.positivo ? "positivo" : "não negativo");
        break;
    case SINTAXE_NUMERO_GRANDE:
        fprintf(saida, "%s muito grande: '", erro.campo);
        imprimir_token(saida, erro.token);
        fputs("'\n", saida);
        break;
    case SINTAXE_ZERO:
        fprintf(saida, "%s deve ser maior que zero\n", erro.campo);
        break;
    case SINTAXE_ALGORITMO:
        fputs("algoritmo desconhecido: '", saida);
        imprimir_token(saida, erro.token);
        fputs("' (use first, best, worst ou next)\n", saida);
        break;
    case SINTAXE_OPCAO:
        fputs("opção de defrag desconhecida: '", saida);
        imprimir_token(saida, erro.token);
        fputs("' (use init, end ou opt)\n", saida);
        break;
    case SINTAXE_OK:
    case SINTAXE_IGNORADA:
        break;
    }
}

static const char *nome_backend(BackendArena backend)
{
    return backend == ARENA_HUGETLB_2MB ? "HugeTLB 2 MiB" : "normal";
}

static void erro_arena(FILE *saida, const ResultadoExecucao *resultado)
{
    const char *etapa;
    switch (resultado->diagnostico_arena.etapa) {
    case ARENA_ETAPA_SYSCONF: etapa = "sysconf"; break;
    case ARENA_ETAPA_MMAP: etapa = "mmap"; break;
    case ARENA_ETAPA_MADVISE: etapa = "madvise(MADV_NOHUGEPAGE)"; break;
    case ARENA_ETAPA_MUNMAP: etapa = "munmap"; break;
    default: etapa = "operação Linux"; break;
    }
    int codigo = resultado->diagnostico_arena.erro_sistema;
    fprintf(saida, "backend %s: %s falhou (errno=%d: %s)\n",
            nome_backend(resultado->backend_solicitado), etapa, codigo, strerror(codigo));
}

static void erro_execucao(FILE *saida, const ResultadoExecucao *resultado)
{
    Comando comando = resultado->comando;
    fputs("Erro: ", saida);
    switch (resultado->erro) {
    case MEM_NAO_INICIALIZADA:
        if (comando.tipo == COMANDO_FREE_ID || comando.tipo == COMANDO_FREE_ADDR)
            fputs("memória não inicializada (use init)\n", saida);
        else if (comando.tipo == COMANDO_ARENA)
            fprintf(saida, "Memória não inicializada. Backend selecionado: %s.\n",
                    nome_backend(resultado->backend_solicitado));
        else
            fputs("Memória não inicializada. Use init primeiro.\n", saida);
        break;
    case MEM_TAMANHO_INVALIDO:
        fprintf(saida, "O tamanho da %s deve ser maior que zero.\n",
                comando.tipo == COMANDO_INIT ? "memória" : "alocação");
        break;
    case MEM_SEM_ESPACO_CONTIGUO:
        fprintf(saida, "sem espaço contíguo para %zu bytes (livre total: %zu, maior buraco: %zu)\n",
                comando.dados.alocacao.tamanho, resultado->espaco_insuficiente.memoria_livre,
                resultado->espaco_insuficiente.maior_buraco);
        break;
    case MEM_ID_INVALIDO:
        fprintf(saida, "id %zu inexistente\n", comando.dados.id);
        break;
    case MEM_ENDERECO_INVALIDO:
        fprintf(saida, "endereço %zu não é o início de um bloco alocado\n",
                comando.dados.endereco);
        break;
    case MEM_ESTRATEGIA_INVALIDA: fputs("Algoritmo de alocação indisponível.\n", saida); break;
    case MEM_SEM_RECURSOS: fputs("sem recursos para executar o comando\n", saida); break;
    case MEM_OVERFLOW: fputs("limite numérico excedido\n", saida); break;
    case MEM_BACKEND_INVALIDO: fputs("backend desconhecido\n", saida); break;
    case MEM_FALHA_ARENA: erro_arena(saida, resultado); break;
    case MEM_INTERVALO_INVALIDO: fputs("intervalo inválido\n", saida); break;
    case MEM_BUFFER_INVALIDO: fputs("buffer inválido\n", saida); break;
    case MEM_INSPECAO_INDISPONIVEL: fputs("inspeção indisponível\n", saida); break;
    case MEM_OPCAO_INVALIDA: fputs("Opção desconhecida.\n", saida); break;
    case MEM_ESTADO_INVALIDO: fputs("estado de memória inválido\n", saida); break;
    case MEM_OK: break;
    }
}

static void imprimir_stats(FILE *saida, size_t total, EstatisticasMemoria stats)
{
    fprintf(saida, "== Estatísticas ==\n"
            "Tamanho total: %zu bytes\n"
            "Ocupado: %zu bytes | Livre: %zu bytes\n"
            "Buracos (fragmentação externa): %zu\n"
            "Maior buraco livre: %zu bytes\n"
            "Uso efetivo: %.2f%%\n",
            total, stats.memoria_ocupada, stats.memoria_livre,
            stats.quantidade_buracos, stats.maior_buraco, stats.percentual_uso);
}

static void imprimir_blocos(FILE *saida, EstadoMemoria estado, size_t primeiro)
{
    if (primeiro >= estado.quantidade_blocos) {
        fputs("Nenhum bloco a partir desse índice.\n", saida);
        return;
    }

    size_t quantidade = estado.quantidade_blocos - primeiro;
    if (quantidade > BLOCOS_POR_PAGINA)
        quantidade = BLOCOS_POR_PAGINA;

    for (size_t i = primeiro; i < primeiro + quantidade; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        if (bloco.esta_alocado)
            fprintf(saida, "[%zu] [id=%zu] @%zu +%zuB\n", i, bloco.id,
                    bloco.inicio, bloco.tamanho);
        else
            fprintf(saida, "[%zu] [livre] @%zu +%zuB\n", i, bloco.inicio, bloco.tamanho);
    }

    size_t proximo = primeiro + quantidade;
    if (proximo < estado.quantidade_blocos)
        fprintf(saida, "Mais blocos: blocos %zu\n", proximo);
}

static void imprimir_mapa_pequeno(FILE *saida, EstadoMemoria estado)
{
    static const char simbolos[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    char fisico[LIMITE_MAPA + 1], ids[LIMITE_MAPA + 1], borda[LIMITE_MAPA + 3];
    size_t tamanho = estado.tamanho_total;
    memset(fisico, '.', tamanho);
    memset(ids, '.', tamanho);
    memset(borda, '-', tamanho + 2);
    fisico[tamanho] = ids[tamanho] = borda[tamanho + 2] = '\0';

    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        if (bloco.esta_alocado) {
            memset(fisico + bloco.inicio, '#', bloco.tamanho);
            char simbolo = bloco.id < sizeof simbolos - 1 ? simbolos[bloco.id] : '?';
            memset(ids + bloco.inicio, simbolo, bloco.tamanho);
        }
    }

    fprintf(saida, "%s\n[%s]\n[%s]\n%s\nBlocos ativos: ", borda, fisico, ids, borda);
    bool primeiro = true;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        if (bloco.esta_alocado) {
            fprintf(saida, "%s[id=%zu] @%zu +%zuB (usado=%zuB)",
                    primeiro ? "" : " | ", bloco.id, bloco.inicio, bloco.tamanho, bloco.tamanho);
            primeiro = false;
        }
    }
    if (primeiro)
        fputs("Nenhum", saida);
    fputc('\n', saida);
}

static void imprimir_mapa(FILE *saida, EstadoMemoria estado, EstatisticasMemoria stats)
{
    if (estado.tamanho_total == 0) {
        fputs("Memória não inicializada.\n\n", saida);
        return;
    }

    fprintf(saida, "Mapa de Memória (%zu bytes)\n", estado.tamanho_total);
    if (estado.tamanho_total <= LIMITE_MAPA) {
        imprimir_mapa_pequeno(saida, estado);
    } else {
        fprintf(saida, "Mapa resumido (%zu blocos)\n", estado.quantidade_blocos);
        imprimir_blocos(saida, estado, 0);
    }
    imprimir_stats(saida, estado.tamanho_total, stats);
    fputc('\n', saida);
}

static void imprimir_arena(FILE *saida, InfoArena info, EvidenciaArena evidencia,
                           ErroMemoria erro_inspecao)
{
    fprintf(saida, "Backend: %s\nCapacidade lógica: %zu bytes\n"
            "Comprimento mapeado: %zu bytes\nGranularidade do backend: %zu bytes\n",
            nome_backend(info.backend), info.capacidade_logica,
            info.comprimento_mapeado, info.tamanho_pagina);
    if (erro_inspecao != MEM_OK) {
        fputs("Evidência em smaps indisponível.\n", saida);
        return;
    }

    fputs("Evidência em /proc/self/smaps (campos observados):\n", saida);
    if (evidencia.campos & SMAPS_VMFLAGS)
        fprintf(saida, "  VmFlags: ht=%d, nh=%d\n", evidencia.hugetlb, evidencia.sem_thp);
    const struct { unsigned flag; const char *nome; size_t valor; } campos[] = {
        {SMAPS_KERNEL_PAGE, "KernelPageSize", evidencia.pagina_kernel_kib},
        {SMAPS_MMU_PAGE, "MMUPageSize", evidencia.pagina_mmu_kib},
        {SMAPS_ANON_HUGE, "AnonHugePages", evidencia.anon_huge_kib},
        {SMAPS_PRIVATE_HUGETLB, "Private_Hugetlb", evidencia.private_hugetlb_kib},
        {SMAPS_SHARED_HUGETLB, "Shared_Hugetlb", evidencia.shared_hugetlb_kib},
    };
    for (size_t i = 0; i < sizeof campos / sizeof campos[0]; ++i) {
        if (evidencia.campos & campos[i].flag)
            fprintf(saida, "  %s: %zu KiB\n", campos[i].nome, campos[i].valor);
    }
}

void imprimir_resultado(FILE *saida, const ResultadoExecucao *resultado)
{
    if (resultado->erro != MEM_OK) {
        erro_execucao(saida, resultado);
        return;
    }

    static const char *fits[] = {
        [FIT_FIRST] = "first fit", [FIT_BEST] = "best fit",
        [FIT_WORST] = "worst fit", [FIT_NEXT] = "next fit"
    };
    static const char *opcoes[] = {
        [DEFRAG_INIT] = "init", [DEFRAG_END] = "end", [DEFRAG_OPT] = "opt"
    };
    Comando comando = resultado->comando;
    switch (comando.tipo) {
    case COMANDO_INIT:
        fprintf(saida, "memória inicializada com %zu bytes\n", comando.dados.tamanho);
        break;
    case COMANDO_ALLOC: {
        const ResultadoAlocacao *a = &resultado->detalhes.alocacao;
        fprintf(saida, "bloco %zu alocado em %zu (%zu bytes, %s)\n",
                a->id, a->inicio, a->tamanho, fits[comando.dados.alocacao.algoritmo]);
        break;
    }
    case COMANDO_FREE_ID:
    case COMANDO_FREE_ADDR: {
        BlocoMemoria b = resultado->detalhes.liberacao;
        fprintf(saida, "bloco %zu liberado (endereço %zu, %zu bytes)\n",
                b.id, b.inicio, b.tamanho);
        break;
    }
    case COMANDO_DEFRAG:
        fprintf(saida, "desfragmentação %s concluída: %zu blocos movidos, %zu bytes deslocados\n",
                opcoes[comando.dados.opcao], resultado->detalhes.desfragmentacao.blocos_movidos,
                resultado->detalhes.desfragmentacao.memoria_deslocada);
        break;
    case COMANDO_SHOW:
        imprimir_mapa(saida, resultado->detalhes.consulta.estado,
                      resultado->detalhes.consulta.estatisticas);
        break;
    case COMANDO_STATS:
        imprimir_stats(saida, resultado->detalhes.consulta.estado.tamanho_total,
                       resultado->detalhes.consulta.estatisticas);
        break;
    case COMANDO_ARENA:
        imprimir_arena(saida, resultado->detalhes.arena.info,
                       resultado->detalhes.arena.evidencia,
                       resultado->detalhes.arena.erro_inspecao);
        break;
    case COMANDO_BLOCOS:
        imprimir_blocos(saida, resultado->detalhes.consulta.estado, comando.dados.primeiro_bloco);
        break;
    }
}
