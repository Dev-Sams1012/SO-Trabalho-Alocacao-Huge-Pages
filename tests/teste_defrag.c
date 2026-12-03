#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "memoria_interna.h"

static unsigned char padrao(size_t id, size_t i)
{
    return (unsigned char)(id * 19 + i * 7);
}

static void alocar(GerenciadorMemoria *memoria, size_t tamanho, size_t id)
{
    ResultadoAlocacao resultado = {0};
    assert(memoria_alloc(memoria, tamanho, FIT_FIRST, &resultado) == MEM_OK);
    assert(resultado.id == id);
    for (size_t i = 0; i < tamanho; ++i) {
        unsigned char byte = padrao(id, i);
        assert(memoria_escrever(memoria, id, i, &byte, 1) == MEM_OK);
    }
    resultado_alocacao_limpar(&resultado);
}

static void verificar(GerenciadorMemoria *memoria, const BlocoMemoria *esperado,
                      size_t n)
{
    EstadoMemoria estado = memoria_estado(memoria);
    assert(estado.quantidade_blocos == n);
    size_t fim = 0;
    size_t buracos = 0;
    size_t ocupado = 0;
    for (size_t i = 0; i < n; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        assert(bloco.inicio == fim && bloco.tamanho > 0);
        assert(bloco.tamanho <= estado.tamanho_total - fim);
        assert(bloco.esta_alocado == (bloco.id > 0));
        assert(bloco.id == esperado[i].id && bloco.inicio == esperado[i].inicio);
        assert(bloco.tamanho == esperado[i].tamanho);
        fim += bloco.tamanho;
        if (!bloco.esta_alocado) {
            assert(i == 0 || estado.blocos[i - 1].esta_alocado);
            ++buracos;
            continue;
        }
        assert(bloco.id < estado.proximo_id);
        for (size_t j = 0; j < i; ++j)
            assert(estado.blocos[j].id != bloco.id);
        ocupado += bloco.tamanho;
        for (size_t j = 0; j < bloco.tamanho; ++j) {
            unsigned char byte;
            assert(memoria_ler(memoria, bloco.id, j, &byte, 1) == MEM_OK);
            assert(byte == padrao(bloco.id, j));
        }
    }

    assert(fim == estado.tamanho_total);
    assert(memoria_stats(memoria).quantidade_buracos == buracos);
    assert(memoria_stats(memoria).memoria_ocupada == ocupado);
    assert(estado.ponteiro_next_fit <= fim);
}

static void compactar(GerenciadorMemoria *memoria, OpcaoDefrag opcao,
                      const size_t *ids, size_t n, size_t bytes)
{
    size_t proximo = memoria_estado(memoria).proximo_id;
    ResultadoDesfragmentacao resultado = {0};
    assert(memoria_defrag(memoria, opcao, &resultado) == MEM_OK);
    assert(resultado.blocos_movidos == n && resultado.memoria_deslocada == bytes);
    for (size_t i = 0; i < n; ++i)
        assert(resultado.ids_movidos[i] == ids[i]);
    resultado_desfragmentacao_limpar(&resultado);
    assert(!resultado.ids_movidos && resultado.blocos_movidos == 0);
    assert(memoria_estado(memoria).proximo_id == proximo);
    assert(memoria_estado(memoria).ponteiro_next_fit == 0);
}

static void roteiro_original(GerenciadorMemoria *memoria)
{
    for (int opcao = DEFRAG_INIT; opcao <= DEFRAG_OPT; ++opcao) {
        assert(memoria_init(memoria, 64) == MEM_OK);
        alocar(memoria, 10, 1);
        alocar(memoria, 8, 2);
        alocar(memoria, 6, 3);
        assert(memoria_free_id(memoria, 2) == MEM_OK);

        if (opcao == DEFRAG_INIT) {
            compactar(memoria, DEFRAG_INIT, (size_t[]){1, 3}, 2, 16);
            verificar(memoria, (BlocoMemoria[]){{0, 0, 48, false},
                     {1, 48, 10, true}, {3, 58, 6, true}}, 3);
        } else {
            // OPT empata entre k=1 e k=2. O maior k põe o buraco no fim.
            compactar(memoria, (OpcaoDefrag)opcao, (size_t[]){3}, 1, 6);
            verificar(memoria, (BlocoMemoria[]){{1, 0, 10, true},
                     {3, 10, 6, true}, {0, 16, 48, false}}, 3);
        }
        alocar(memoria, 2, 4);
    }
}

