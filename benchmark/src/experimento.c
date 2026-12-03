#include "experimento.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "gerenciador_memoria.h"

typedef struct {
    double arena_ms;
    double alocacao_ms;
    double toque_ms;
    double acessos_ms[QUANTOS_PADROES];
    ResultadoCarga leituras[QUANTOS_PADROES];
} Amostra;

typedef struct {
    BackendArena backend;
    bool habilitado;
    bool falhou;
    bool mapeado;
    bool verificado;
    InfoArena info;
    EvidenciaArena evidencia;
    Amostra *amostras;
    size_t quantidade;
    ResumoBenchmark tempos[QUANTOS_PADROES];
} MedicaoBackend;

static const char *nome_backend(BackendArena backend)
{
    return backend == ARENA_NORMAL ? "normal" : "HugeTLB";
}

static const char *const nomes_padroes[] = {"sequencial", "pseudoaleatório"};

static bool tempo_agora(struct timespec *agora)
{
    if (clock_gettime(CLOCK_MONOTONIC, agora) == 0)
        return true;
    perror("clock_gettime(CLOCK_MONOTONIC)");
    return false;
}

static bool tempo_decorrido(struct timespec inicio, double *milissegundos)
{
    struct timespec fim;
    if (!tempo_agora(&fim))
        return false;
    *milissegundos = tempo_ms(inicio, fim);
    return *milissegundos >= 0;
}

static void diagnosticar_mapeamento(BackendArena backend, ErroMemoria erro,
                                    DiagnosticoArena diagnostico)
{
    static const char *const etapas[] = {
        [ARENA_ETAPA_NENHUMA] = "preparação",
        [ARENA_ETAPA_SYSCONF] = "sysconf",
        [ARENA_ETAPA_MMAP] = "mmap",
        [ARENA_ETAPA_MADVISE] = "madvise",
        [ARENA_ETAPA_MUNMAP] = "munmap",
    };
    int codigo = diagnostico.erro_sistema;
    bool huge_indisponivel = backend == ARENA_HUGETLB_2MB &&
        diagnostico.etapa == ARENA_ETAPA_MMAP &&
        (codigo == ENOMEM || codigo == EPERM || codigo == EACCES || codigo == ENOSYS);

    if (huge_indisponivel)
        fputs("HugeTLB indisponível: ", stderr);
    fprintf(stderr, "backend %s, %s: erro do gerenciador %d",
            nome_backend(backend), etapas[diagnostico.etapa], (int)erro);
    if (codigo != 0)
        fprintf(stderr, " (errno=%d: %s)", codigo, strerror(codigo));
    fputc('\n', stderr);
}

static bool verificar_mapeamento(const MedicaoBackend *m, size_t passo, size_t bytes)
{
    const EvidenciaArena *e = &m->evidencia;
    bool huge = m->backend == ARENA_HUGETLB_2MB;
    size_t pagina = huge ? 2 * MIB : passo;
    unsigned exigidos = SMAPS_VMFLAGS | SMAPS_KERNEL_PAGE;
    if (!huge)
        exigidos |= SMAPS_ANON_HUGE;

    if (m->info.backend != m->backend || m->info.capacidade_logica != bytes ||
        m->info.comprimento_mapeado != bytes || m->info.tamanho_pagina != pagina ||
        (e->campos & exigidos) != exigidos || e->hugetlb != huge ||
        e->pagina_kernel_kib != pagina / 1024)
        return false;

    if (!huge)
        return e->sem_thp && e->anon_huge_kib == 0;
    return true;
}

