#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "formatacao.h"
#include "roteiro.h"

static bool eh_saida(TrechoTexto linha)
{
    return texto_igual_sem_caixa(linha, "exit") ||
           texto_igual_sem_caixa(linha, "quit") ||
           texto_igual_sem_caixa(linha, "sair");
}

static int executar_fluxo(FILE *entrada, const char *caminho,
                          GerenciadorMemoria *memoria, BackendArena backend)
{
    LeitorRoteiro leitor = {0};
    int codigo = EXIT_SUCCESS;

    for (;;) {
        if (!caminho) {
            fputs("> ", stderr);
            fflush(stderr);
        }

        TrechoTexto linha;
        LeituraRoteiro leitura = roteiro_ler_linha(&leitor, entrada, &linha);
        if (leitura == ROTEIRO_FIM)
            break;
        if (leitura == ROTEIRO_ERRO) {
            if (caminho)
                fprintf(stderr, "Erro: falha de leitura no roteiro '%s' (linha %zu)\n",
                        caminho, leitor.numero_linha + 1);
            else
                fprintf(stderr, "Erro: falha de leitura na entrada (linha %zu)\n",
                        leitor.numero_linha + 1);
            codigo = EXIT_FAILURE;
            break;
        }

        linha = aparar(linha);
        if (eh_saida(linha))
            break;

        Comando comando;
        DiagnosticoSintaxe erro = interpretar_linha(linha, &comando);
        if (erro.codigo == SINTAXE_IGNORADA)
            continue;

        if (caminho) {
            fputs("> ", stdout);
            fwrite(linha.dados, 1, linha.tamanho, stdout);
            fputc('\n', stdout);
        }

        if (erro.codigo != SINTAXE_OK) {
            imprimir_erro_sintaxe(stdout, erro);
        } else {
            ResultadoExecucao resultado = executar_comando(memoria, comando, backend);
            imprimir_resultado(stdout, &resultado);
            resultado_execucao_limpar(&resultado);
        }
    }

    roteiro_limpar(&leitor);
    if (!caminho)
        fputc('\n', stderr);
    return codigo;
}

int main(int argc, char **argv)
{
    const char *caminho = NULL;
    BackendArena backend = ARENA_NORMAL;
    bool backend_escolhido = false;
    bool aceitar_opcoes = true;

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (aceitar_opcoes && strcmp(arg, "--") == 0) {
            aceitar_opcoes = false;
        } else if (aceitar_opcoes && !backend_escolhido &&
                   (strcmp(arg, "--normal") == 0 || strcmp(arg, "--huge") == 0)) {
            backend = strcmp(arg, "--huge") == 0 ? ARENA_HUGETLB_2MB : ARENA_NORMAL;
            backend_escolhido = true;
        } else if (!caminho && (!aceitar_opcoes || arg[0] != '-')) {
            caminho = arg;
        } else {
            fputs("uso: simulador_cli [--normal|--huge] [--] [roteiro.cmd]\n", stderr);
            return EXIT_FAILURE;
        }
    }

    GerenciadorMemoria *memoria = memoria_criar();
    if (!memoria) {
        fputs("Erro: sem recursos para criar o gerenciador\n", stderr);
        return EXIT_FAILURE;
    }

    FILE *entrada = stdin;
    if (caminho) {
        entrada = fopen(caminho, "r");
        if (!entrada) {
            fprintf(stderr, "Erro: não foi possível abrir o roteiro '%s'\n", caminho);
            memoria_destruir(memoria);
            return EXIT_FAILURE;
        }
    } else {
        fputs("Simulador de Alocação de Memória\n"
              "Comandos: init, alloc, freeid, freeaddr, defrag, show, stats, arena, blocos."
              " Para sair: exit.\n", stderr);
    }

    int codigo = executar_fluxo(entrada, caminho, memoria, backend);
    if (caminho && fclose(entrada) != 0)
        codigo = EXIT_FAILURE;
    if (fflush(stdout) != 0 || ferror(stdout)) {
        fputs("Erro: falha de escrita na saída\n", stderr);
        codigo = EXIT_FAILURE;
    }
    memoria_destruir(memoria);
    return codigo;
}