static void sobreposicoes(GerenciadorMemoria *memoria)
{
    for (int opcao = DEFRAG_INIT; opcao <= DEFRAG_END; ++opcao) {
        assert(memoria_init(memoria, 32) == MEM_OK);
        alocar(memoria, 2, 1);
        alocar(memoria, 9, 2);
        alocar(memoria, 3, 3);
        alocar(memoria, 12, 4);
        alocar(memoria, 5, 5);
        assert(memoria_free_id(memoria, 1) == MEM_OK);
        assert(memoria_free_id(memoria, 3) == MEM_OK);
        compactar(memoria, (OpcaoDefrag)opcao, (size_t[]){2, 4, 5}, 3, 26);
        if (opcao == DEFRAG_INIT)
            verificar(memoria, (BlocoMemoria[]){{0, 0, 6, false},
                     {2, 6, 9, true}, {4, 15, 12, true}, {5, 27, 5, true}}, 4);
        else
            verificar(memoria, (BlocoMemoria[]){{2, 0, 9, true},
                     {4, 9, 12, true}, {5, 21, 5, true}, {0, 26, 6, false}}, 4);
    }
}

static void opt_com_buraco_interno(GerenciadorMemoria *memoria)
{
    assert(memoria_init(memoria, 20) == MEM_OK);
    const size_t tamanhos[] = {4, 1, 5, 2, 8};
    for (size_t i = 0; i < sizeof tamanhos / sizeof tamanhos[0]; ++i)
        alocar(memoria, tamanhos[i], i + 1);
    assert(memoria_free_id(memoria, 2) == MEM_OK);
    assert(memoria_free_id(memoria, 4) == MEM_OK);
    compactar(memoria, DEFRAG_OPT, (size_t[]){3}, 1, 5);
    verificar(memoria, (BlocoMemoria[]){{1, 0, 4, true},
             {3, 4, 5, true}, {0, 9, 3, false}, {5, 12, 8, true}}, 4);
    compactar(memoria, DEFRAG_OPT, NULL, 0, 0);
}

static void aplicar_plano_com_os_dois_sentidos(void)
{
    // Escolher o maior k ótimo deixa o sufixo parado. Aqui selecionamos outro
    // k válido para exercitar a aplicação quando ambos os grupos se movem.
    unsigned char bytes[12] = {0, 11, 12, 21, 22, 0, 0, 31, 32, 41, 42, 0};
    BlocoMemoria origem[] = {{0, 0, 1, false}, {1, 1, 2, true}, {2, 3, 2, true},
                             {0, 5, 2, false}, {3, 7, 2, true}, {4, 9, 2, true},
                             {0, 11, 1, false}};
    BlocoMemoria destino[] = {{1, 0, 2, true}, {2, 2, 2, true}, {0, 4, 4, false},
                              {3, 8, 2, true}, {4, 10, 2, true}};
    PlanoDesfragmentacao plano = {.blocos = {destino, 5, 5},
                                  .divisao = 2, .alocados = 4};
    aplicar_desfragmentacao(bytes, (EstadoMemoria){.blocos = origem,
                             .quantidade_blocos = 7, .tamanho_total = 12}, &plano);
    assert(memcmp(bytes, (unsigned char[]){11, 12, 21, 22}, 4) == 0);
    assert(memcmp(bytes + 8, (unsigned char[]){31, 32, 41, 42}, 4) == 0);
}

int main(void)
{
    GerenciadorMemoria *memoria = memoria_criar();
    assert(memoria);
    ResultadoDesfragmentacao resultado = {0};
    assert(memoria_defrag(memoria, DEFRAG_INIT, &resultado) == MEM_NAO_INICIALIZADA);

    assert(memoria_init(memoria, 10) == MEM_OK);
    assert(memoria_defrag(memoria, (OpcaoDefrag)-1, &resultado) == MEM_OPCAO_INVALIDA);
    compactar(memoria, DEFRAG_OPT, NULL, 0, 0);
    verificar(memoria, (BlocoMemoria[]){{0, 0, 10, false}}, 1);

    alocar(memoria, 10, 1);
    compactar(memoria, DEFRAG_INIT, NULL, 0, 0);
    verificar(memoria, (BlocoMemoria[]){{1, 0, 10, true}}, 1);

    roteiro_original(memoria);
    sobreposicoes(memoria);
    opt_com_buraco_interno(memoria);
    aplicar_plano_com_os_dois_sentidos();
    memoria_destruir(memoria);
    return EXIT_SUCCESS;
}