static bool medir_acessos(const ConfiguracaoBenchmark *cfg, const CargaBenchmark *carga,
                          const unsigned char *dados, Amostra *amostra)
{
    for (size_t p = 0; p < QUANTOS_PADROES; ++p) {
        if (!cfg->padroes[p])
            continue;

        // Uma passada não cronometrada no mesmo padrão e na mesma arena.
        ResultadoCarga aquecimento = carga_ler(dados, carga->ordens[p], carga->posicoes, 1);
        if (!carga_validar(aquecimento, carga->posicoes,
                           carga->checksum_esperado / cfg->passadas)) {
            fputs("Checksum ou número de acessos divergente no aquecimento.\n", stderr);
            return false;
        }

        struct timespec inicio;
        if (!tempo_agora(&inicio))
            return false;
        amostra->leituras[p] = carga_ler(dados, carga->ordens[p], carga->posicoes, cfg->passadas);
        if (!tempo_decorrido(inicio, &amostra->acessos_ms[p]) || amostra->acessos_ms[p] <= 0) {
            fputs("Amostra sem tempo válido. Aumente --passes.\n", stderr);
            return false;
        }

        if (!carga_validar(amostra->leituras[p], carga->acessos, carga->checksum_esperado)) {
            fputs("Checksum ou número de acessos divergente na amostra.\n", stderr);
            return false;
        }
    }
    return true;
}

static bool executar_amostra(const ConfiguracaoBenchmark *cfg, const CargaBenchmark *carga,
                             MedicaoBackend *m, GerenciadorMemoria *memoria, Amostra *amostra)
{
    struct timespec inicio;
    DiagnosticoArena diagnostico = {0};
    if (!tempo_agora(&inicio))
        return false;
    ErroMemoria erro = memoria_init_com_backend(memoria, cfg->bytes, m->backend, &diagnostico);
    if (erro != MEM_OK) {
        diagnosticar_mapeamento(m->backend, erro, diagnostico);
        return false;
    }
    if (!tempo_decorrido(inicio, &amostra->arena_ms))
        return false;

    ResultadoAlocacao resultado = {0};
    if (!tempo_agora(&inicio))
        return false;
    erro = memoria_alloc(memoria, cfg->bytes, FIT_FIRST, &resultado);
    bool tempo_valido = tempo_decorrido(inicio, &amostra->alocacao_ms);
    size_t id = resultado.id;
    bool primeiro_bloco = resultado.inicio == 0 && resultado.tamanho == cfg->bytes;
    resultado_alocacao_limpar(&resultado);

    unsigned char *dados;
    size_t tamanho;
    if (!tempo_valido || erro != MEM_OK || !primeiro_bloco ||
        memoria_vista_dados(memoria, id, &dados, &tamanho) != MEM_OK || tamanho != cfg->bytes) {
        fputs("Não foi possível obter o bloco First Fit da arena.\n", stderr);
        return false;
    }

    if (!tempo_agora(&inicio))
        return false;
    carga_primeiro_toque(dados, carga);
    if (!tempo_decorrido(inicio, &amostra->toque_ms))
        return false;

    m->mapeado = memoria_info_arena(memoria, &m->info) == MEM_OK;
    m->verificado = m->mapeado &&
        memoria_inspecionar_arena(memoria, &m->evidencia) == MEM_OK &&
        verificar_mapeamento(m, carga->passo, cfg->bytes);
    if (!m->verificado) {
        fprintf(stderr, "Mapeamento de %s não verificável em /proc/self/smaps.\n",
                nome_backend(m->backend));
        return false;
    }

    return medir_acessos(cfg, carga, dados, amostra);
}

static void medir_backend(const ConfiguracaoBenchmark *cfg, const CargaBenchmark *carga,
                          MedicaoBackend *m)
{
    if (!m->habilitado || m->falhou)
        return;
    GerenciadorMemoria *memoria = memoria_criar();
    if (!memoria) {
        fputs("Sem recursos para criar o gerenciador.\n", stderr);
        m->falhou = true;
        return;
    }

    Amostra amostra = {0};
    if (executar_amostra(cfg, carga, m, memoria, &amostra))
        m->amostras[m->quantidade++] = amostra;
    else
        m->falhou = true;

    memoria_destruir(memoria);
}

