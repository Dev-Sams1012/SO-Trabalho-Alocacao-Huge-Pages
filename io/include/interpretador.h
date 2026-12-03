#ifndef INTERPRETADOR_H
#define INTERPRETADOR_H

#include "comando.h"

typedef struct {
    const char *dados;
    size_t tamanho;
} TrechoTexto;

typedef enum {
    SINTAXE_OK,
    SINTAXE_IGNORADA,
    SINTAXE_COMANDO_DESCONHECIDO,
    SINTAXE_ARIDADE,
    SINTAXE_NUMERO_INVALIDO,
    SINTAXE_NUMERO_GRANDE,
    SINTAXE_ZERO,
    SINTAXE_ALGORITMO,
    SINTAXE_OPCAO
} CodigoSintaxe;

typedef struct {
    CodigoSintaxe codigo;
    const char *campo;
    TrechoTexto token;
    bool positivo;
} DiagnosticoSintaxe;

TrechoTexto aparar(TrechoTexto texto);
bool texto_igual_sem_caixa(TrechoTexto texto, const char *literal);
// Em falha o comando permanece intacto; o token do diagnóstico toma
// emprestados os bytes da entrada.
DiagnosticoSintaxe interpretar_linha(TrechoTexto linha, Comando *comando);

#endif
