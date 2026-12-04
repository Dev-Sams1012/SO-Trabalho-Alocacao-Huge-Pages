#include "benchmark.h"

#include <string.h>

static bool ler_decimal(const char *texto, uint64_t *saida)
{
    if (!texto[0])
        return false;

    uint64_t valor = 0;
    for (; *texto; ++texto) {
        if (*texto < '0' || *texto > '9')
            return false;

        unsigned digito = (unsigned)(*texto - '0');
        if (valor > (UINT64_MAX - digito) / 10)
            return false;
        valor = valor * 10 + digito;
    }
    *saida = valor;
    return true;
}

static bool interpretar_padrao(const char *nome, bool padroes[QUANTOS_PADROES])
{
    if (strcmp(nome, "ambos") == 0) {
        padroes[SEQUENCIAL] = padroes[ALEATORIO] = true;
    } else if (strcmp(nome, "sequencial") == 0) {
        padroes[SEQUENCIAL] = true;
        padroes[ALEATORIO] = false;
    } else if (strcmp(nome, "aleatorio") == 0) {
        padroes[SEQUENCIAL] = false;
        padroes[ALEATORIO] = true;
    } else {
        return false;
    }
    return true;
}

EstadoArgumentos ler_configuracao(int argc, char *const argv[],
                                  ConfiguracaoBenchmark *configuracao,
                                  const char **diagnostico)
{
    ConfiguracaoBenchmark cfg = {
        .bytes = 256 * MIB,
        .repeticoes = 7,
        .passadas = 64,
        .semente = 42,
        .padroes = {true, true},
        .modo = COMPARAR,
    };
    bool backend_escolhido = false;
    *diagnostico = NULL;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--ajuda") == 0 || strcmp(arg, "--help") == 0)
            return ARGUMENTOS_AJUDA;

        if (strcmp(arg, "--normal") == 0 || strcmp(arg, "--huge") == 0 ||
            strcmp(arg, "--comparar") == 0) {
            if (backend_escolhido) {
                *diagnostico = "selecione apenas um modo de execução";
                return ARGUMENTOS_INVALIDOS;
            }
            backend_escolhido = true;
            if (strcmp(arg, "--normal") == 0)
                cfg.modo = SOMENTE_NORMAL;
            else if (strcmp(arg, "--huge") == 0)
                cfg.modo = SOMENTE_HUGE;
            continue;
        }

        if (strcmp(arg, "--detalhes") == 0) {
            cfg.detalhes = true;
            continue;
        }

        if (strcmp(arg, "--padrao") == 0) {
            if (++i == argc || !interpretar_padrao(argv[i], cfg.padroes)) {
                *diagnostico = "use --padrao sequencial, aleatorio ou ambos";
                return ARGUMENTOS_INVALIDOS;
            }
            continue;
        }

        bool tamanho = strcmp(arg, "--size-mib") == 0;
        bool repeticoes = strcmp(arg, "--repetitions") == 0;
        bool passadas = strcmp(arg, "--passes") == 0;
        bool semente = strcmp(arg, "--seed") == 0;
        if (!tamanho && !repeticoes && !passadas && !semente) {
            *diagnostico = "argumento desconhecido";
            return ARGUMENTOS_INVALIDOS;
        }

        uint64_t valor;
        if (++i == argc || !ler_decimal(argv[i], &valor) ||
            (!semente && (valor == 0 || valor > SIZE_MAX))) {
            *diagnostico = "valor numérico inválido, zero ou fora do intervalo";
            return ARGUMENTOS_INVALIDOS;
        }
        if (tamanho) {
            if (valor > SIZE_MAX / MIB) {
                *diagnostico = "tamanho da arena excede o intervalo em bytes";
                return ARGUMENTOS_INVALIDOS;
            }
            cfg.bytes = (size_t)valor * MIB;
        } else if (repeticoes) {
            cfg.repeticoes = (size_t)valor;
        } else if (passadas) {
            cfg.passadas = (size_t)valor;
        } else {
            cfg.semente = valor;
        }
    }

    if (cfg.modo != SOMENTE_NORMAL && cfg.bytes % (2 * MIB) != 0) {
        *diagnostico = "modos HugeTLB e comparativo exigem tamanho múltiplo de 2 MiB";
        return ARGUMENTOS_INVALIDOS;
    }

    *configuracao = cfg;
    return ARGUMENTOS_OK;
}

bool contar_acessos(size_t posicoes, size_t passadas, size_t *acessos)
{
    if (posicoes == 0 || passadas == 0 || passadas > SIZE_MAX / posicoes)
        return false;
    size_t total = posicoes * passadas;
    if (total > UINT64_MAX / UINT8_MAX)
        return false;
    *acessos = total;
    return true;
}
