#ifndef EXPERIMENTO_H
#define EXPERIMENTO_H

#include "benchmark.h"

enum { BENCH_OK = 0, BENCH_CONFIG_INVALIDA = 2, BENCH_INCOMPLETO = 3 };

int executar_benchmark(const ConfiguracaoBenchmark *cfg);

#endif
