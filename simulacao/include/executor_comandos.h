#ifndef EXECUTOR_COMANDOS_H
#define EXECUTOR_COMANDOS_H

#include "comando.h"
#include "gerenciador_memoria.h"

typedef struct {
    Comando comando;
    ErroMemoria erro; // MEM_OK indica sucesso.
    BackendArena backend_solicitado;
    DiagnosticoArena diagnostico_arena;
    EstatisticasMemoria espaco_insuficiente;
    union {
        ResultadoAlocacao alocacao;
        BlocoMemoria liberacao;
        ResultadoDesfragmentacao desfragmentacao;
        struct {
            // O vetor da vista é emprestado até a próxima mutação do gerenciador.
            EstadoMemoria estado;
            EstatisticasMemoria estatisticas;
        } consulta;
        struct {
            InfoArena info;
            EvidenciaArena evidencia;
            ErroMemoria erro_inspecao;
        } arena;
    } detalhes;
} ResultadoExecucao;

// O resultado possui os vetores de alloc e defrag quando a operação tem sucesso.
// Consuma ou copie os dados emprestados de show/blocos antes de alterar o estado.
ResultadoExecucao executar_comando(GerenciadorMemoria *memoria, Comando comando,
                                   BackendArena backend);
void resultado_execucao_limpar(ResultadoExecucao *resultado);

#endif