static void imprimir_mapeamento(const MedicaoBackend *m)
{
    if (!m->mapeado) {
        puts("  Mapeamento: sem confirmação");
        return;
    }
    printf("  Capacidade lógica=%zu bytes, mapeado=%zu bytes, página do backend=%zu bytes\n",
           m->info.capacidade_logica, m->info.comprimento_mapeado, m->info.tamanho_pagina);
    if (m->verificado)
        printf("  Backend efetivamente obtido: %s\n", nome_backend(m->info.backend));
    const EvidenciaArena *e = &m->evidencia;
    printf("  VMA em smaps: %s (última arena inspecionada)\n",
           m->verificado ? "verificada" : "evidência insuficiente ou divergente");
    if (e->campos & SMAPS_VMFLAGS)
        printf("    VmFlags: ht=%d, nh=%d\n", e->hugetlb, e->sem_thp);
    else
        puts("    VmFlags: indisponível");

    const struct { unsigned flag; const char *nome; size_t kib; } campos[] = {
        {SMAPS_KERNEL_PAGE, "KernelPageSize", e->pagina_kernel_kib},
        {SMAPS_MMU_PAGE, "MMUPageSize", e->pagina_mmu_kib},
        {SMAPS_ANON_HUGE, "AnonHugePages", e->anon_huge_kib},
        {SMAPS_PRIVATE_HUGETLB, "Private_Hugetlb", e->private_hugetlb_kib},
        {SMAPS_SHARED_HUGETLB, "Shared_Hugetlb", e->shared_hugetlb_kib},
    };
    for (size_t i = 0; i < sizeof campos / sizeof campos[0]; ++i) {
        if (e->campos & campos[i].flag)
            printf("    %s: %zu KiB\n", campos[i].nome, campos[i].kib);
        else
            printf("    %s: indisponível\n", campos[i].nome);
    }
}

static bool relatar_backend(const ConfiguracaoBenchmark *cfg, const CargaBenchmark *carga,
                           MedicaoBackend *m, double *tempos)
{
    printf("\nBackend solicitado: %s | amostras válidas: %zu/%zu\n",
           nome_backend(m->backend), m->quantidade, cfg->repeticoes);
    imprimir_mapeamento(m);
    for (size_t i = 0; i < m->quantidade; ++i) {
        const Amostra *a = &m->amostras[i];
        printf("  #%zu | init=%.6f ms | alloc=%.6f ms | primeiro toque=%.6f ms\n",
               i + 1, a->arena_ms, a->alocacao_ms, a->toque_ms);
    }
    if (m->quantidade == 0)
        return false;

    for (size_t p = 0; p < QUANTOS_PADROES; ++p) {
        if (!cfg->padroes[p])
            continue;

        printf("  Acesso %s (ms):", nomes_padroes[p]);
        for (size_t i = 0; i < m->quantidade; ++i) {
            tempos[i] = m->amostras[i].acessos_ms[p];
            printf(" %.6f", tempos[i]);
        }
        putchar('\n');
        ResumoBenchmark *r = &m->tempos[p];
        if (!resumir_tempos(tempos, m->quantidade, r))
            return false;
        printf("    Mediana: %.6f ms | mín: %.6f ms | máx: %.6f ms | %.2f ns/acesso\n",
               r->mediana, r->minimo, r->maximo, r->mediana * 1000000.0 / carga->acessos);
        printf("    Checksum: %" PRIu64 " (esperado e conferido em todas as amostras)\n",
               m->amostras[0].leituras[p].checksum);
    }
    return m->quantidade == cfg->repeticoes && !m->falhou;
}

static bool relatar_comparacao(const ConfiguracaoBenchmark *cfg, const CargaBenchmark *carga,
                               const MedicaoBackend m[2])
{
    double speedups[QUANTOS_PADROES], ganhos[QUANTOS_PADROES];
    for (size_t p = 0; p < QUANTOS_PADROES; ++p) {
        if (!cfg->padroes[p])
            continue;

        for (size_t i = 0; i < cfg->repeticoes; ++i) {
            ResultadoCarga normal = m[0].amostras[i].leituras[p];
            if (!carga_validar(normal, carga->acessos, carga->checksum_esperado) ||
                !carga_validar(m[1].amostras[i].leituras[p], normal.acessos, normal.checksum))
                return false;
        }
        if (!comparar_tempos(m[0].tempos[p].mediana, m[1].tempos[p].mediana,
                             &speedups[p], &ganhos[p]))
            return false;
    }

    puts("\nComparação verificada (medianas de acesso aquecido; checksums iguais)");
    for (size_t p = 0; p < QUANTOS_PADROES; ++p) {
        if (cfg->padroes[p]) {
            printf("  %s | Tempo normal: %.6f ms | Tempo HugeTLB: %.6f ms | "
                   "Speedup: %.4fx | Ganho: %+.2f%%\n", nomes_padroes[p],
                   m[0].tempos[p].mediana, m[1].tempos[p].mediana, speedups[p], ganhos[p]);
        }
    }
    return true;
}

