#ifndef MEMORIA_INTERNA_H
#define MEMORIA_INTERNA_H

#include "gerenciador_memoria.h"

typedef struct {
    BlocoMemoria *dados;
    size_t comprimento;
    size_t capacidade;
} VetorBlocos;

ErroMemoria reservar_blocos(VetorBlocos *vetor, size_t necessario);
// O chamador reserva espaço antes de dividir um buraco com sobra.
void dividir_buraco(VetorBlocos *vetor, size_t indice, size_t tamanho);
void liberar_e_unir(VetorBlocos *vetor, size_t indice);
EstatisticasMemoria calcular_estatisticas(EstadoMemoria estado);

#endif
