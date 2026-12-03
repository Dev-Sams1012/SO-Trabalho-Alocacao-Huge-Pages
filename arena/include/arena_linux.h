#ifndef ARENA_LINUX_H
#define ARENA_LINUX_H

#include "arena_info.h"
#include "modelos_memoria.h"

typedef struct {
    unsigned char *base;
    InfoArena info;
} ArenaLinux;

// A arena de saída é inicialmente vazia. O comprimento zero indica ausência
// de mapeamento. Depois da abertura, apenas seu dono pode fechá-la.
ErroMemoria arena_abrir(size_t capacidade_logica, BackendArena backend,
                       ArenaLinux *arena, DiagnosticoArena *diagnostico);
ErroMemoria arena_fechar(ArenaLinux *arena, DiagnosticoArena *diagnostico);
ErroMemoria arena_inspecionar(const ArenaLinux *arena, EvidenciaArena *evidencia);

#endif
