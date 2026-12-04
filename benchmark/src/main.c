#include "experimento.h"

#include <stdio.h>

static void uso(FILE *saida)
{
    fputs("uso: simulador_benchmark [--comparar|--normal|--huge]\n"
          "       [--size-mib N] [--repetitions N] [--passes N] [--seed N]\n"
          "       [--padrao ambos|sequencial|aleatorio] [--detalhes] [--ajuda|--help]\n"
          "Padrão: --comparar --size-mib 256 --repetitions 7 --passes 64\n"
          "        --seed 42 --padrao ambos\n", saida);
}

int main(int argc, char **argv)
{
    ConfiguracaoBenchmark cfg;
    const char *diagnostico;
    EstadoArgumentos estado = ler_configuracao(argc, argv, &cfg, &diagnostico);
    if (estado == ARGUMENTOS_AJUDA) {
        uso(stdout);
        return BENCH_OK;
    }
    if (estado == ARGUMENTOS_INVALIDOS) {
        fprintf(stderr, "Configuração inválida: %s\n", diagnostico);
        uso(stderr);
        return BENCH_CONFIG_INVALIDA;
    }
    return executar_benchmark(&cfg);
}
