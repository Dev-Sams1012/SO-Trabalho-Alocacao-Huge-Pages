#ifndef SESSAO_H
#define SESSAO_H

#include "executor_comandos.h"
#include "interpretador.h"

typedef struct SessaoSimulacao SessaoSimulacao;

typedef enum {
    SESSAO_OK, SESSAO_LIMITE, SESSAO_ARQUIVO, SESSAO_LEITURA,
    SESSAO_SINTAXE, SESSAO_RECURSOS, SESSAO_EXECUCAO, SESSAO_REPLAY_DIVERGIU
} CodigoSessao;

typedef struct {
    CodigoSessao codigo;
    size_t linha;
    CodigoSintaxe sintaxe;
    ErroMemoria erro_memoria;
    DiagnosticoArena arena;
} DiagnosticoSessao;

typedef struct {
    BackendArena backend;
    const char *caminho;
    size_t passo;
    size_t total;
    const char *comando_atual;
    size_t linha_atual;
    const char *proximo_comando;
    const ResultadoExecucao *ultimo;
    EstadoMemoria atual;
    EstadoMemoria anterior;
    EstatisticasMemoria estatisticas;
    bool usa_next_fit; // o roteiro tem algum alloc com Next Fit
} VisaoSessao;

SessaoSimulacao *sessao_criar(BackendArena backend);
void sessao_destruir(SessaoSimulacao *sessao);
DiagnosticoSessao sessao_carregar(SessaoSimulacao *sessao, const char *caminho);
DiagnosticoSessao sessao_avancar(SessaoSimulacao *sessao);
DiagnosticoSessao sessao_voltar(SessaoSimulacao *sessao);
DiagnosticoSessao sessao_reiniciar(SessaoSimulacao *sessao);
// As referências da visão são emprestadas até a próxima ação ou destruição.
VisaoSessao sessao_visao(const SessaoSimulacao *sessao);
ErroMemoria sessao_info_arena(const SessaoSimulacao *sessao, InfoArena *info,
                             EvidenciaArena *evidencia);

#endif
