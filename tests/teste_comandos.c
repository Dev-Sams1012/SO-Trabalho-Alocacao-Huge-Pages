#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "executor_comandos.h"
#include "interpretador.h"

static DiagnosticoSintaxe analisar(const char *texto, Comando *comando)
{
    return interpretar_linha((TrechoTexto){texto, strlen(texto)}, comando);
}

static Comando comando_de(const char *texto)
{
    Comando comando;
    assert(analisar(texto, &comando).codigo == SINTAXE_OK);
    return comando;
}

static void testar_parser(void)
{
    Comando comando = comando_de(" \tInIt\v64\r\n");
    assert(comando.tipo == COMANDO_INIT && comando.dados.tamanho == 64);

    const char *fits[] = {"alloc 12 FIRST", "alloc 12 Best", "alloc 12 WoRsT",
                          "alloc 12 nExT"};
    for (size_t i = 0; i < sizeof fits / sizeof fits[0]; ++i) {
        comando = comando_de(fits[i]);
        assert(comando.tipo == COMANDO_ALLOC && comando.dados.alocacao.tamanho == 12);
        assert(comando.dados.alocacao.algoritmo == (FitAlg)i);
    }
    const char *opcoes[] = {"defrag INIT", "defrag eNd", "defrag opt"};
    for (size_t i = 0; i < sizeof opcoes / sizeof opcoes[0]; ++i) {
        comando = comando_de(opcoes[i]);
        assert(comando.tipo == COMANDO_DEFRAG && comando.dados.opcao == (OpcaoDefrag)i);
    }
    comando = comando_de("freeid 0007");
    assert(comando.tipo == COMANDO_FREE_ID && comando.dados.id == 7);
    comando = comando_de("freeaddr 0");
    assert(comando.tipo == COMANDO_FREE_ADDR && comando.dados.endereco == 0);
    assert(comando_de("freeid 0").dados.id == 0);
    assert(comando_de("stats").tipo == COMANDO_STATS);
    assert(comando_de("sHoW").tipo == COMANDO_SHOW);
    assert(comando_de("arena").tipo == COMANDO_ARENA);
    assert(comando_de("blocos 32").dados.primeiro_bloco == 32);

    const struct { const char *texto; CodigoSintaxe erro; } casos[] = {
        {"", SINTAXE_IGNORADA}, {" \r\t ", SINTAXE_IGNORADA},
        {" \t# init 8", SINTAXE_IGNORADA}, {"exit", SINTAXE_COMANDO_DESCONHECIDO},
        {"free 1", SINTAXE_COMANDO_DESCONHECIDO},
        {"init", SINTAXE_ARIDADE}, {"alloc 32", SINTAXE_ARIDADE},
        {"defrag", SINTAXE_ARIDADE}, {"stats 1", SINTAXE_ARIDADE},
        {"show 0", SINTAXE_ARIDADE}, {"init 4 # inline", SINTAXE_ARIDADE},
        {"alloc 32 first last", SINTAXE_ARIDADE}, {"arena 1", SINTAXE_ARIDADE},
        {"init -1", SINTAXE_NUMERO_INVALIDO}, {"init +1", SINTAXE_NUMERO_INVALIDO},
        {"init 1x", SINTAXE_NUMERO_INVALIDO}, {"alloc 0 first", SINTAXE_ZERO},
        {"init 0", SINTAXE_ZERO}, {"freeaddr -1", SINTAXE_NUMERO_INVALIDO},
        {"alloc 2 maior", SINTAXE_ALGORITMO}, {"defrag middle", SINTAXE_OPCAO},
    };
    for (size_t i = 0; i < sizeof casos / sizeof casos[0]; ++i) {
        comando = comando_de("show");
        assert(analisar(casos[i].texto, &comando).codigo == casos[i].erro);
        assert(comando.tipo == COMANDO_SHOW);
    }

    char numero[sizeof(size_t) * 4 + 16];
    assert(snprintf(numero, sizeof numero, "init %zu", SIZE_MAX) > 0);
    assert(comando_de(numero).dados.tamanho == SIZE_MAX);
    assert(snprintf(numero, sizeof numero, "init %zu0", SIZE_MAX) > 0);
    assert(analisar(numero, &comando).codigo == SINTAXE_NUMERO_GRANDE);
    char com_nulo[] = "init 2\0x";
    assert(interpretar_linha((TrechoTexto){com_nulo, sizeof com_nulo - 1}, &comando)
           .codigo == SINTAXE_NUMERO_INVALIDO);
}

