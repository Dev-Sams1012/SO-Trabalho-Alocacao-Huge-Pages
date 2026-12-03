#include "arena_linux.h"

#include <errno.h>
#include <inttypes.h>
#include <linux/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static ErroMemoria falha(DiagnosticoArena *diagnostico, EtapaArena etapa,
                         int erro_sistema)
{
    if (diagnostico)
        *diagnostico = (DiagnosticoArena){etapa, erro_sistema};
    return MEM_FALHA_ARENA;
}

ErroMemoria arena_abrir(size_t capacidade_logica, BackendArena backend,
                       ArenaLinux *arena, DiagnosticoArena *diagnostico)
{
    if (diagnostico)
        *diagnostico = (DiagnosticoArena){0};
    if (capacidade_logica == 0)
        return MEM_TAMANHO_INVALIDO;

    size_t pagina;
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    switch (backend) {
    case ARENA_NORMAL: {
        errno = 0;
        long valor = sysconf(_SC_PAGESIZE);
        if (valor <= 0 || (uintmax_t)valor > SIZE_MAX)
            return falha(diagnostico, ARENA_ETAPA_SYSCONF,
                         errno ? errno : EINVAL);
        pagina = (size_t)valor;
        break;
    }
    case ARENA_HUGETLB_2MB:
        pagina = 2u * 1024u * 1024u;
        flags |= MAP_HUGETLB | MAP_HUGE_2MB;
        break;
    default:
        return MEM_BACKEND_INVALIDO;
    }

    size_t resto = capacidade_logica % pagina;
    size_t complemento = resto ? pagina - resto : 0;
    if (capacidade_logica > SIZE_MAX - complemento)
        return MEM_OVERFLOW;

    size_t comprimento = capacidade_logica + complemento;
    void *base = mmap(NULL, comprimento, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (base == MAP_FAILED)
        return falha(diagnostico, ARENA_ETAPA_MMAP, errno);

    if (backend == ARENA_NORMAL && madvise(base, comprimento, MADV_NOHUGEPAGE) != 0) {
        int erro = errno;
        (void)munmap(base, comprimento);
        return falha(diagnostico, ARENA_ETAPA_MADVISE, erro);
    }

    *arena = (ArenaLinux){
        .base = base,
        .info = {backend, capacidade_logica, comprimento, pagina},
    };
    return MEM_OK;
}

ErroMemoria arena_fechar(ArenaLinux *arena, DiagnosticoArena *diagnostico)
{
    if (arena->info.comprimento_mapeado > 0 &&
        munmap(arena->base, arena->info.comprimento_mapeado) != 0)
        return falha(diagnostico, ARENA_ETAPA_MUNMAP, errno);

    *arena = (ArenaLinux){0};
    return MEM_OK;
}

static void ler_campo(char *linha, EvidenciaArena *evidencia)
{
    if (strncmp(linha, "VmFlags:", 8) == 0) {
        evidencia->campos |= SMAPS_VMFLAGS;
        char *contexto = NULL;
        for (char *flag = strtok_r(linha + 8, " \t\n", &contexto);
             flag; flag = strtok_r(NULL, " \t\n", &contexto)) {
            if (strcmp(flag, "ht") == 0)
                evidencia->hugetlb = true;
            if (strcmp(flag, "nh") == 0)
                evidencia->sem_thp = true;
        }
    } else if (sscanf(linha, "KernelPageSize: %zu kB", &evidencia->pagina_kernel_kib) == 1) {
        evidencia->campos |= SMAPS_KERNEL_PAGE;
    } else if (sscanf(linha, "MMUPageSize: %zu kB", &evidencia->pagina_mmu_kib) == 1) {
        evidencia->campos |= SMAPS_MMU_PAGE;
    } else if (sscanf(linha, "AnonHugePages: %zu kB", &evidencia->anon_huge_kib) == 1) {
        evidencia->campos |= SMAPS_ANON_HUGE;
    } else if (sscanf(linha, "Private_Hugetlb: %zu kB", &evidencia->private_hugetlb_kib) == 1) {
        evidencia->campos |= SMAPS_PRIVATE_HUGETLB;
    } else if (sscanf(linha, "Shared_Hugetlb: %zu kB", &evidencia->shared_hugetlb_kib) == 1) {
        evidencia->campos |= SMAPS_SHARED_HUGETLB;
    }
}

ErroMemoria arena_inspecionar(const ArenaLinux *arena, EvidenciaArena *evidencia)
{
    *evidencia = (EvidenciaArena){0};
    if (arena->info.comprimento_mapeado == 0)
        return MEM_NAO_INICIALIZADA;

    FILE *smaps = fopen("/proc/self/smaps", "r");
    if (!smaps)
        return MEM_INSPECAO_INDISPONIVEL;

    uintptr_t base = (uintptr_t)arena->base;
    bool encontrado = false;
    char *linha = NULL;
    size_t capacidade = 0;
    while (getline(&linha, &capacidade, smaps) >= 0) {
        uintptr_t inicio, fim;
        if (sscanf(linha, "%" SCNxPTR "-%" SCNxPTR, &inicio, &fim) == 2) {
            if (encontrado)
                break;
            encontrado = base >= inicio && base < fim &&
                         arena->info.comprimento_mapeado <= fim - base;
        } else if (encontrado) {
            ler_campo(linha, evidencia);
        }
    }

    free(linha);
    fclose(smaps);
    return encontrado && evidencia->campos ? MEM_OK : MEM_INSPECAO_INDISPONIVEL;
}
