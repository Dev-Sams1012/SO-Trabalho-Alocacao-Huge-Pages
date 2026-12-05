#include "sessao.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "roteiro.h"

typedef struct {
    Comando comando;
    char *texto;
    size_t linha;
} PassoRoteiro;

// Histórico: o estado antes do passo e o que o passo produziu.
typedef struct {
    MementoMemoria *antes;
    ResultadoExecucao resultado;
} RegistroPasso;

typedef struct {
    PassoRoteiro *passos;
    size_t total;
    size_t capacidade;
    char *caminho;
    bool usa_next_fit;
} RoteiroSessao;

struct SessaoSimulacao {
    BackendArena backend;
    RoteiroSessao roteiro;
    RegistroPasso *historico; // um registro por passo do roteiro
    size_t posicao;
    GerenciadorMemoria *memoria;
};

static char *copiar_texto(TrechoTexto texto)
{
    if (texto.tamanho == SIZE_MAX)
        return NULL;
    char *copia = malloc(texto.tamanho + 1);
    if (copia) {
        memcpy(copia, texto.dados, texto.tamanho);
        copia[texto.tamanho] = '\0';
    }
    return copia;
}

static void limpar_roteiro(RoteiroSessao *roteiro)
{
    for (size_t i = 0; i < roteiro->total; ++i)
        free(roteiro->passos[i].texto);
    free(roteiro->passos);
    free(roteiro->caminho);
    *roteiro = (RoteiroSessao){0};
}

static bool registrar_passo(RoteiroSessao *roteiro, Comando comando, TrechoTexto texto,
                            size_t linha)
{
    if (roteiro->total == roteiro->capacidade) {
        size_t limite = SIZE_MAX / sizeof *roteiro->passos;
        if (roteiro->capacidade == limite)
            return false;

        size_t capacidade = roteiro->capacidade == 0 ? 16 : roteiro->capacidade * 2;
        if (capacidade > limite)
            capacidade = limite;

        PassoRoteiro *novos = realloc(roteiro->passos, capacidade * sizeof *novos);
        if (!novos)
            return false;
        roteiro->passos = novos;
        roteiro->capacidade = capacidade;
    }

    char *copia = copiar_texto(texto);
    if (!copia)
        return false;
    if (comando.tipo == COMANDO_ALLOC && comando.dados.alocacao.algoritmo == FIT_NEXT)
        roteiro->usa_next_fit = true;
    roteiro->passos[roteiro->total++] = (PassoRoteiro){.comando = comando, .texto = copia,
                                                      .linha = linha};
    return true;
}

static DiagnosticoSessao ler_roteiro(FILE *arquivo, RoteiroSessao *roteiro)
{
    DiagnosticoSessao diagnostico = {0};
    LeitorRoteiro leitor = {0};
    TrechoTexto linha;
    LeituraRoteiro leitura;
    while ((leitura = roteiro_ler_linha(&leitor, arquivo, &linha)) == ROTEIRO_LINHA) {
        linha = aparar(linha);
        Comando comando;
        DiagnosticoSintaxe sintaxe = interpretar_linha(linha, &comando);
        if (sintaxe.codigo == SINTAXE_IGNORADA)
            continue;
        if (sintaxe.codigo != SINTAXE_OK) {
            diagnostico = (DiagnosticoSessao){.codigo = SESSAO_SINTAXE,
                .linha = leitor.numero_linha, .sintaxe = sintaxe.codigo};
            break;
        }
        if (comando.tipo == COMANDO_SHOW || comando.tipo == COMANDO_STATS)
            continue;
        if (!registrar_passo(roteiro, comando, linha, leitor.numero_linha)) {
            diagnostico = (DiagnosticoSessao){.codigo = SESSAO_RECURSOS,
                .linha = leitor.numero_linha};
            break;
        }
    }

    if (leitura == ROTEIRO_ERRO)
        diagnostico = (DiagnosticoSessao){.codigo = SESSAO_LEITURA,
            .linha = leitor.numero_linha + 1};
    roteiro_limpar(&leitor);
    return diagnostico;
}

