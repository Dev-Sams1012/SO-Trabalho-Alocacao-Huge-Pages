// Mantém as verificações ativas também no build Release.
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "alocadores.h"
#include "gerenciador_memoria.h"

static void invariantes(const GerenciadorMemoria *memoria)
{
    EstadoMemoria estado = memoria_estado(memoria);
    size_t fim = 0;
    bool anterior_livre = false;

    assert(estado.ponteiro_next_fit <= estado.tamanho_total);
    assert(estado.proximo_id > 0);
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        const BlocoMemoria *bloco = &estado.blocos[i];
        assert(bloco->inicio == fim);
        assert(bloco->tamanho > 0 && bloco->tamanho <= estado.tamanho_total - fim);
        assert(bloco->esta_alocado == (bloco->id != 0));
        if (bloco->esta_alocado) {
            assert(bloco->id < estado.proximo_id);
            for (size_t j = 0; j < i; ++j)
                assert(estado.blocos[j].id != bloco->id);
        } else {
            assert(!anterior_livre);
        }
        anterior_livre = !bloco->esta_alocado;
        fim += bloco->tamanho;
    }
    assert(fim == estado.tamanho_total);
}

static void estatisticas(const GerenciadorMemoria *memoria, size_t ocupada,
                         size_t livre, size_t buracos, size_t maior, double uso)
{
    EstatisticasMemoria stats = memoria_stats(memoria);
    assert(stats.memoria_ocupada == ocupada && stats.memoria_livre == livre);
    assert(stats.quantidade_buracos == buracos && stats.maior_buraco == maior);
    double delta = stats.percentual_uso - uso;
    assert(delta > -0.000001 && delta < 0.000001);
}

static void alocar(GerenciadorMemoria *memoria, size_t tamanho, FitAlg fit,
                   size_t id, size_t inicio, const size_t *rastro, size_t n)
{
    ResultadoAlocacao resultado = {0};
    assert(memoria_alloc(memoria, tamanho, fit, &resultado) == MEM_OK);
    assert(resultado.id == id && resultado.inicio == inicio);
    assert(resultado.buraco_escolhido == inicio && resultado.tamanho == tamanho);
    if (rastro) {
        assert(resultado.quantidade_examinados == n);
        for (size_t i = 0; i < n; ++i)
            assert(resultado.buracos_examinados[i] == rastro[i]);
    }
    EstadoMemoria estado = memoria_estado(memoria);
    assert(estado.proximo_id == id + 1);
    assert(estado.ponteiro_next_fit == inicio + tamanho);
    resultado_alocacao_limpar(&resultado);
    assert(!resultado.buracos_examinados && resultado.quantidade_examinados == 0);
    invariantes(memoria);
}

static void liberar_id(GerenciadorMemoria *memoria, size_t id)
{
    EstadoMemoria antes = memoria_estado(memoria);
    assert(memoria_free_id(memoria, id) == MEM_OK);
    EstadoMemoria depois = memoria_estado(memoria);
    assert(antes.proximo_id == depois.proximo_id);
    assert(antes.ponteiro_next_fit == depois.ponteiro_next_fit);
    invariantes(memoria);
}

static void conferir_bloco(EstadoMemoria estado, size_t indice, size_t id,
                           size_t inicio, size_t tamanho)
{
    assert(indice < estado.quantidade_blocos);
    const BlocoMemoria bloco = estado.blocos[indice];
    assert(bloco.id == id && bloco.inicio == inicio && bloco.tamanho == tamanho);
}

