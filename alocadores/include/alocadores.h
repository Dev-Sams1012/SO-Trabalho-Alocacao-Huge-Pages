#ifndef ALOCADORES_H
#define ALOCADORES_H

#include "modelos_memoria.h"

typedef struct {
    bool encontrado;
    size_t escolhido;
    size_t *examinados;
    size_t quantidade_examinados;
} ResultadoBusca;

// Requer estado válido e tamanho positivo. MEM_OK com encontrado=false indica
// busca sem encaixe. Em caso de erro, resultado permanece intacto.
// Inicialize o resultado com {0} e libere o vetor examinados depois do uso.
ErroMemoria buscar_buraco(EstadoMemoria estado, size_t tamanho, FitAlg algoritmo,
                         ResultadoBusca *resultado);

#endif