// Descarta os registros a partir de `destino`.
static void descartar_historico(SessaoSimulacao *sessao, size_t destino)
{
    while (sessao->posicao > destino) {
        RegistroPasso *registro = &sessao->historico[--sessao->posicao];
        resultado_execucao_limpar(&registro->resultado);
        memento_destruir(registro->antes);
        *registro = (RegistroPasso){0};
    }
}

SessaoSimulacao *sessao_criar(BackendArena backend)
{
    SessaoSimulacao *sessao = malloc(sizeof *sessao);
    if (!sessao)
        return NULL;

    GerenciadorMemoria *memoria = memoria_criar();
    if (!memoria) {
        free(sessao);
        return NULL;
    }
    *sessao = (SessaoSimulacao){.backend = backend, .memoria = memoria};
    return sessao;
}

void sessao_destruir(SessaoSimulacao *sessao)
{
    if (sessao) {
        descartar_historico(sessao, 0);
        free(sessao->historico);
        memoria_destruir(sessao->memoria);
        limpar_roteiro(&sessao->roteiro);
        free(sessao);
    }
}

DiagnosticoSessao sessao_carregar(SessaoSimulacao *sessao, const char *caminho)
{
    struct stat informacao;
    if (stat(caminho, &informacao) != 0 || !S_ISREG(informacao.st_mode))
        return (DiagnosticoSessao){.codigo = SESSAO_ARQUIVO};

    FILE *arquivo = fopen(caminho, "r");
    if (!arquivo)
        return (DiagnosticoSessao){.codigo = SESSAO_ARQUIVO};

    RoteiroSessao candidato = {0};
    DiagnosticoSessao diagnostico = ler_roteiro(arquivo, &candidato);
    if (fclose(arquivo) != 0 && diagnostico.codigo == SESSAO_OK)
        diagnostico.codigo = SESSAO_LEITURA;

    RegistroPasso *historico = NULL;
    if (diagnostico.codigo == SESSAO_OK) {
        candidato.caminho = copiar_texto((TrechoTexto){caminho, strlen(caminho)});
        historico = calloc(candidato.total ? candidato.total : 1, sizeof *historico);
        if (!candidato.caminho || !historico)
            diagnostico.codigo = SESSAO_RECURSOS;
        else
            diagnostico = sessao_reiniciar(sessao);
    }

    if (diagnostico.codigo == SESSAO_OK) {
        limpar_roteiro(&sessao->roteiro);
        free(sessao->historico);
        sessao->roteiro = candidato;
        sessao->historico = historico;
    } else {
        limpar_roteiro(&candidato);
        free(historico);
    }
    return diagnostico;
}

static bool falha_infraestrutura(const ResultadoExecucao *r)
{
    return r->erro == MEM_SEM_RECURSOS || r->erro == MEM_FALHA_ARENA ||
           r->erro == MEM_BACKEND_INVALIDO || r->erro == MEM_ESTADO_INVALIDO ||
           (r->erro == MEM_OVERFLOW && r->comando.tipo != COMANDO_INIT);
}

static DiagnosticoSessao erro_execucao(const PassoRoteiro *passo, const ResultadoExecucao *r)
{
    return (DiagnosticoSessao){.codigo = SESSAO_EXECUCAO, .linha = passo->linha,
        .erro_memoria = r->erro, .arena = r->diagnostico_arena};
}

