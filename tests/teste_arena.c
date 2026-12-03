#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "arena_linux.h"
#include "gerenciador_memoria.h"

static void testar_dados(GerenciadorMemoria *memoria)
{
    ResultadoAlocacao alocacao = {0};
    assert(memoria_alloc(memoria, 101, FIT_FIRST, &alocacao) == MEM_SEM_ESPACO_CONTIGUO);
    assert(memoria_alloc(memoria, 4, FIT_FIRST, &alocacao) == MEM_OK);
    resultado_alocacao_limpar(&alocacao);
    assert(memoria_alloc(memoria, 4, FIT_FIRST, &alocacao) == MEM_OK);
    resultado_alocacao_limpar(&alocacao);

    const unsigned char a[] = {0xaa, 0xbb, 0xcc, 0xdd};
    const unsigned char b[] = {0x01, 0x23, 0x45, 0x67};
    unsigned char buffer[4];

    assert(memoria_escrever(memoria, 1, 0, a, sizeof a) == MEM_OK);
    assert(memoria_escrever(memoria, 2, 0, b, sizeof b) == MEM_OK);
    assert(memoria_ler(memoria, 1, 0, buffer, sizeof buffer) == MEM_OK);
    assert(memcmp(buffer, a, sizeof a) == 0);
    assert(memoria_ler(memoria, 2, 0, buffer, sizeof buffer) == MEM_OK);
    assert(memcmp(buffer, b, sizeof b) == 0);
    assert(memoria_ler(memoria, 1, 3, buffer, 1) == MEM_OK && buffer[0] == a[3]);
    assert(memoria_escrever(memoria, 2, 3, a, 1) == MEM_OK);
    assert(memoria_ler(memoria, 2, 3, buffer, 1) == MEM_OK && buffer[0] == a[0]);
    assert(memoria_ler(memoria, 1, 4, NULL, 0) == MEM_OK);
    assert(memoria_escrever(memoria, 1, 4, NULL, 0) == MEM_OK);
    assert(memoria_escrever(memoria, 1, 0, NULL, 1) == MEM_BUFFER_INVALIDO);
    assert(memoria_ler(memoria, 1, 0, NULL, 1) == MEM_BUFFER_INVALIDO);
    assert(memoria_escrever(memoria, 1, 3, b, 2) == MEM_INTERVALO_INVALIDO);
    assert(memoria_ler(memoria, 1, SIZE_MAX, buffer, 1) == MEM_INTERVALO_INVALIDO);
    assert(memoria_ler(memoria, 1, 1, buffer, SIZE_MAX) == MEM_INTERVALO_INVALIDO);
    assert(memoria_ler(memoria, 123, 0, buffer, 1) == MEM_ID_INVALIDO);
    assert(memoria_escrever(memoria, 0, 0, b, 1) == MEM_ID_INVALIDO);
    assert(memoria_free_id(memoria, 1) == MEM_OK);
    assert(memoria_ler(memoria, 1, 0, buffer, 1) == MEM_ID_INVALIDO);
    assert(memoria_escrever(memoria, 1, 0, b, 1) == MEM_ID_INVALIDO);
}

