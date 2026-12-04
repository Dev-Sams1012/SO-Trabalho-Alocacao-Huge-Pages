#include "benchmark.h"

static unsigned char padrao_dado(size_t i)
{
    return (unsigned char)(1 + ((i % 251) * 17 + 29) % 251);
}

bool carga_preparar(CargaBenchmark *carga, const ConfiguracaoBenchmark *cfg, size_t passo)
{
    if (passo == 0 || cfg->bytes % passo != 0)
        return false;
    CargaBenchmark candidata = {.passo = passo, .posicoes = cfg->bytes / passo};
    if (!contar_acessos(candidata.posicoes, cfg->passadas, &candidata.acessos))
        return false;

    for (size_t i = 0; i < candidata.posicoes; ++i)
        candidata.checksum_esperado += padrao_dado(i);
    candidata.checksum_esperado *= cfg->passadas;
    *carga = candidata;
    return true;
}

void carga_primeiro_toque(unsigned char *dados, const CargaBenchmark *carga)
{
    for (size_t i = 0; i < carga->posicoes; ++i)
        dados[i * carga->passo] = padrao_dado(i);
}

ResultadoCarga carga_ler(const volatile unsigned char *dados, const CargaBenchmark *carga,
                         size_t passadas)
{
    uint64_t checksum = 0;
    for (size_t rodada = 0; rodada < passadas; ++rodada) {
        for (size_t i = 0; i < carga->posicoes; ++i)
            checksum += dados[i * carga->passo];
    }
    return (ResultadoCarga){.acessos = carga->posicoes * passadas, .checksum = checksum};
}

bool carga_validar(ResultadoCarga resultado, size_t acessos, uint64_t checksum)
{
    return resultado.acessos == acessos && resultado.checksum == checksum;
}