DiagnosticoSessao sessao_avancar(SessaoSimulacao *sessao)
{
    if (sessao->posicao == sessao->roteiro.total)
        return (DiagnosticoSessao){.codigo = SESSAO_LIMITE};

    const PassoRoteiro *passo = &sessao->roteiro.passos[sessao->posicao];
    // Snapshot antes de executar: é o que sessao_voltar vai restaurar.
    MementoMemoria *antes = memoria_salvar(sessao->memoria);
    if (!antes)
        return (DiagnosticoSessao){.codigo = SESSAO_RECURSOS, .linha = passo->linha};

    ResultadoExecucao resultado = executar_comando(sessao->memoria, passo->comando,
                                                    sessao->backend);
    if (falha_infraestrutura(&resultado)) {
        DiagnosticoSessao erro = erro_execucao(passo, &resultado);
        resultado_execucao_limpar(&resultado);
        memento_destruir(antes);
        return erro;
    }

    sessao->historico[sessao->posicao++] =
        (RegistroPasso){.antes = antes, .resultado = resultado};
    return (DiagnosticoSessao){0};
}

// Restaura o estado anterior ao passo `destino` sem reexecutar comandos.
static DiagnosticoSessao restaurar(SessaoSimulacao *sessao, size_t destino)
{
    DiagnosticoArena arena = {0};
    ErroMemoria erro = memoria_restaurar(sessao->memoria, sessao->historico[destino].antes,
                                         &arena);
    if (erro != MEM_OK)
        return (DiagnosticoSessao){
            .codigo = erro == MEM_SEM_RECURSOS ? SESSAO_RECURSOS : SESSAO_EXECUCAO,
            .linha = sessao->roteiro.passos[destino].linha,
            .erro_memoria = erro, .arena = arena};

    descartar_historico(sessao, destino);

    // Consultas emprestam o vetor do gerenciador, que acabou de ser trocado.
    if (destino > 0) {
        ResultadoExecucao *r = &sessao->historico[destino - 1].resultado;
        TipoComando tipo = r->comando.tipo;
        if (r->erro == MEM_OK && (tipo == COMANDO_SHOW || tipo == COMANDO_STATS ||
                                  tipo == COMANDO_BLOCOS))
            r->detalhes.consulta.estado = memoria_estado(sessao->memoria);
    }
    return (DiagnosticoSessao){0};
}

DiagnosticoSessao sessao_voltar(SessaoSimulacao *sessao)
{
    if (sessao->posicao == 0)
        return (DiagnosticoSessao){.codigo = SESSAO_LIMITE};
    return restaurar(sessao, sessao->posicao - 1);
}

DiagnosticoSessao sessao_reiniciar(SessaoSimulacao *sessao)
{
    if (sessao->posicao == 0)
        return (DiagnosticoSessao){0};
    return restaurar(sessao, 0);
}

VisaoSessao sessao_visao(const SessaoSimulacao *sessao)
{
    size_t posicao = sessao->posicao;
    const RoteiroSessao *roteiro = &sessao->roteiro;
    const PassoRoteiro *atual = posicao > 0 ? &roteiro->passos[posicao - 1] : NULL;
    const RegistroPasso *registro = atual ? &sessao->historico[posicao - 1] : NULL;
    return (VisaoSessao){
        .backend = sessao->backend, .caminho = roteiro->caminho,
        .passo = posicao, .total = roteiro->total,
        .comando_atual = atual ? atual->texto : NULL,
        .linha_atual = atual ? atual->linha : 0,
        .proximo_comando = posicao < roteiro->total ? roteiro->passos[posicao].texto : NULL,
        .ultimo = registro ? &registro->resultado : NULL,
        .atual = memoria_estado(sessao->memoria),
        .anterior = registro ? memento_estado(registro->antes) : (EstadoMemoria){0},
        .estatisticas = memoria_stats(sessao->memoria),
        .usa_next_fit = roteiro->usa_next_fit,
    };
}

ErroMemoria sessao_info_arena(const SessaoSimulacao *sessao, InfoArena *info,
                             EvidenciaArena *evidencia)
{
    ErroMemoria erro = memoria_info_arena(sessao->memoria, info);
    return erro == MEM_OK ? memoria_inspecionar_arena(sessao->memoria, evidencia) : erro;
}
