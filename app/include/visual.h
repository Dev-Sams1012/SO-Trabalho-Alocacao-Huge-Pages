#ifndef VISUAL_H
#define VISUAL_H

#include <stdio.h>

#include "sessao.h"

typedef enum {
    BOTAO_NENHUM, BOTAO_VOLTAR, BOTAO_AVANCAR, BOTAO_REPRODUZIR,
    BOTAO_REINICIAR, BOTAO_INTERVALO, BOTAO_ABRIR
} Botao;

typedef enum { ENTRADA_NENHUMA, ENTRADA_INTERVALO, ENTRADA_CAMINHO } ModoEntrada;

typedef struct {
    size_t colunas;
    size_t linhas;
    size_t pagina;
    bool mostrar_antes;
    bool reproduzindo;
    bool cores;
    bool ajuda;
    int intervalo_ms;
    ModoEntrada entrada;
    const char *digitado;      // texto do campo aberto (pode ser NULL)
    const char *aviso;         // mensagem curta no rodapé (pode ser NULL)
    DiagnosticoSessao diagnostico;
} OpcoesVisuais;

// Desenha a tela inteira e retorna quantas linhas a tabela de blocos comporta.
size_t visual_desenhar(FILE *saida, const SessaoSimulacao *sessao, OpcoesVisuais opcoes);

// Botão na posição (começando em zero) de um clique do mouse.
Botao visual_botao_em(OpcoesVisuais opcoes, size_t coluna, size_t linha);

void visual_texto_seguro(FILE *saida, const char *texto, size_t limite);
void visual_diagnostico(FILE *saida, DiagnosticoSessao diagnostico, BackendArena backend);

#endif
