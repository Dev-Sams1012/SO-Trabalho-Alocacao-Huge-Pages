#ifndef GERENCIADOR_MEMORIA_H
#define GERENCIADOR_MEMORIA_H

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

// criar retorna NULL se não houver recursos. As operações exigem um gerenciador
// válido. destruir aceita NULL.
GerenciadorMemoria *memoria_criar(void);
void memoria_destruir(GerenciadorMemoria *memoria);

ErroMemoria memoria_init(GerenciadorMemoria *memoria, size_t tamanho);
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

#endif
