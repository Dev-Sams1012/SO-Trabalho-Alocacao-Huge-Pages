#include "interpretador.h"

#include <ctype.h>
#include <stdint.h>
#include <string.h>

static bool espaco(char c)
{
    return isspace((unsigned char)c) != 0;
}

TrechoTexto aparar(TrechoTexto texto)
{
    while (texto.tamanho > 0 && espaco(texto.dados[0])) {
        ++texto.dados;
        --texto.tamanho;
    }
    while (texto.tamanho > 0 && espaco(texto.dados[texto.tamanho - 1]))
        --texto.tamanho;
    return texto;
}

bool texto_igual_sem_caixa(TrechoTexto texto, const char *literal)
{
    if (texto.tamanho != strlen(literal))
        return false;

    for (size_t i = 0; i < texto.tamanho; ++i) {
        if (tolower((unsigned char)texto.dados[i]) !=
            tolower((unsigned char)literal[i]))
            return false;
    }
    return true;
}

static TrechoTexto proximo_token(TrechoTexto *linha)
{
    while (linha->tamanho > 0 && espaco(linha->dados[0])) {
        ++linha->dados;
        --linha->tamanho;
    }

    TrechoTexto token = {linha->dados, 0};
    while (token.tamanho < linha->tamanho && !espaco(linha->dados[token.tamanho]))
        ++token.tamanho;

    if (token.tamanho > 0) {
        linha->dados += token.tamanho;
        linha->tamanho -= token.tamanho;
    }
    return token;
}

static DiagnosticoSintaxe ler_numero(TrechoTexto token, const char *campo,
                                     bool positivo, size_t *saida)
{
    DiagnosticoSintaxe diag = {SINTAXE_OK, campo, token, positivo};
    size_t valor = 0;
    for (size_t i = 0; i < token.tamanho; ++i) {
        unsigned char c = (unsigned char)token.dados[i];
        if (c < '0' || c > '9') {
            diag.codigo = SINTAXE_NUMERO_INVALIDO;
            return diag;
        }
        size_t digito = c - '0';
        if (valor > (SIZE_MAX - digito) / 10) {
            diag.codigo = SINTAXE_NUMERO_GRANDE;
            return diag;
        }
        valor = valor * 10 + digito;
    }
    if (positivo && valor == 0)
        diag.codigo = SINTAXE_ZERO;
    else
        *saida = valor;
    return diag;
}

static DiagnosticoSintaxe ler_algoritmo(TrechoTexto token, FitAlg *saida)
{
    static const char *nomes[] = {
        [FIT_FIRST] = "first", [FIT_BEST] = "best",
        [FIT_WORST] = "worst", [FIT_NEXT] = "next"
    };
    for (size_t i = 0; i < sizeof nomes / sizeof nomes[0]; ++i) {
        if (texto_igual_sem_caixa(token, nomes[i])) {
            *saida = (FitAlg)i;
            return (DiagnosticoSintaxe){0};
        }
    }
    return (DiagnosticoSintaxe){.codigo = SINTAXE_ALGORITMO, .token = token};
}

static DiagnosticoSintaxe ler_opcao(TrechoTexto token, OpcaoDefrag *saida)
{
    static const char *nomes[] = {
        [DEFRAG_INIT] = "init", [DEFRAG_END] = "end", [DEFRAG_OPT] = "opt"
    };
    for (size_t i = 0; i < sizeof nomes / sizeof nomes[0]; ++i) {
        if (texto_igual_sem_caixa(token, nomes[i])) {
            *saida = (OpcaoDefrag)i;
            return (DiagnosticoSintaxe){0};
        }
    }
    return (DiagnosticoSintaxe){.codigo = SINTAXE_OPCAO, .token = token};
}

DiagnosticoSintaxe interpretar_linha(TrechoTexto linha, Comando *comando)
{
    static const struct {
        const char *nome;
        const char *sintaxe;
        TipoComando tipo;
        size_t argumentos;
    } gramaticas[] = {
        {"init", "init <tamanho>", COMANDO_INIT, 1},
        {"alloc", "alloc <tamanho> <first|best|worst|next>", COMANDO_ALLOC, 2},
        {"freeid", "freeid <id>", COMANDO_FREE_ID, 1},
        {"freeaddr", "freeaddr <endereço>", COMANDO_FREE_ADDR, 1},
        {"defrag", "defrag <init|end|opt>", COMANDO_DEFRAG, 1},
        {"show", "show", COMANDO_SHOW, 0},
        {"stats", "stats", COMANDO_STATS, 0},
        {"arena", "arena", COMANDO_ARENA, 0},
        {"blocos", "blocos <índice>", COMANDO_BLOCOS, 1},
    };

    linha = aparar(linha);
    if (linha.tamanho == 0 || linha.dados[0] == '#')
        return (DiagnosticoSintaxe){.codigo = SINTAXE_IGNORADA};

    TrechoTexto nome = proximo_token(&linha);
    const size_t n = sizeof gramaticas / sizeof gramaticas[0];
    size_t i = 0;
    while (i < n && !texto_igual_sem_caixa(nome, gramaticas[i].nome))
        ++i;
    if (i == n)
        return (DiagnosticoSintaxe){.codigo = SINTAXE_COMANDO_DESCONHECIDO,
                                    .token = nome};

    TrechoTexto args[2];
    for (size_t j = 0; j < gramaticas[i].argumentos; ++j) {
        args[j] = proximo_token(&linha);
        if (args[j].tamanho == 0)
            return (DiagnosticoSintaxe){.codigo = SINTAXE_ARIDADE, .campo = gramaticas[i].sintaxe};
    }
    if (proximo_token(&linha).tamanho != 0)
        return (DiagnosticoSintaxe){.codigo = SINTAXE_ARIDADE, .campo = gramaticas[i].sintaxe};

    Comando candidato = {.tipo = gramaticas[i].tipo};
    DiagnosticoSintaxe diag = {0};
    switch (candidato.tipo) {
    case COMANDO_INIT:
        diag = ler_numero(args[0], "tamanho", true, &candidato.dados.tamanho);
        break;
    case COMANDO_ALLOC:
        diag = ler_numero(args[0], "tamanho", true, &candidato.dados.alocacao.tamanho);
        if (diag.codigo == SINTAXE_OK)
            diag = ler_algoritmo(args[1], &candidato.dados.alocacao.algoritmo);
        break;
    case COMANDO_FREE_ID:
        diag = ler_numero(args[0], "id", false, &candidato.dados.id);
        break;
    case COMANDO_FREE_ADDR:
        diag = ler_numero(args[0], "endereço", false, &candidato.dados.endereco);
        break;
    case COMANDO_DEFRAG:
        diag = ler_opcao(args[0], &candidato.dados.opcao);
        break;
    case COMANDO_BLOCOS:
        diag = ler_numero(args[0], "índice", false, &candidato.dados.primeiro_bloco);
        break;
    case COMANDO_SHOW:
    case COMANDO_STATS:
    case COMANDO_ARENA:
        break;
    }

    if (diag.codigo == SINTAXE_OK)
        *comando = candidato;
    return diag;
}
