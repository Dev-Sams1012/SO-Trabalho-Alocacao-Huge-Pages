#ifndef FORMATACAO_H
#define FORMATACAO_H

#include <stdio.h>

#include "executor_comandos.h"
#include "interpretador.h"

void imprimir_erro_sintaxe(FILE *saida, DiagnosticoSintaxe erro);
void imprimir_resultado(FILE *saida, const ResultadoExecucao *resultado);

#endif
