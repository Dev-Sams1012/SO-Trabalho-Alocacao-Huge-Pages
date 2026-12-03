#include "memoria_interna.h"

EstatisticasMemoria calcular_estatisticas(EstadoMemoria estado)
{
    EstatisticasMemoria stats = {0};

    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        const BlocoMemoria *bloco = &estado.blocos[i];
        if (bloco->esta_alocado) {
            stats.memoria_ocupada += bloco->tamanho;
        } else {
            ++stats.quantidade_buracos;
            if (bloco->tamanho > stats.maior_buraco)
                stats.maior_buraco = bloco->tamanho;
        }
    }

    stats.memoria_livre = estado.tamanho_total - stats.memoria_ocupada;
    if (estado.tamanho_total > 0)
        stats.percentual_uso = (double)stats.memoria_ocupada /
                               (double)estado.tamanho_total * 100.0;

    return stats;
}
