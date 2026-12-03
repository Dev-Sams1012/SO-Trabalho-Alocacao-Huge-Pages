#include "benchmark.h"

#include <stdlib.h>

// SplitMix64, com aritmética unsigned módulo 2^64.
static uint64_t proximo_aleatorio(uint64_t *estado)
{
    uint64_t z = (*estado += UINT64_C(0x9e3779b97f4a7c15));
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}

static void embaralhar(size_t *ordem, size_t quantidade, uint64_t estado)
{
    for (size_t i = quantidade; i > 1; --i) {
        uint64_t limite = (uint64_t)i;
        uint64_t descarte = (UINT64_C(0) - limite) % limite;
        uint64_t sorteio;
        do {
            sorteio = proximo_aleatorio(&estado);
        } while (sorteio < descarte);

        size_t j = (size_t)(sorteio % limite);
        size_t temporario = ordem[i - 1];
        ordem[i - 1] = ordem[j];
        ordem[j] = temporario;
    }
}

static unsigned char padrao_dado(size_t i)
{
    return (unsigned char)(1 + ((i % 251) * 17 + 29) % 251);
}

bool carga_preparar(CargaBenchmark *carga, const ConfiguracaoBenchmark *cfg, size_t passo)
{
    if (passo == 0 || cfg->bytes % passo != 0)
        return false;
    CargaBenchmark candidata = {.passo = passo, .posicoes = cfg->bytes / passo};
    if (!contar_acessos(candidata.posicoes, cfg->passadas, &candidata.acessos) ||
        candidata.posicoes > SIZE_MAX / sizeof(size_t))
        return false;

    for (size_t p = 0; p < QUANTOS_PADROES; ++p) {
        if (!cfg->padroes[p])
            continue;
        candidata.ordens[p] = malloc(candidata.posicoes * sizeof(size_t));
        if (!candidata.ordens[p]) {
            carga_limpar(&candidata);
            return false;
        }
        for (size_t i = 0; i < candidata.posicoes; ++i)
            candidata.ordens[p][i] = i * passo;
    }
    if (candidata.ordens[ALEATORIO])
        embaralhar(candidata.ordens[ALEATORIO], candidata.posicoes, cfg->semente);

    for (size_t i = 0; i < candidata.posicoes; ++i)
        candidata.checksum_esperado += padrao_dado(i);
    candidata.checksum_esperado *= cfg->passadas;
    *carga = candidata;
    return true;
}

void carga_limpar(CargaBenchmark *carga)
{
    for (size_t p = 0; p < QUANTOS_PADROES; ++p)
        free(carga->ordens[p]);
    *carga = (CargaBenchmark){0};
}

void carga_primeiro_toque(unsigned char *dados, const CargaBenchmark *carga)
{
    for (size_t i = 0; i < carga->posicoes; ++i)
        dados[i * carga->passo] = padrao_dado(i);
}

ResultadoCarga carga_ler(const volatile unsigned char *dados, const size_t *ordem,
                         size_t posicoes, size_t passadas)
{
    uint64_t checksum = 0;
    for (size_t rodada = 0; rodada < passadas; ++rodada) {
        for (size_t i = 0; i < posicoes; ++i)
            checksum += dados[ordem[i]];
    }
    return (ResultadoCarga){.acessos = posicoes * passadas, .checksum = checksum};
}

bool carga_validar(ResultadoCarga resultado, size_t acessos, uint64_t checksum)
{
    return resultado.acessos == acessos && resultado.checksum == checksum;
}
