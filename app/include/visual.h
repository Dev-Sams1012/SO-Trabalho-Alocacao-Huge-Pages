#ifndef VISUAL_H
#define VISUAL_H

#include <stdio.h>

#include "sessao.h"

typedef struct {
    size_t colunas;
    size_t linhas;
    size_t pagina;
    bool mostrar_antes;
    bool reproduzindo;
    bool cores;
} OpcoesVisuais;

size_t visual_linhas_tabela(size_t linhas);
void visual_texto_seguro(FILE *saida, const char *texto, size_t limite);
void visual_diagnostico(FILE *saida, DiagnosticoSessao diagnostico, BackendArena backend);
void visual_desenhar(FILE *saida, const SessaoSimulacao *sessao, OpcoesVisuais opcoes);

#endif