static ResultadoExecucao rodar(GerenciadorMemoria *memoria, const char *texto,
                               ErroMemoria erro)
{
    ResultadoExecucao resultado = executar_comando(memoria, comando_de(texto), ARENA_NORMAL);
    assert(resultado.erro == erro);
    return resultado;
}

static void rodar_e_limpar(GerenciadorMemoria *memoria, const char *texto, ErroMemoria erro)
{
    ResultadoExecucao resultado = rodar(memoria, texto, erro);
    resultado_execucao_limpar(&resultado);
}

static void testar_executor(void)
{
    GerenciadorMemoria *memoria = memoria_criar();
    assert(memoria);
    ResultadoExecucao r = rodar(memoria, "stats", MEM_OK);
    assert(r.detalhes.consulta.estado.tamanho_total == 0 &&
           r.detalhes.consulta.estatisticas.percentual_uso == 0);
    rodar_e_limpar(memoria, "alloc 1 next", MEM_NAO_INICIALIZADA);
    rodar_e_limpar(memoria, "arena", MEM_NAO_INICIALIZADA);
    rodar_e_limpar(memoria, "defrag opt", MEM_NAO_INICIALIZADA);
    rodar_e_limpar(memoria, "init 16", MEM_OK);
    r = rodar(memoria, "arena", MEM_OK);
    assert(r.detalhes.arena.info.backend == ARENA_NORMAL &&
           r.detalhes.arena.info.capacidade_logica == 16);

    const char *alocacoes[] = {"alloc 4 first", "alloc 4 best", "alloc 4 worst", "alloc 4 next"};
    for (size_t i = 0; i < 4; ++i) {
        r = rodar(memoria, alocacoes[i], MEM_OK);
        assert(r.detalhes.alocacao.id == i + 1);
        assert(r.detalhes.alocacao.inicio == i * 4);
        assert(r.detalhes.alocacao.tamanho == 4);
        assert(r.detalhes.alocacao.buraco_escolhido == i * 4);
        assert(r.detalhes.alocacao.quantidade_examinados == 1);
        assert(r.detalhes.alocacao.buracos_examinados[0] == i * 4);
        resultado_execucao_limpar(&r);
    }

    r = rodar(memoria, "freeid 1", MEM_OK);
    assert(r.detalhes.liberacao.id == 1 && r.detalhes.liberacao.inicio == 0 &&
           r.detalhes.liberacao.tamanho == 4);
    r = rodar(memoria, "freeaddr 8", MEM_OK);
    assert(r.detalhes.liberacao.id == 3 && r.detalhes.liberacao.inicio == 8 &&
           r.detalhes.liberacao.tamanho == 4);

    r = rodar(memoria, "alloc 5 best", MEM_SEM_ESPACO_CONTIGUO);
    assert(r.espaco_insuficiente.memoria_livre == 8 && r.espaco_insuficiente.maior_buraco == 4);
    rodar_e_limpar(memoria, "freeid 1", MEM_ID_INVALIDO);
    rodar_e_limpar(memoria, "freeaddr 5", MEM_ENDERECO_INVALIDO);
    r = rodar(memoria, "show", MEM_OK);
    assert(r.detalhes.consulta.estado.proximo_id == 5 &&
           r.detalhes.consulta.estado.ponteiro_next_fit == 16);
    assert(r.detalhes.consulta.estado.quantidade_blocos == 4);
    assert(r.detalhes.consulta.estatisticas.quantidade_buracos == 2 &&
           r.detalhes.consulta.estatisticas.percentual_uso == 50);

    r = rodar(memoria, "defrag init", MEM_OK);
    assert(r.detalhes.desfragmentacao.blocos_movidos == 1 &&
           r.detalhes.desfragmentacao.memoria_deslocada == 4 &&
           r.detalhes.desfragmentacao.ids_movidos[0] == 2);
    resultado_execucao_limpar(&r);
    r = rodar(memoria, "defrag end", MEM_OK);
    assert(r.detalhes.desfragmentacao.blocos_movidos == 2 &&
           r.detalhes.desfragmentacao.memoria_deslocada == 8);
    resultado_execucao_limpar(&r);
    r = rodar(memoria, "defrag opt", MEM_OK);
    assert(r.detalhes.desfragmentacao.blocos_movidos == 0 &&
           r.detalhes.desfragmentacao.memoria_deslocada == 0);
    resultado_execucao_limpar(&r);
    r = rodar(memoria, "blocos 0", MEM_OK);
    assert(r.detalhes.consulta.estado.ponteiro_next_fit == 0 &&
           r.detalhes.consulta.estado.blocos[0].id == 2);
    memoria_destruir(memoria);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (strcmp(argv[1], "parser") == 0)
        testar_parser();
    else
        testar_executor();
    return EXIT_SUCCESS;
}