static void teste_init(GerenciadorMemoria *memoria)
{
    EstadoMemoria estado = memoria_estado(memoria);
    assert(!estado.blocos && estado.proximo_id == 1 && estado.ponteiro_next_fit == 0);
    estatisticas(memoria, 0, 0, 0, 0, 0);
    invariantes(memoria);

    ResultadoAlocacao saida = {0};
    assert(memoria_alloc(memoria, 1, FIT_FIRST, &saida) == MEM_NAO_INICIALIZADA);
    assert(memoria_free_id(memoria, 1) == MEM_NAO_INICIALIZADA);
    assert(memoria_free_addr(memoria, 0) == MEM_NAO_INICIALIZADA);
    assert(memoria_init(memoria, 0) == MEM_TAMANHO_INVALIDO);
    assert(memoria_init(memoria, 20) == MEM_OK);
    estatisticas(memoria, 0, 20, 1, 20, 0);
    alocar(memoria, 5, FIT_FIRST, 1, 0, (size_t[]){0}, 1);

    assert(memoria_init(memoria, 0) == MEM_TAMANHO_INVALIDO);
    estado = memoria_estado(memoria);
    assert(estado.proximo_id == 2 && estado.ponteiro_next_fit == 5);
    conferir_bloco(estado, 0, 1, 0, 5);
    conferir_bloco(estado, 1, 0, 5, 15);

    assert(memoria_init(memoria, SIZE_MAX) == MEM_OVERFLOW);
    assert(memoria_estado(memoria).tamanho_total == 20);
    assert(memoria_init(memoria, 12) == MEM_OK);
    estado = memoria_estado(memoria);
    assert(estado.quantidade_blocos == 1 && estado.proximo_id == 1);
    assert(estado.ponteiro_next_fit == 0);
    alocar(memoria, 12, FIT_NEXT, 1, 0, NULL, 0);
    estatisticas(memoria, 12, 0, 0, 0, 100);
}

static void teste_alocacao(GerenciadorMemoria *memoria)
{
    // scripts/falha-alocacao.cmd
    assert(memoria_init(memoria, 20) == MEM_OK);
    for (size_t i = 0; i < 3; ++i)
        alocar(memoria, 6, FIT_FIRST, i + 1, i * 6, NULL, 0);
    liberar_id(memoria, 1);
    estatisticas(memoria, 12, 8, 2, 6, 60);

    ResultadoAlocacao saida = {0};
    assert(memoria_alloc(memoria, 7, FIT_FIRST, &saida) == MEM_SEM_ESPACO_CONTIGUO);
    assert(memoria_alloc(memoria, 0, FIT_FIRST, &saida) == MEM_TAMANHO_INVALIDO);
    assert(memoria_alloc(memoria, 1, (FitAlg)-1, &saida) == MEM_ESTRATEGIA_INVALIDA);
    assert(!saida.buracos_examinados && saida.id == 0);
    assert(memoria_free_id(memoria, 7) == MEM_ID_INVALIDO);
    assert(memoria_free_addr(memoria, 3) == MEM_ENDERECO_INVALIDO);

    EstadoMemoria estado = memoria_estado(memoria);
    assert(estado.proximo_id == 4 && estado.ponteiro_next_fit == 18);
    assert(estado.quantidade_blocos == 4);
    conferir_bloco(estado, 0, 0, 0, 6);
    conferir_bloco(estado, 1, 2, 6, 6);
    conferir_bloco(estado, 2, 3, 12, 6);
    conferir_bloco(estado, 3, 0, 18, 2);
    alocar(memoria, 2, FIT_FIRST, 4, 0, (size_t[]){0}, 1);

    alocar(memoria, 4, FIT_FIRST, 5, 2, NULL, 0);
    alocar(memoria, 2, FIT_FIRST, 6, 18, NULL, 0);
    estatisticas(memoria, 20, 0, 0, 0, 100);
    assert(memoria_alloc(memoria, 1, FIT_NEXT, &saida) == MEM_SEM_ESPACO_CONTIGUO);
}

static void teste_fits(GerenciadorMemoria *memoria)
{
    // scripts/first-fit.cmd, nas quatro variantes.
    const size_t tamanhos[] = {10, 4, 6, 4, 20, 4};
    const size_t inicios[] = {0, 14, 24, 48};
    const size_t rastro[] = {0, 14, 24, 48};

    for (int fit = FIT_FIRST; fit <= FIT_NEXT; ++fit) {
        assert(memoria_init(memoria, 64) == MEM_OK);
        size_t inicio = 0;
        for (size_t i = 0; i < sizeof tamanhos / sizeof tamanhos[0]; ++i) {
            alocar(memoria, tamanhos[i], FIT_FIRST, i + 1, inicio, NULL, 0);
            inicio += tamanhos[i];
        }
        liberar_id(memoria, 1);
        liberar_id(memoria, 3);
        liberar_id(memoria, 5);
        alocar(memoria, 5, (FitAlg)fit, 7, inicios[fit],
               fit == FIT_NEXT ? rastro + 3 : rastro,
               fit == FIT_BEST || fit == FIT_WORST ? 4 : 1);
    }

    for (int fit = FIT_FIRST; fit <= FIT_WORST; ++fit) {
        assert(memoria_init(memoria, 13) == MEM_OK);
        alocar(memoria, 6, FIT_FIRST, 1, 0, NULL, 0);
        alocar(memoria, 1, FIT_FIRST, 2, 6, NULL, 0);
        liberar_id(memoria, 1);
        alocar(memoria, 5, (FitAlg)fit, 3, 0, (size_t[]){0, 7},
               fit == FIT_FIRST ? 1 : 2);
    }

    // A API de busca mantém índices mesmo quando nenhum buraco serve.
    ResultadoBusca busca = {0};
    assert(buscar_buraco(memoria_estado(memoria), 7, FIT_FIRST, &busca) == MEM_OK);
    assert(!busca.encontrado && busca.quantidade_examinados == 2);
    assert(busca.examinados[0] == 1 && busca.examinados[1] == 3);
    free(busca.examinados);
}