static void testar_evidencia(GerenciadorMemoria *memoria, InfoArena info)
{
    EvidenciaArena evidencia;
    ErroMemoria erro = memoria_inspecionar_arena(memoria, &evidencia);
    assert(erro == MEM_OK || erro == MEM_INSPECAO_INDISPONIVEL);
    if (erro != MEM_OK) {
        puts("VMA não observada em /proc/self/smaps");
        return;
    }

    bool huge = info.backend == ARENA_HUGETLB_2MB;
    if (evidencia.campos & SMAPS_VMFLAGS) {
        assert(evidencia.hugetlb == huge);
        if (!huge)
            assert(evidencia.sem_thp);
    }
    if (evidencia.campos & SMAPS_KERNEL_PAGE)
        assert(evidencia.pagina_kernel_kib == info.tamanho_pagina / 1024);
    if ((evidencia.campos & SMAPS_ANON_HUGE) && !huge)
        assert(evidencia.anon_huge_kib == 0);

    printf("smaps: campos observados=0x%x, ht=%d, nh=%d, KernelPageSize=%zu KiB, "
           "MMUPageSize=%zu KiB, AnonHugePages=%zu KiB, Private_Hugetlb=%zu KiB, "
           "Shared_Hugetlb=%zu KiB\n", evidencia.campos, evidencia.hugetlb,
           evidencia.sem_thp, evidencia.pagina_kernel_kib, evidencia.pagina_mmu_kib,
           evidencia.anon_huge_kib, evidencia.private_hugetlb_kib,
           evidencia.shared_hugetlb_kib);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    bool huge = strcmp(argv[1], "hugetlb") == 0;
    BackendArena backend = huge ? ARENA_HUGETLB_2MB : ARENA_NORMAL;
    GerenciadorMemoria *memoria = memoria_criar();
    assert(memoria);

    InfoArena info;
    EvidenciaArena evidencia;
    assert(memoria_info_arena(memoria, &info) == MEM_NAO_INICIALIZADA);
    assert(memoria_inspecionar_arena(memoria, &evidencia) == MEM_NAO_INICIALIZADA);
    assert(memoria_escrever(memoria, 1, 0, NULL, 0) == MEM_NAO_INICIALIZADA);

    DiagnosticoArena diagnostico;
    ErroMemoria erro = memoria_init_com_backend(memoria, 100, backend, &diagnostico);
    if (huge && erro == MEM_FALHA_ARENA && diagnostico.etapa == ARENA_ETAPA_MMAP &&
        (diagnostico.erro_sistema == ENOMEM || diagnostico.erro_sistema == EPERM ||
         diagnostico.erro_sistema == EACCES || diagnostico.erro_sistema == ENOSYS)) {
        assert(memoria_info_arena(memoria, &info) == MEM_NAO_INICIALIZADA);
        assert(memoria_estado(memoria).tamanho_total == 0);
        printf("HugeTLB 2 MiB indisponível: mmap errno=%d (%s)\n",
               diagnostico.erro_sistema, strerror(diagnostico.erro_sistema));
        memoria_destruir(memoria);
        return 77;
    }

    assert(erro == MEM_OK && diagnostico.etapa == ARENA_ETAPA_NENHUMA);
    assert(memoria_info_arena(memoria, &info) == MEM_OK);
    size_t pagina = huge ? 2u * 1024u * 1024u : (size_t)sysconf(_SC_PAGESIZE);
    assert(info.backend == backend && info.tamanho_pagina == pagina);
    assert(info.capacidade_logica == 100 && info.comprimento_mapeado == pagina);
    assert(memoria_stats(memoria).memoria_livre == 100);
    testar_dados(memoria);
    testar_evidencia(memoria, info);

    // Exercita o deslocamento real também quando há HugeTLB disponível.
    ResultadoDesfragmentacao defrag = {0};
    assert(memoria_defrag(memoria, DEFRAG_INIT, &defrag) == MEM_OK);
    assert(defrag.blocos_movidos == 1 && defrag.memoria_deslocada == 4);
    const unsigned char esperado[] = {0x01, 0x23, 0x45, 0xaa};
    unsigned char buffer[4];
    assert(memoria_ler(memoria, 2, 0, buffer, sizeof buffer) == MEM_OK);
    assert(memcmp(buffer, esperado, sizeof buffer) == 0);
    resultado_desfragmentacao_limpar(&defrag);

    if (!huge) {
        assert(memoria_init_com_backend(memoria, 100, (BackendArena)-1,
                                       &diagnostico) == MEM_BACKEND_INVALIDO);
        assert(memoria_init(memoria, 0) == MEM_TAMANHO_INVALIDO);
        assert(memoria_init(memoria, SIZE_MAX) == MEM_OVERFLOW);
        assert(memoria_ler(memoria, 2, 0, buffer, sizeof buffer) == MEM_OK);
        assert(memcmp(buffer, esperado, sizeof buffer) == 0);
        assert(memoria_init(memoria, pagina + 1) == MEM_OK);
        assert(memoria_info_arena(memoria, &info) == MEM_OK);
        assert(info.capacidade_logica == pagina + 1);
        assert(info.comprimento_mapeado == 2 * pagina);
        assert(memoria_estado(memoria).proximo_id == 1);
        assert(memoria_estado(memoria).ponteiro_next_fit == 0);
        assert(memoria_ler(memoria, 2, 0, buffer, 1) == MEM_ID_INVALIDO);
    }

    memoria_destruir(memoria);
    ArenaLinux arena = {0};
    assert(arena_abrir(1, backend, &arena, &diagnostico) == MEM_OK);
    assert(arena_fechar(&arena, &diagnostico) == MEM_OK);
    assert(arena.info.comprimento_mapeado == 0);
    assert(arena_fechar(&arena, &diagnostico) == MEM_OK);
    return EXIT_SUCCESS;
}
