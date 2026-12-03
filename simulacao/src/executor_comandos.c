#include "executor_comandos.h"

static BlocoMemoria bloco_antes_da_liberacao(EstadoMemoria estado, Comando comando)
{
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        bool corresponde = comando.tipo == COMANDO_FREE_ID
                           ? bloco.id == comando.dados.id
                           : bloco.inicio == comando.dados.endereco;
        if (bloco.esta_alocado && corresponde)
            return bloco;
    }
    return (BlocoMemoria){0};
}

ResultadoExecucao executar_comando(GerenciadorMemoria *memoria, Comando comando,
                                   BackendArena backend)
{
    ResultadoExecucao resultado = {.comando = comando, .backend_solicitado = backend};
    switch (comando.tipo) {
    case COMANDO_INIT:
        resultado.erro = memoria_init_com_backend(memoria, comando.dados.tamanho,
                                                   backend, &resultado.diagnostico_arena);
        break;
    case COMANDO_ALLOC:
        resultado.erro = memoria_alloc(memoria, comando.dados.alocacao.tamanho,
                                       comando.dados.alocacao.algoritmo,
                                       &resultado.detalhes.alocacao);
        if (resultado.erro == MEM_SEM_ESPACO_CONTIGUO)
            resultado.espaco_insuficiente = memoria_stats(memoria);
        break;
    case COMANDO_FREE_ID:
    case COMANDO_FREE_ADDR: {
        // A coalescência pode apagar a posição e o tamanho do bloco original.
        BlocoMemoria bloco = bloco_antes_da_liberacao(memoria_estado(memoria), comando);
        resultado.erro = comando.tipo == COMANDO_FREE_ID
            ? memoria_free_id(memoria, comando.dados.id)
            : memoria_free_addr(memoria, comando.dados.endereco);
        if (resultado.erro == MEM_OK)
            resultado.detalhes.liberacao = bloco;
        break;
    }
    case COMANDO_DEFRAG:
        resultado.erro = memoria_defrag(memoria, comando.dados.opcao,
                                        &resultado.detalhes.desfragmentacao);
        break;
    case COMANDO_SHOW:
    case COMANDO_STATS:
    case COMANDO_BLOCOS:
        resultado.detalhes.consulta.estado = memoria_estado(memoria);
        resultado.detalhes.consulta.estatisticas = memoria_stats(memoria);
        break;
    case COMANDO_ARENA:
        resultado.erro = memoria_info_arena(memoria, &resultado.detalhes.arena.info);
        if (resultado.erro == MEM_OK)
            resultado.detalhes.arena.erro_inspecao =
                memoria_inspecionar_arena(memoria, &resultado.detalhes.arena.evidencia);
        break;
    default:
        resultado.erro = MEM_OPCAO_INVALIDA;
        break;
    }
    return resultado;
}

void resultado_execucao_limpar(ResultadoExecucao *resultado)
{
    if (resultado->erro == MEM_OK && resultado->comando.tipo == COMANDO_ALLOC)
        resultado_alocacao_limpar(&resultado->detalhes.alocacao);
    else if (resultado->erro == MEM_OK && resultado->comando.tipo == COMANDO_DEFRAG)
        resultado_desfragmentacao_limpar(&resultado->detalhes.desfragmentacao);
    *resultado = (ResultadoExecucao){0};
}