static void teste_nextfit(GerenciadorMemoria *memoria)
{
    // scripts/exemplo-nextfit.cmd
    assert(memoria_init(memoria, 32) == MEM_OK);
    for (size_t i = 0; i < 3; ++i)
        alocar(memoria, 8, FIT_NEXT, i + 1, i * 8, NULL, 0);
    liberar_id(memoria, 1);
    alocar(memoria, 4, FIT_NEXT, 4, 24, (size_t[]){24}, 1);
    alocar(memoria, 6, FIT_NEXT, 5, 0, (size_t[]){28, 0}, 2);
    estatisticas(memoria, 26, 6, 2, 4, 81.25);

    assert(memoria_init(memoria, 20) == MEM_OK);
    alocar(memoria, 4, FIT_FIRST, 1, 0, NULL, 0);
    alocar(memoria, 4, FIT_FIRST, 2, 4, NULL, 0);
    liberar_id(memoria, 2); // buraco [4, 20), cursor em 8
    alocar(memoria, 14, FIT_NEXT, 3, 4, (size_t[]){4}, 1);
    alocar(memoria, 2, FIT_FIRST, 4, 18, NULL, 0);
    liberar_id(memoria, 1); // cursor exatamente no fim da memória
    alocar(memoria, 4, FIT_NEXT, 5, 0, (size_t[]){0}, 1);
}

static void teste_liberacao(GerenciadorMemoria *memoria)
{
    // scripts/coalescencia.cmd, com variações para cada direção.
    const size_t ordens[][3] = {{1, 3, 2}, {1, 2, 3}, {3, 2, 1}};

    for (size_t i = 0; i < 3; ++i) {
        assert(memoria_init(memoria, 30) == MEM_OK);
        for (size_t j = 0; j < 3; ++j)
            alocar(memoria, 10, FIT_FIRST, j + 1, j * 10, NULL, 0);
        liberar_id(memoria, ordens[i][0]);

        if (i == 0) {
            assert(memoria_free_addr(memoria, 21) == MEM_ENDERECO_INVALIDO);
            assert(memoria_free_addr(memoria, 20) == MEM_OK);
            assert(memoria_free_addr(memoria, 20) == MEM_ENDERECO_INVALIDO);
            assert(memoria_free_id(memoria, 0) == MEM_ID_INVALIDO);
            assert(memoria_free_id(memoria, 3) == MEM_ID_INVALIDO);
            assert(memoria_estado(memoria).ponteiro_next_fit == 30);
            invariantes(memoria);
            estatisticas(memoria, 10, 20, 2, 10, 100.0 / 3.0);
        } else {
            liberar_id(memoria, ordens[i][1]);
            estatisticas(memoria, 10, 20, 1, 20, 100.0 / 3.0);
        }

        liberar_id(memoria, ordens[i][2]);
        estatisticas(memoria, 0, 30, 1, 30, 0);
        alocar(memoria, 1, FIT_FIRST, 4, 0, NULL, 0);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    GerenciadorMemoria *memoria = memoria_criar();
    assert(memoria);

    if (strcmp(argv[1], "init") == 0)
        teste_init(memoria);
    else if (strcmp(argv[1], "alocacao") == 0)
        teste_alocacao(memoria);
    else if (strcmp(argv[1], "fits") == 0)
        teste_fits(memoria);
    else if (strcmp(argv[1], "nextfit") == 0)
        teste_nextfit(memoria);
    else if (strcmp(argv[1], "liberacao") == 0)
        teste_liberacao(memoria);
    else
        return EXIT_FAILURE;

    memoria_destruir(memoria);
    return EXIT_SUCCESS;
}
