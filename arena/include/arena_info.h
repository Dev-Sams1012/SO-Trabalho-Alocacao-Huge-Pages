#ifndef ARENA_INFO_H
#define ARENA_INFO_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    ARENA_NORMAL,
    ARENA_HUGETLB_2MB
} BackendArena;

typedef struct {
    BackendArena backend;
    size_t capacidade_logica;
    size_t comprimento_mapeado;
    size_t tamanho_pagina;
} InfoArena;

typedef enum {
    ARENA_ETAPA_NENHUMA,
    ARENA_ETAPA_SYSCONF,
    ARENA_ETAPA_MMAP,
    ARENA_ETAPA_MADVISE,
    ARENA_ETAPA_MUNMAP
} EtapaArena;

typedef struct {
    EtapaArena etapa;
    int erro_sistema;
} DiagnosticoArena;

enum {
    SMAPS_VMFLAGS = 1u << 0,
    SMAPS_KERNEL_PAGE = 1u << 1,
    SMAPS_MMU_PAGE = 1u << 2,
    SMAPS_ANON_HUGE = 1u << 3,
    SMAPS_PRIVATE_HUGETLB = 1u << 4,
    SMAPS_SHARED_HUGETLB = 1u << 5
};

typedef struct {
    // Um valor só foi observado quando a respectiva flag está presente.
    unsigned campos;
    bool hugetlb;
    bool sem_thp;
    size_t pagina_kernel_kib;
    size_t pagina_mmu_kib;
    size_t anon_huge_kib;
    size_t private_hugetlb_kib;
    size_t shared_hugetlb_kib;
} EvidenciaArena;

#endif
