#include "benchmark.h"

#include <math.h>
#include <stdlib.h>

double tempo_ms(struct timespec inicio, struct timespec fim)
{
    long double segundos = (long double)fim.tv_sec - inicio.tv_sec;
    long double nanossegundos = (long double)fim.tv_nsec - inicio.tv_nsec;
    return (double)(segundos * 1000.0L + nanossegundos / 1000000.0L);
}

static int comparar_amostras(const void *esquerda, const void *direita)
{
    double a = *(const double *)esquerda;
    double b = *(const double *)direita;
    return (a > b) - (a < b);
}

bool resumir_tempos(double *amostras, size_t quantidade, ResumoBenchmark *resumo)
{
    if (quantidade == 0)
        return false;
    for (size_t i = 0; i < quantidade; ++i) {
        if (!isfinite(amostras[i]) || amostras[i] <= 0)
            return false;
    }

    qsort(amostras, quantidade, sizeof *amostras, comparar_amostras);
    size_t meio = quantidade / 2;
    double mediana = amostras[meio];
    if (quantidade % 2 == 0)
        mediana = amostras[meio - 1] + (mediana - amostras[meio - 1]) / 2.0;
    *resumo = (ResumoBenchmark){mediana, amostras[0], amostras[quantidade - 1]};
    return true;
}

bool comparar_tempos(double normal, double huge, double *speedup, double *ganho)
{
    if (!isfinite(normal) || !isfinite(huge) || normal <= 0 || huge <= 0)
        return false;

    double razao = normal / huge;
    double variacao = 100.0 * ((normal - huge) / normal);
    if (!isfinite(razao) || razao <= 0 || !isfinite(variacao))
        return false;

    *speedup = razao;
    *ganho = variacao;
    return true;
}
