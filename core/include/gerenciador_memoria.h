#ifndef GERENCIADOR_MEMORIA_H
#define GERENCIADOR_MEMORIA_H

#include "arena_info.h"
#include "modelos_memoria.h"

typedef struct GerenciadorMemoria GerenciadorMemoria;

typedef struct {
    size_t memoria_ocupada;
    size_t memoria_livre;
    size_t quantidade_buracos;
    size_t maior_buraco;
    double percentual_uso;
} EstatisticasMemoria;

typedef struct {
    size_t id;
    size_t inicio;
    size_t tamanho;
    size_t buraco_escolhido;
    // Offsets na ordem de exame. O resultado tem propriedade exclusiva do vetor.
    size_t *buracos_examinados;
    size_t quantidade_examinados;
} ResultadoAlocacao;

typedef struct {
    size_t blocos_movidos;
    size_t memoria_deslocada;
    // IDs na ordem original dos blocos. O resultado é dono do vetor.
    size_t *ids_movidos;
} ResultadoDesfragmentacao;

// criar retorna NULL se não houver recursos. As operações exigem um gerenciador
// válido. destruir aceita NULL.
GerenciadorMemoria *memoria_criar(void);
void memoria_destruir(GerenciadorMemoria *memoria);

// memoria_init usa o backend normal. A troca pode manter duas arenas abertas
// durante a preparação. Em caso de falha preserva o estado e os dados.
ErroMemoria memoria_init(GerenciadorMemoria *memoria, size_t tamanho);
ErroMemoria memoria_init_com_backend(GerenciadorMemoria *memoria, size_t tamanho,
                                    BackendArena backend,
                                    DiagnosticoArena *diagnostico);
ErroMemoria memoria_info_arena(const GerenciadorMemoria *memoria, InfoArena *info);
ErroMemoria memoria_inspecionar_arena(const GerenciadorMemoria *memoria,
                                     EvidenciaArena *evidencia);

// Copiam somente o intervalo solicitado, relativo ao início do bloco.
// Uma operação de tamanho zero permite buffer nulo e offset igual ao tamanho.
ErroMemoria memoria_ler(const GerenciadorMemoria *memoria, size_t id,
                       size_t offset, void *destino, size_t quantidade);
ErroMemoria memoria_escrever(GerenciadorMemoria *memoria, size_t id,
                            size_t offset, const void *origem, size_t quantidade);

// Vista gravável do conteúdo de um bloco alocado, emprestada do gerenciador.
// A vista fica inválida após init, free ou defrag bem-sucedido e após a
// destruição do gerenciador. O chamador não libera seus bytes.
ErroMemoria memoria_vista_dados(GerenciadorMemoria *memoria, size_t id,
                               unsigned char **dados, size_t *tamanho);

// Inicialize resultado com {0} ou limpe-o antes de usar novamente.
// Os offsets anteriores deixam de identificar os blocos após a compactação.
ErroMemoria memoria_defrag(GerenciadorMemoria *memoria, OpcaoDefrag opcao,
                           ResultadoDesfragmentacao *resultado);
void resultado_desfragmentacao_limpar(ResultadoDesfragmentacao *resultado);

// resultado deve apontar para um objeto inicializado com {0} ou já limpo.
// Em caso de erro, resultado e estado lógico permanecem intactos.
ErroMemoria memoria_alloc(GerenciadorMemoria *memoria, size_t tamanho,
                          FitAlg algoritmo, ResultadoAlocacao *resultado);
void resultado_alocacao_limpar(ResultadoAlocacao *resultado);

ErroMemoria memoria_free_id(GerenciadorMemoria *memoria, size_t id);
ErroMemoria memoria_free_addr(GerenciadorMemoria *memoria, size_t endereco);

// Vista emprestada válida até a próxima mutação bem-sucedida ou destruição.
EstadoMemoria memoria_estado(const GerenciadorMemoria *memoria);
EstatisticasMemoria memoria_stats(const GerenciadorMemoria *memoria);

// Memento: cópia dos metadados (blocos, próximo ID e ponteiro do Next Fit).
// O conteúdo dos bytes da arena não é guardado.
typedef struct MementoMemoria MementoMemoria;

// Retorna NULL se não houver recursos. destruir aceita NULL.
MementoMemoria *memoria_salvar(const GerenciadorMemoria *memoria);
void memento_destruir(MementoMemoria *memento);
// Vista emprestada, válida enquanto o memento existir.
EstadoMemoria memento_estado(const MementoMemoria *memento);
// Mantém o mapeamento quando a capacidade é a mesma; senão abre ou fecha a
// arena. Em caso de falha preserva o estado atual.
ErroMemoria memoria_restaurar(GerenciadorMemoria *memoria, const MementoMemoria *memento,
                             DiagnosticoArena *diagnostico);

#endif
