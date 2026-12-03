#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "benchmark.h"
#include "gerenciador_memoria.h"

static void testar_configuracao(void)
{
    ConfiguracaoBenchmark cfg;
    const char *erro;
    assert(ler_configuracao(1, (char *[]){"bench"}, &cfg, &erro) == ARGUMENTOS_OK);
    assert(cfg.bytes == 256 * MIB && cfg.repeticoes == 7 && cfg.passadas == 64);
    assert(cfg.semente == 42 && cfg.modo == COMPARAR);
    assert(cfg.padroes[SEQUENCIAL] && cfg.padroes[ALEATORIO]);

    char *validos[] = {"bench", "--normal", "--size-mib", "1", "--repetitions", "3",
                      "--seed", "18446744073709551615", "--passes", "4",
                      "--padrao", "aleatorio"};
    assert(ler_configuracao(sizeof validos / sizeof validos[0], validos, &cfg, &erro) == ARGUMENTOS_OK);
    assert(cfg.modo == SOMENTE_NORMAL && cfg.bytes == MIB && cfg.repeticoes == 3);
    assert(cfg.passadas == 4 && cfg.semente == UINT64_MAX);
    assert(!cfg.padroes[SEQUENCIAL] && cfg.padroes[ALEATORIO]);

    char *invalidos[][3] = {
        {"bench", "--size-mib", "0"},
        {"bench", "--size-mib", "3"},
        {"bench", "--size-mib", "18446744073709551615"},
        {"bench", "--repetitions", "-1"},
        {"bench", "--repetitions", "0"},
        {"bench", "--passes", "0"},
        {"bench", "--passes", "2abc"},
        {"bench", "--passes", "+2"},
        {"bench", "--seed", "18446744073709551616"},
        {"bench", "--padrao", "inexistente"},
        {"bench", "--normal", "--huge"},
    };
    for (size_t i = 0; i < sizeof invalidos / sizeof invalidos[0]; ++i) {
        assert(ler_configuracao(3, invalidos[i], &cfg, &erro) == ARGUMENTOS_INVALIDOS);
        assert(erro);
    }
    assert(ler_configuracao(2, (char *[]){"bench", "--seed"}, &cfg, &erro) == ARGUMENTOS_INVALIDOS);
    assert(ler_configuracao(2, (char *[]){"bench", "--help"}, &cfg, &erro) == ARGUMENTOS_AJUDA);
    size_t acessos;
    assert(!contar_acessos(SIZE_MAX, 2, &acessos));
    assert(!contar_acessos(2, 0, &acessos));
    assert(contar_acessos(16, 8, &acessos) && acessos == 128);
}

static void testar_carga(void)
{
    enum { POSICOES = 64, PASSO = 32 };
    ConfiguracaoBenchmark cfg = {.bytes = POSICOES * PASSO, .passadas = 3,
        .semente = 42, .padroes = {true, true}};
    CargaBenchmark a = {0}, b = {0};
    assert(carga_preparar(&a, &cfg, PASSO));
    assert(carga_preparar(&b, &cfg, PASSO));
    assert(a.acessos == POSICOES * cfg.passadas && a.posicoes == POSICOES);
    assert(a.checksum_esperado == b.checksum_esperado);
    assert(memcmp(a.ordens[ALEATORIO], b.ordens[ALEATORIO], POSICOES * sizeof(size_t)) == 0);

    bool visitados[POSICOES] = {false};
    bool mudou_ordem = false;
    for (size_t i = 0; i < POSICOES; ++i) {
        assert(a.ordens[SEQUENCIAL][i] == i * PASSO);
        size_t offset = a.ordens[ALEATORIO][i];
        assert(offset < cfg.bytes && offset % PASSO == 0);
        assert(!visitados[offset / PASSO]);
        visitados[offset / PASSO] = true;
        mudou_ordem |= offset != i * PASSO;
    }
    assert(mudou_ordem);
    for (size_t i = 0; i < POSICOES; ++i)
        assert(visitados[i]);

    carga_limpar(&b);
    cfg.semente = 0;
    assert(carga_preparar(&b, &cfg, PASSO));
    assert(memcmp(a.ordens[ALEATORIO], b.ordens[ALEATORIO], POSICOES * sizeof(size_t)) != 0);
    assert(a.checksum_esperado == b.checksum_esperado);

    GerenciadorMemoria *memoria = memoria_criar();
    assert(memoria);
    unsigned char *dados;
    size_t tamanho;
    assert(memoria_vista_dados(memoria, 1, &dados, &tamanho) == MEM_NAO_INICIALIZADA);
    assert(memoria_init(memoria, cfg.bytes) == MEM_OK);
    ResultadoAlocacao alocacao = {0};
    assert(memoria_alloc(memoria, cfg.bytes, FIT_FIRST, &alocacao) == MEM_OK);
    size_t id = alocacao.id;
    resultado_alocacao_limpar(&alocacao);
    assert(memoria_vista_dados(memoria, id, &dados, &tamanho) == MEM_OK);
    assert(tamanho == cfg.bytes);
    carga_primeiro_toque(dados, &a);
    for (size_t p = 0; p < QUANTOS_PADROES; ++p) {
        ResultadoCarga resultado = carga_ler(dados, a.ordens[p], POSICOES, cfg.passadas);
        assert(carga_validar(resultado, a.acessos, a.checksum_esperado));
        assert(!carga_validar(resultado, a.acessos + 1, a.checksum_esperado));
    }
    unsigned char primeiro;
    assert(memoria_ler(memoria, id, 0, &primeiro, 1) == MEM_OK && primeiro == dados[0]);
    ++dados[0];
    ResultadoCarga alterado = carga_ler(dados, a.ordens[ALEATORIO], POSICOES, cfg.passadas);
    assert(!carga_validar(alterado, a.acessos, a.checksum_esperado));
    assert(memoria_free_id(memoria, id) == MEM_OK);
    assert(memoria_vista_dados(memoria, id, &dados, &tamanho) == MEM_ID_INVALIDO);
    memoria_destruir(memoria);

    carga_limpar(&a);
    carga_limpar(&b);
}

static void testar_metricas(void)
{
    ResumoBenchmark r;
    assert(resumir_tempos((double[]){5, 1, 3}, 3, &r));
    assert(r.mediana == 3 && r.minimo == 1 && r.maximo == 5);
    assert(resumir_tempos((double[]){6, 2, 4, 8}, 4, &r));
    assert(r.mediana == 5 && r.minimo == 2 && r.maximo == 8);
    assert(!resumir_tempos(NULL, 0, &r));
    assert(!resumir_tempos((double[]){0}, 1, &r));
    assert(!resumir_tempos((double[]){NAN}, 1, &r));

    assert(tempo_ms((struct timespec){1, 900000000}, (struct timespec){2, 100000000}) == 200);
    double speedup, ganho;
    assert(comparar_tempos(8, 4, &speedup, &ganho) && speedup == 2 && ganho == 50);
    assert(comparar_tempos(4, 8, &speedup, &ganho) && speedup == 0.5 && ganho == -100);
    assert(comparar_tempos(4, 4, &speedup, &ganho) && speedup == 1 && ganho == 0);
    assert(!comparar_tempos(4, 0, &speedup, &ganho));
    assert(!comparar_tempos(-4, 1, &speedup, &ganho));
    assert(!comparar_tempos(4, INFINITY, &speedup, &ganho));
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (strcmp(argv[1], "configuracao") == 0)
        testar_configuracao();
    else if (strcmp(argv[1], "carga") == 0)
        testar_carga();
    else if (strcmp(argv[1], "metricas") == 0)
        testar_metricas();
    else
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