int executar_benchmark(const ConfiguracaoBenchmark *cfg)
{
    long pagina = sysconf(_SC_PAGESIZE);
    if (pagina <= 0 || (uintmax_t)pagina > SIZE_MAX) {
        fputs("Não foi possível determinar a página-base.\n", stderr);
        return BENCH_INCOMPLETO;
    }

    size_t passo = (size_t)pagina;
    size_t acessos;
    if (cfg->bytes % passo != 0 || !contar_acessos(cfg->bytes / passo, cfg->passadas, &acessos) ||
        cfg->repeticoes > SIZE_MAX / sizeof(Amostra)) {
        fputs("Configuração inválida: alinhamento ou limite de acessos/amostras.\n", stderr);
        return BENCH_CONFIG_INVALIDA;
    }

    int codigo = BENCH_INCOMPLETO;
    CargaBenchmark carga = {0};
    MedicaoBackend m[2] = {
        {.backend = ARENA_NORMAL, .habilitado = cfg->modo != SOMENTE_HUGE},
        {.backend = ARENA_HUGETLB_2MB, .habilitado = cfg->modo != SOMENTE_NORMAL},
    };
    double *tempos = malloc(cfg->repeticoes * sizeof *tempos);
    for (size_t i = 0; i < 2; ++i) {
        if (m[i].habilitado)
            m[i].amostras = malloc(cfg->repeticoes * sizeof *m[i].amostras);
    }
    if (!tempos || (m[0].habilitado && !m[0].amostras) || (m[1].habilitado && !m[1].amostras) ||
        !carga_preparar(&carga, cfg, passo)) {
        fputs("Não foi possível preparar os vetores do benchmark.\n", stderr);
        goto limpar;
    }

    puts("=== Benchmark de alocação de memória ===");
    struct utsname sistema;
    if (uname(&sistema) == 0)
        printf("Linux %s (%s) | afinidade de CPU: herdada\n", sistema.release, sistema.machine);
    printf("Arena: %zu bytes | página-base/passo: %zu bytes | posições: %zu\n",
           cfg->bytes, passo, carga.posicoes);
    printf("Repetições: %zu | passadas: %zu | acessos por amostra: %zu | semente: %" PRIu64 "\n",
           cfg->repeticoes, cfg->passadas, acessos, cfg->semente);

    for (size_t i = 0; i < cfg->repeticoes; ++i) {
        size_t primeiro = i % 2;
        medir_backend(cfg, &carga, &m[primeiro]);
        medir_backend(cfg, &carga, &m[1 - primeiro]);
        if ((!m[0].habilitado || m[0].falhou) && (!m[1].habilitado || m[1].falhou))
            break;
    }

    bool completo = true;
    for (size_t i = 0; i < 2; ++i) {
        if (m[i].habilitado && !relatar_backend(cfg, &carga, &m[i], tempos))
            completo = false;
    }
    if (cfg->modo == COMPARAR) {
        if (!completo || !relatar_comparacao(cfg, &carga, m)) {
            puts("\nComparação incompleta: faltam medições verificadas e equivalentes dos dois backends.");
            completo = false;
        }
    } else if (!completo) {
        puts("\nExecução individual incompleta.");
    }
    if (completo)
        codigo = BENCH_OK;

limpar:
    carga_limpar(&carga);
    free(tempos);
    free(m[0].amostras);
    free(m[1].amostras);
    return codigo;
}
