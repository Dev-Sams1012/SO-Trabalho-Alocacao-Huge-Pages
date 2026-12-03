#include "visual.h"

#include <string.h>

#include "formatacao.h"

typedef struct {
    char simbolo;
    const char *nome;
    const char *cor;
    size_t ordem;
} Destaque;

static const char digitos_id[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

static size_t ordem_exame(const ResultadoAlocacao *a, size_t offset)
{
    for (size_t i = 0; i < a->quantidade_examinados; ++i) {
        if (a->buracos_examinados[i] == offset)
            return i + 1;
    }
    return 0;
}

static Destaque destacar(const ResultadoExecucao *r, BlocoMemoria bloco, bool antes)
{
    if (r && r->erro == MEM_OK) {
        switch (r->comando.tipo) {
        case COMANDO_ALLOC: {
            const ResultadoAlocacao *a = &r->detalhes.alocacao;
            if (antes && !bloco.esta_alocado) {
                size_t ordem = ordem_exame(a, bloco.inicio);
                if (bloco.inicio == a->buraco_escolhido)
                    return (Destaque){'!', "escolhido", "\033[33;1m", ordem};
                if (ordem > 0)
                    return (Destaque){':', "examinado", "\033[33m", ordem};
            }
            if (!antes && bloco.id == a->id)
                return (Destaque){'*', "novo", "\033[32;1m", 0};
            break;
        }
        case COMANDO_FREE_ID:
        case COMANDO_FREE_ADDR: {
            BlocoMemoria liberado = r->detalhes.liberacao;
            if (antes && bloco.id == liberado.id)
                return (Destaque){'x', "liberado", "\033[31;1m", 0};
            if (!antes && !bloco.esta_alocado && liberado.inicio >= bloco.inicio &&
                liberado.inicio - bloco.inicio < bloco.tamanho) {
                if (bloco.tamanho > liberado.tamanho)
                    return (Destaque){'+', "coalescido", "\033[35;1m", 0};
                return (Destaque){'x', "liberado", "\033[31;1m", 0};
            }
            break;
        }
        case COMANDO_DEFRAG: {
            const ResultadoDesfragmentacao *d = &r->detalhes.desfragmentacao;
            for (size_t i = 0; i < d->blocos_movidos; ++i) {
                if (bloco.id == d->ids_movidos[i])
                    return (Destaque){'~', "movido", "\033[36;1m", 0};
            }
            break;
        }
        default:
            break;
        }
    }

    if (!bloco.esta_alocado)
        return (Destaque){'.', "livre", "", 0};
    char id = bloco.id < sizeof digitos_id - 1 ? digitos_id[bloco.id] : '?';
    return (Destaque){id, "ocupado", "\033[34m", 0};
}

static const char *nome_backend(BackendArena backend)
{
    return backend == ARENA_HUGETLB_2MB ? "HugeTLB 2 MiB" : "normal";
}

void visual_texto_seguro(FILE *saida, const char *texto, size_t limite)
{
    // Mantém UTF-8, mas impede que nomes de arquivos e comandos produzam
    // sequências de controle no terminal.
    size_t i = 0;
    while (texto[i] && i < limite) {
        unsigned char c = (unsigned char)texto[i];
        size_t largura = c < 0x80 ? 1 : c < 0xc2 ? 0 : c < 0xe0 ? 2 :
                         c < 0xf0 ? 3 : c <= 0xf4 ? 4 : 0;
        if (largura > limite - i)
            break;

        bool valido = largura > 0;
        for (size_t j = 1; j < largura; ++j) {
            if (((unsigned char)texto[i + j] & 0xc0) != 0x80) {
                valido = false;
                break;
            }
        }
        if (!valido || c < 0x20 || c == 0x7f ||
            (c == 0xc2 && (unsigned char)texto[i + 1] < 0xa0)) {
            fputc('?', saida);
            i += valido ? largura : 1;
        } else {
            fwrite(texto + i, 1, largura, saida);
            i += largura;
        }
    }
    if (texto[i])
        fputs("…", saida);
}

void visual_diagnostico(FILE *saida, DiagnosticoSessao diagnostico, BackendArena backend)
{
    if (diagnostico.codigo == SESSAO_OK)
        return;
    if (diagnostico.linha)
        fprintf(saida, "Linha %zu: ", diagnostico.linha);

    switch (diagnostico.codigo) {
    case SESSAO_ARQUIVO: fputs("não foi possível abrir um roteiro regular.\n", saida); break;
    case SESSAO_LEITURA: fputs("falha de leitura do roteiro.\n", saida); break;
    case SESSAO_SINTAXE: {
        static const char *const motivos[] = {
            [SINTAXE_COMANDO_DESCONHECIDO] = "comando desconhecido",
            [SINTAXE_ARIDADE] = "quantidade de argumentos inválida",
            [SINTAXE_NUMERO_INVALIDO] = "número inválido",
            [SINTAXE_NUMERO_GRANDE] = "número fora do intervalo",
            [SINTAXE_ZERO] = "tamanho deve ser positivo",
            [SINTAXE_ALGORITMO] = "algoritmo desconhecido",
            [SINTAXE_OPCAO] = "opção de desfragmentação desconhecida",
        };
        fprintf(saida, "sintaxe inválida (%s).\n", motivos[diagnostico.sintaxe]);
        break;
    }
    case SESSAO_RECURSOS: fputs("faltaram recursos; sessão preservada.\n", saida); break;
    case SESSAO_REPLAY_DIVERGIU: fputs("replay divergiu; sessão preservada.\n", saida); break;
    case SESSAO_EXECUCAO: {
        ResultadoExecucao erro = {.erro = diagnostico.erro_memoria, .backend_solicitado = backend,
                                  .diagnostico_arena = diagnostico.arena};
        imprimir_resultado(saida, &erro);
        fputs("Sessão preservada.\n", saida);
        break;
    }
    case SESSAO_LIMITE: fputs("limite do roteiro.\n", saida); break;
    case SESSAO_OK: break;
    }
}

static void mapa(FILE *saida, EstadoMemoria estado, const ResultadoExecucao *ultimo,
                 size_t largura, bool antes, bool cores)
{
    fprintf(saida, "%s  [", antes ? "Antes " : "Depois");
    size_t bloco = 0;
    for (size_t coluna = 0; coluna < largura; ++coluna) {
        // Forma equivalente a total * coluna / largura que evita overflow.
        size_t total = estado.tamanho_total;
        size_t offset = total / largura * coluna + total % largura * coluna / largura;
        while (bloco + 1 < estado.quantidade_blocos &&
               offset >= estado.blocos[bloco + 1].inicio)
            ++bloco;
        Destaque d = destacar(ultimo, estado.blocos[bloco], antes);
        if (cores)
            fputs(d.cor, saida);
        fputc(d.simbolo, saida);
        if (cores && *d.cor)
            fputs("\033[0m", saida);
    }
    fprintf(saida, "] @%zu\n", estado.tamanho_total);
}

size_t visual_linhas_tabela(size_t linhas)
{
    if (linhas <= 17)
        return 1;
    return linhas - 17 < 12 ? linhas - 17 : 12;
}

static void tabela(FILE *saida, VisaoSessao visao, OpcoesVisuais opcoes)
{
    bool antes = opcoes.mostrar_antes && visao.anterior.tamanho_total > 0;
    EstadoMemoria estado = antes ? visao.anterior : visao.atual;
    size_t n = visual_linhas_tabela(opcoes.linhas);
    size_t primeira = opcoes.pagina;
    if (primeira >= estado.quantidade_blocos)
        primeira = estado.quantidade_blocos > n ? estado.quantidade_blocos - n : 0;
    fprintf(saida, "\nTabela %s | índice/ID · offset · tamanho · estado\n",
            antes ? "anterior" : "atual");

    for (size_t i = primeira; i < estado.quantidade_blocos && i - primeira < n; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        Destaque d = destacar(visao.ultimo, bloco, antes);
        fprintf(saida, "[%zu] ", i);
        if (bloco.esta_alocado)
            fprintf(saida, "id=%zu ", bloco.id);
        fprintf(saida, "@%zu +%zuB %s", bloco.inicio, bloco.tamanho, d.nome);
        if (d.ordem)
            fprintf(saida, " (exame #%zu)", d.ordem);
        fputc('\n', saida);
    }
}

static void ultimo_resultado(FILE *saida, VisaoSessao v, size_t colunas)
{
    if (!v.ultimo)
        return;

    fprintf(saida, "Linha %zu: ", v.linha_atual);
    visual_texto_seguro(saida, v.comando_atual, colunas - 18);
    fputc('\n', saida);

    const ResultadoExecucao *r = v.ultimo;
    if (r->erro == MEM_OK && r->comando.tipo == COMANDO_ARENA) {
        fputs("Consulte os dados da arena acima.\n", saida);
    } else if (r->erro == MEM_OK && r->comando.tipo == COMANDO_BLOCOS) {
        if (r->comando.dados.primeiro_bloco >= v.atual.quantidade_blocos)
            fputs("Nenhum bloco a partir desse índice.\n", saida);
        else
            fprintf(saida, "Consulta a partir do índice %zu.\n", r->comando.dados.primeiro_bloco);
    } else {
        imprimir_resultado(saida, r);
    }

    if (r->erro != MEM_OK) {
        fputs("Estado da memória preservado.\n", saida);
    } else if (r->comando.tipo == COMANDO_ALLOC) {
        const ResultadoAlocacao *a = &r->detalhes.alocacao;
        fprintf(saida, "Escolhido @%zu | %zu examinado(s):", a->buraco_escolhido,
                a->quantidade_examinados);
        size_t limite = colunas < 65 ? 2 : 4;
        for (size_t i = 0; i < a->quantidade_examinados && i < limite; ++i)
            fprintf(saida, " @%zu", a->buracos_examinados[i]);
        if (a->quantidade_examinados > limite)
            fputs(" … [v: detalhes]", saida);
        fputc('\n', saida);
    }
}

void visual_desenhar(FILE *saida, const SessaoSimulacao *sessao, OpcoesVisuais opcoes)
{
    VisaoSessao v = sessao_visao(sessao);
    fprintf(saida, "Simulador de Alocação de Memória | %s\n", nome_backend(v.backend));
    fprintf(saida, "Passo %zu/%zu | %s | ", v.passo, v.total,
            opcoes.reproduzindo ? "reproduzindo" : "pausado");
    visual_texto_seguro(saida, v.caminho ? v.caminho : "(sem roteiro)",
                       opcoes.colunas > 30 ? opcoes.colunas - 30 : 12);
    fputc('\n', saida);
    fputs("l/→ avançar  h/← voltar  p/space pausar/reproduzir  r reiniciar\n"
          "o abrir  v alternar tabela  [/] páginas  ? ajuda  q sair\n", saida);

    if (opcoes.colunas < 36 || opcoes.linhas < 12) {
        fputs("Amplie o terminal para ver o layout.\n", saida);
        return;
    }

    InfoArena info;
    EvidenciaArena evidencia = {0};
    ErroMemoria verificacao = sessao_info_arena(sessao, &info, &evidencia);
    if (verificacao == MEM_NAO_INICIALIZADA) {
        fputs("Arena ainda não inicializada.\n", saida);
    } else {
        fprintf(saida, "Lógico: %zu B | mapeado: %zu B | página: %zu B\n",
                info.capacidade_logica, info.comprimento_mapeado, info.tamanho_pagina);
        if (verificacao == MEM_OK && (evidencia.campos & SMAPS_VMFLAGS))
            fprintf(saida, "smaps observado: ht=%d nh=%d\n", evidencia.hugetlb, evidencia.sem_thp);
        else
            fputs("Tipo efetivo não verificado em smaps.\n", saida);
    }

    ultimo_resultado(saida, v, opcoes.colunas);
    if (!v.atual.tamanho_total)
        return;

    size_t largura = opcoes.colunas > 24 ? opcoes.colunas - 24 : 12;
    if (largura > 96)
        largura = 96;
    if (v.anterior.tamanho_total && v.ultimo && v.ultimo->erro == MEM_OK &&
        (v.ultimo->comando.tipo == COMANDO_ALLOC || v.ultimo->comando.tipo == COMANDO_FREE_ID ||
         v.ultimo->comando.tipo == COMANDO_FREE_ADDR || v.ultimo->comando.tipo == COMANDO_DEFRAG))
        mapa(saida, v.anterior, v.ultimo, largura, true, opcoes.cores);
    mapa(saida, v.atual, v.ultimo, largura, false, opcoes.cores);
    fputs("@0 à esquerda · . livre · ID ocupado\n"
          "! escolhido : examinado * novo x liberado + coalescido ~ movido\n", saida);
    EstatisticasMemoria s = v.estatisticas;
    fprintf(saida, "Ocupado %zu B | Livre %zu B | Uso %.2f%%\n"
                   "Buracos %zu | Maior %zu B | Next Fit @%zu\n",
            s.memoria_ocupada, s.memoria_livre, s.percentual_uso,
            s.quantidade_buracos, s.maior_buraco, v.atual.ponteiro_next_fit);
    tabela(saida, v, opcoes);
}
