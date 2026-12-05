#include "visual.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "formatacao.h"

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

/* ------------------------------------------------------------------------
 * Tela: grade de células. Tudo é desenhado nela e emitido de uma vez.
 * ------------------------------------------------------------------------ */

enum { MAX_COLUNAS = 240, MAX_LINHAS = 100, MIN_COLUNAS = 60, MIN_LINHAS = 20 };

// Cores da paleta de 256 cores do terminal (0 = cor padrão).
enum {
    COR_PADRAO = 0, COR_TEXTO_ESCURO = 234, COR_TEXTO_CLARO = 255,
    COR_ALOCADO_A = 26, COR_ALOCADO_B = 67, COR_LIVRE = 237, COR_TEXTO_LIVRE = 247,
    COR_EXAMINADO = 220, COR_ESCOLHIDO = 34, COR_NOVO = 47, COR_LIBERADO = 160,
    COR_COALESCIDO = 141, COR_MOVIDO = 44, COR_PONTEIRO = 214,
    COR_SUCESSO = 40, COR_ERRO = 196, COR_REGUA = 244
};

enum { ATR_NEGRITO = 1, ATR_FRACO = 2, ATR_INVERSO = 4 };

typedef struct {
    unsigned char frente;
    unsigned char fundo;
    unsigned char atributos;
} Estilo;

typedef struct {
    char glifo[5];
    Estilo estilo;
} Celula;

typedef struct {
    Celula *celulas;
    size_t colunas;
    size_t linhas;
} Tela;

static const Estilo normal = {0};
static const Estilo negrito = {.atributos = ATR_NEGRITO};
static const Estilo fraco = {.atributos = ATR_FRACO};

static Estilo cor(unsigned char frente)
{
    return (Estilo){.frente = frente};
}

static size_t largura_glifo(const char *texto)
{
    unsigned char c = (unsigned char)*texto;
    size_t n = c < 0x80 ? 1 : c < 0xc2 ? 0 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : c <= 0xf4 ? 4 : 0;
    for (size_t i = 1; i < n; ++i) {
        if (((unsigned char)texto[i] & 0xc0) != 0x80)
            return 0;
    }
    return n;
}

// Quantidade de colunas ocupadas (um caractere por coluna).
static size_t colunas_texto(const char *texto)
{
    size_t n = 0;
    for (; *texto; ++texto) {
        if (((unsigned char)*texto & 0xc0) != 0x80)
            ++n;
    }
    return n;
}

static void por_glifo(Tela *tela, size_t x, size_t y, const char *glifo, size_t bytes,
                      Estilo estilo)
{
    if (x >= tela->colunas || y >= tela->linhas)
        return;
    Celula *celula = &tela->celulas[y * tela->colunas + x];
    memcpy(celula->glifo, glifo, bytes);
    celula->glifo[bytes] = '\0';
    celula->estilo = estilo;
}

// Escreve até `limite` colunas e retorna quantas usou. Controles viram '?'.
static size_t escrever(Tela *tela, size_t x, size_t y, size_t limite, Estilo estilo,
                       const char *texto)
{
    size_t usadas = 0;
    while (*texto && usadas < limite) {
        size_t bytes = largura_glifo(texto);
        unsigned char c = (unsigned char)*texto;
        bool controle = bytes == 0 || c < 0x20 || c == 0x7f ||
                        (c == 0xc2 && (unsigned char)texto[1] < 0xa0);
        if (controle)
            por_glifo(tela, x + usadas, y, "?", 1, estilo);
        else
            por_glifo(tela, x + usadas, y, texto, bytes, estilo);
        texto += bytes ? bytes : 1;
        ++usadas;
    }
    return usadas;
}

static size_t escreverf(Tela *tela, size_t x, size_t y, size_t limite, Estilo estilo,
                        const char *formato, ...)
{
    char texto[1024];
    va_list argumentos;
    va_start(argumentos, formato);
    vsnprintf(texto, sizeof texto, formato, argumentos);
    va_end(argumentos);
    return escrever(tela, x, y, limite, estilo, texto);
}

// Quebra o texto em palavras; retorna quantas linhas usou.
static size_t paragrafo(Tela *tela, size_t x, size_t y, size_t largura, size_t max_linhas,
                        Estilo estilo, const char *texto)
{
    size_t linha = 0;
    while (*texto && linha < max_linhas && largura > 0) {
        const char *p = texto, *quebra = NULL;
        size_t n = 0;
        while (*p && *p != '\n' && n < largura) {
            if (*p == ' ')
                quebra = p;
            size_t bytes = largura_glifo(p);
            p += bytes ? bytes : 1;
            ++n;
        }
        if (*p && *p != '\n' && *p != ' ' && quebra)
            p = quebra;

        char pedaco[1024];
        size_t bytes = (size_t)(p - texto);
        if (bytes >= sizeof pedaco)
            bytes = sizeof pedaco - 1;
        memcpy(pedaco, texto, bytes);
        pedaco[bytes] = '\0';
        escrever(tela, x, y + linha, largura, estilo, pedaco);
        ++linha;
        texto = p;
        while (*texto == ' ' || *texto == '\n')
            ++texto;
    }
    return linha;
}

static void repetir(Tela *tela, size_t x, size_t y, size_t n, const char *glifo, Estilo estilo)
{
    for (size_t i = 0; i < n; ++i)
        por_glifo(tela, x + i, y, glifo, strlen(glifo), estilo);
}

static void caixa(Tela *tela, size_t x, size_t y, size_t largura, size_t altura,
                  const char *titulo)
{
    if (largura < 2 || altura < 2)
        return;
    repetir(tela, x + 1, y, largura - 2, "─", normal);
    repetir(tela, x + 1, y + altura - 1, largura - 2, "─", normal);
    for (size_t i = 1; i + 1 < altura; ++i) {
        repetir(tela, x, y + i, 1, "│", normal);
        repetir(tela, x + largura - 1, y + i, 1, "│", normal);
    }
    repetir(tela, x, y, 1, "╭", normal);
    repetir(tela, x + largura - 1, y, 1, "╮", normal);
    repetir(tela, x, y + altura - 1, 1, "╰", normal);
    repetir(tela, x + largura - 1, y + altura - 1, 1, "╯", normal);
    if (titulo)
        escrever(tela, x + 1, y, largura - 2, negrito, titulo);
}

static void emitir(FILE *saida, const Tela *tela, bool cores)
{
    for (size_t y = 0; y < tela->linhas; ++y) {
        const Celula *linha = &tela->celulas[y * tela->colunas];
        size_t fim = tela->colunas;
        while (fim > 0 && strcmp(linha[fim - 1].glifo, " ") == 0 &&
               (!cores || (!linha[fim - 1].estilo.fundo && !linha[fim - 1].estilo.atributos)))
            --fim;

        Estilo atual = {0};
        for (size_t x = 0; x < fim; ++x) {
            Estilo e = linha[x].estilo;
            if (cores && (e.frente != atual.frente || e.fundo != atual.fundo ||
                          e.atributos != atual.atributos)) {
                fputs("\033[0", saida);
                if (e.atributos & ATR_NEGRITO)
                    fputs(";1", saida);
                if (e.atributos & ATR_FRACO)
                    fputs(";2", saida);
                if (e.atributos & ATR_INVERSO)
                    fputs(";7", saida);
                if (e.frente)
                    fprintf(saida, ";38;5;%u", e.frente);
                if (e.fundo)
                    fprintf(saida, ";48;5;%u", e.fundo);
                fputc('m', saida);
                atual = e;
            }
            fputs(linha[x].glifo, saida);
        }
        if (cores)
            fputs("\033[0m", saida);
        if (y + 1 < tela->linhas)
            fputc('\n', saida);
    }
}

/* ------------------------------------------------------------------------
 * Destaques: o que mudou no passo.
 * ------------------------------------------------------------------------ */

typedef enum {
    DESTAQUE_NENHUM, DESTAQUE_EXAMINADO, DESTAQUE_ESCOLHIDO, DESTAQUE_NOVO,
    DESTAQUE_LIBERADO, DESTAQUE_COALESCIDO, DESTAQUE_MOVIDO
} TipoDestaque;

typedef struct {
    TipoDestaque tipo;
    size_t ordem; // ordem de exame na busca (0 = não examinado)
} Destaque;

static const struct {
    const char *nome;
    unsigned char cor;
} destaques[] = {
    [DESTAQUE_NENHUM] = {"", COR_PADRAO},
    [DESTAQUE_EXAMINADO] = {"examinado", COR_EXAMINADO},
    [DESTAQUE_ESCOLHIDO] = {"escolhido", COR_ESCOLHIDO},
    [DESTAQUE_NOVO] = {"novo", COR_NOVO},
    [DESTAQUE_LIBERADO] = {"liberado", COR_LIBERADO},
    [DESTAQUE_COALESCIDO] = {"coalescido", COR_COALESCIDO},
    [DESTAQUE_MOVIDO] = {"movido", COR_MOVIDO},
};

static bool mutacao(const ResultadoExecucao *r)
{
    return r && r->erro == MEM_OK &&
           (r->comando.tipo == COMANDO_ALLOC || r->comando.tipo == COMANDO_FREE_ID ||
            r->comando.tipo == COMANDO_FREE_ADDR || r->comando.tipo == COMANDO_DEFRAG);
}

static Destaque destacar(const ResultadoExecucao *r, BlocoMemoria bloco, bool antes)
{
    Destaque d = {0};
    if (!mutacao(r))
        return d;

    if (r->comando.tipo == COMANDO_ALLOC) {
        const ResultadoAlocacao *a = &r->detalhes.alocacao;
        if (antes && !bloco.esta_alocado) {
            for (size_t i = 0; i < a->quantidade_examinados; ++i) {
                if (a->buracos_examinados[i] == bloco.inicio) {
                    d.ordem = i + 1;
                    d.tipo = bloco.inicio == a->buraco_escolhido ? DESTAQUE_ESCOLHIDO
                                                                 : DESTAQUE_EXAMINADO;
                    break;
                }
            }
        } else if (!antes && bloco.esta_alocado && bloco.id == a->id) {
            d.tipo = DESTAQUE_NOVO;
        }
    } else if (r->comando.tipo == COMANDO_DEFRAG) {
        const ResultadoDesfragmentacao *f = &r->detalhes.desfragmentacao;
        for (size_t i = 0; bloco.esta_alocado && i < f->blocos_movidos; ++i) {
            if (f->ids_movidos[i] == bloco.id) {
                d.tipo = DESTAQUE_MOVIDO;
                break;
            }
        }
    } else {
        BlocoMemoria liberado = r->detalhes.liberacao;
        if (antes && bloco.esta_alocado && bloco.id == liberado.id) {
            d.tipo = DESTAQUE_LIBERADO;
        } else if (!antes && !bloco.esta_alocado && liberado.inicio >= bloco.inicio &&
                   liberado.inicio - bloco.inicio < bloco.tamanho) {
            d.tipo = bloco.tamanho > liberado.tamanho ? DESTAQUE_COALESCIDO : DESTAQUE_LIBERADO;
        }
    }
    return d;
}

static const BlocoMemoria *buscar_id(EstadoMemoria estado, size_t id)
{
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        if (estado.blocos[i].esta_alocado && estado.blocos[i].id == id)
            return &estado.blocos[i];
    }
    return NULL;
}

/* ------------------------------------------------------------------------
 * Observações do passo.
 * ------------------------------------------------------------------------ */

enum { MAX_OBSERVACOES = 8, TAMANHO_OBSERVACAO = 256 };

typedef struct {
    char texto[MAX_OBSERVACOES][TAMANHO_OBSERVACAO];
    size_t total;
} Observacoes;

static void observar(Observacoes *o, const char *formato, ...)
{
    if (o->total == MAX_OBSERVACOES)
        return;
    va_list argumentos;
    va_start(argumentos, formato);
    vsnprintf(o->texto[o->total++], TAMANHO_OBSERVACAO, formato, argumentos);
    va_end(argumentos);
}

static void observar_alocacao(Observacoes *o, const VisaoSessao *v)
{
    static const char *const nomes[] = {
        [FIT_FIRST] = "First Fit", [FIT_BEST] = "Best Fit",
        [FIT_WORST] = "Worst Fit", [FIT_NEXT] = "Next Fit"
    };
    const ResultadoAlocacao *a = &v->ultimo->detalhes.alocacao;
    FitAlg algoritmo = v->ultimo->comando.dados.alocacao.algoritmo;

    char lista[160] = "";
    size_t usados = 0, bloco = 0;
    for (size_t i = 0; i < a->quantidade_examinados && usados + 48 < sizeof lista; ++i) {
        // Os buracos podem ser examinados fora de ordem (Next Fit dá a volta).
        for (bloco = 0; bloco < v->anterior.quantidade_blocos; ++bloco) {
            if (v->anterior.blocos[bloco].inicio == a->buracos_examinados[i])
                break;
        }
        if (bloco == v->anterior.quantidade_blocos)
            continue;
        usados += (size_t)snprintf(lista + usados, sizeof lista - usados, "%s@%zu (+%zu)",
                                   i ? ", " : "", a->buracos_examinados[i],
                                   v->anterior.blocos[bloco].tamanho);
        if (i + 1 < a->quantidade_examinados && usados + 48 >= sizeof lista)
            snprintf(lista + usados, sizeof lista - usados, ", …");
    }
    observar(o, "%s: %zu buraco(s) examinado(s): %s", nomes[algoritmo],
             a->quantidade_examinados, lista);
    if (algoritmo == FIT_NEXT)
        observar(o, "Next Fit partiu do ponteiro em @%zu e agora aponta para @%zu",
                 v->anterior.ponteiro_next_fit, v->atual.ponteiro_next_fit);

    char sobra[64] = "";
    for (size_t i = 0; i < v->atual.quantidade_blocos; ++i) {
        BlocoMemoria b = v->atual.blocos[i];
        if (!b.esta_alocado && b.inicio == a->inicio + a->tamanho)
            snprintf(sobra, sizeof sobra, "; sobra livre @%zu (+%zu)", b.inicio, b.tamanho);
    }
    observar(o, "bloco %zu criado em @%zu (+%zu)%s", a->id, a->inicio, a->tamanho, sobra);
}

static void observar_liberacao(Observacoes *o, const VisaoSessao *v)
{
    BlocoMemoria l = v->ultimo->detalhes.liberacao;
    observar(o, "bloco %zu liberado: @%zu (+%zu)", l.id, l.inicio, l.tamanho);
    for (size_t i = 0; i < v->atual.quantidade_blocos; ++i) {
        BlocoMemoria b = v->atual.blocos[i];
        if (destacar(v->ultimo, b, false).tipo != DESTAQUE_COALESCIDO)
            continue;
        size_t trechos = 0;
        for (size_t j = 0; j < v->anterior.quantidade_blocos; ++j) {
            size_t inicio = v->anterior.blocos[j].inicio;
            if (inicio >= b.inicio && inicio - b.inicio < b.tamanho)
                ++trechos;
        }
        observar(o, "coalescência: %zu trechos unidos em @%zu (+%zu)", trechos,
                 b.inicio, b.tamanho);
        return;
    }
    observar(o, "sem buracos vizinhos: não houve coalescência");
}

static void observar_defrag(Observacoes *o, const VisaoSessao *v, bool next_fit)
{
    const ResultadoDesfragmentacao *f = &v->ultimo->detalhes.desfragmentacao;
    if (f->blocos_movidos == 0)
        observar(o, "nenhum bloco precisou ser movido");
    observar(o, "%zu bloco(s) movido(s), %zu bytes deslocados", f->blocos_movidos,
             f->memoria_deslocada);
    if (next_fit)
        observar(o, "ponteiro Next Fit reiniciado em @0");
    for (size_t i = 0; i < f->blocos_movidos; ++i) {
        const BlocoMemoria *de = buscar_id(v->anterior, f->ids_movidos[i]);
        const BlocoMemoria *para = buscar_id(v->atual, f->ids_movidos[i]);
        if (de && para)
            observar(o, "bloco %zu: @%zu → @%zu", de->id, de->inicio, para->inicio);
    }
}

// Texto que a CLI imprimiria para o resultado, sem o prefixo "Erro: ".
static void mensagem_resultado(const ResultadoExecucao *r, char *texto, size_t capacidade)
{
    texto[0] = '\0';
    FILE *arquivo = tmpfile();
    if (!arquivo)
        return;
    imprimir_resultado(arquivo, r);
    rewind(arquivo);
    size_t n = fread(texto, 1, capacidade - 1, arquivo);
    texto[n] = '\0';
    fclose(arquivo);
    while (n > 0 && texto[n - 1] == '\n')
        texto[--n] = '\0';
    if (strncmp(texto, "Erro: ", 6) == 0)
        memmove(texto, texto + 6, strlen(texto + 6) + 1);
}

/* ------------------------------------------------------------------------
 * Mapa de memória: blocos coloridos, proporcionais ao tamanho.
 * ------------------------------------------------------------------------ */

// Distribui as colunas proporcionalmente; todo bloco ganha ao menos uma
// quando há colunas para todos. `larguras` tem um elemento por bloco.
static void distribuir_larguras(EstadoMemoria estado, size_t largura, size_t *larguras)
{
    size_t n = estado.quantidade_blocos;
    size_t minimo = n <= largura ? 1 : 0;
    double escala = (double)largura / (double)estado.tamanho_total;
    size_t soma = 0;
    for (size_t i = 0; i < n; ++i) {
        larguras[i] = (size_t)((double)estado.blocos[i].tamanho * escala);
        if (larguras[i] < minimo)
            larguras[i] = minimo;
        soma += larguras[i];
    }
    while (soma != largura) {
        bool falta = soma < largura;
        size_t escolhido = n;
        double melhor = 0;
        for (size_t i = 0; i < n; ++i) {
            if (!falta && larguras[i] <= minimo)
                continue;
            double resto = (double)estado.blocos[i].tamanho * escala - (double)larguras[i];
            if (!falta)
                resto = -resto;
            if (escolhido == n || resto > melhor) {
                escolhido = i;
                melhor = resto;
            }
        }
        if (escolhido == n)
            break;
        if (falta) {
            ++larguras[escolhido];
            ++soma;
        } else {
            --larguras[escolhido];
            --soma;
        }
    }
}

static void centralizado(Tela *tela, size_t x, size_t y, size_t largura, Estilo estilo,
                         const char *longo, const char *curto)
{
    if (largura < 2)
        return;
    const char *texto = colunas_texto(longo) <= largura ? longo : curto;
    size_t n = colunas_texto(texto);
    if (n <= largura)
        escrever(tela, x + (largura - n) / 2, y, n, estilo, texto);
}

typedef struct {
    bool ponteiro; // linha do marcador do Next Fit
    size_t altura_bloco; // 1 ou 3
    bool escala;
} FormatoMapa;

static bool tem_ordem(const ResultadoExecucao *r, bool antes)
{
    return antes && mutacao(r) && r->comando.tipo == COMANDO_ALLOC;
}

static size_t altura_mapa(const ResultadoExecucao *r, bool antes, FormatoMapa f)
{
    return 1 + f.ponteiro + tem_ordem(r, antes) + f.altura_bloco + (f.escala ? 2 : 0);
}

static void titulo_mapa(const VisaoSessao *v, bool antes, char *titulo, size_t capacidade)
{
    static const char *const algoritmos[] = {"First Fit", "Best Fit", "Worst Fit", "Next Fit"};
    const ResultadoExecucao *r = v->ultimo;
    if (!mutacao(r)) {
        snprintf(titulo, capacidade, "Estado atual");
    } else if (r->comando.tipo == COMANDO_ALLOC) {
        if (antes)
            snprintf(titulo, capacidade, "Antes · busca %s",
                     algoritmos[r->comando.dados.alocacao.algoritmo]);
        else
            snprintf(titulo, capacidade, "Depois · bloco %zu alocado", r->detalhes.alocacao.id);
    } else if (r->comando.tipo == COMANDO_DEFRAG) {
        snprintf(titulo, capacidade, antes ? "Antes · desfragmentação"
                                           : "Depois · memória compactada");
    } else {
        bool uniu = false;
        for (size_t i = 0; i < v->atual.quantidade_blocos; ++i)
            uniu = uniu || destacar(r, v->atual.blocos[i], false).tipo == DESTAQUE_COALESCIDO;
        snprintf(titulo, capacidade, antes ? "Antes · bloco a liberar"
                 : uniu ? "Depois · buracos vizinhos unidos" : "Depois · bloco virou buraco");
    }
}

static void desenhar_mapa(Tela *tela, size_t x, size_t y, size_t largura,
                          const VisaoSessao *v, bool antes, FormatoMapa formato)
{
    EstadoMemoria estado = antes ? v->anterior : v->atual;
    char titulo[128];
    titulo_mapa(v, antes, titulo, sizeof titulo);
    size_t usado = escrever(tela, x, y, largura, negrito, titulo);
    ++y;
    if (!estado.tamanho_total || !estado.quantidade_blocos || !largura)
        return;

    size_t *larguras = malloc(estado.quantidade_blocos * sizeof *larguras);
    if (!larguras) {
        escrever(tela, x, y, largura, fraco, "sem recursos para desenhar o mapa");
        return;
    }
    distribuir_larguras(estado, largura, larguras);

    size_t ocultos = 0;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i)
        ocultos += larguras[i] == 0;
    if (ocultos)
        escreverf(tela, x + usado, y - 1, largura - usado, fraco,
                  "  (+%zu blocos pequenos demais, ver tabela)", ocultos);

    size_t linha_ponteiro = y;
    y += formato.ponteiro;
    size_t linha_ordem = y;
    y += tem_ordem(v->ultimo, antes);
    size_t linha_regua = y + formato.altura_bloco;
    if (formato.escala) {
        repetir(tela, x, linha_regua, largura - 1, "─", cor(COR_REGUA));
        repetir(tela, x + largura - 1, linha_regua, 1, "┐", cor(COR_REGUA));
        escrever(tela, x, linha_regua + 1, largura, normal, "0");
    }
    char fim[32];
    snprintf(fim, sizeof fim, "%zu", estado.tamanho_total);
    size_t coluna_fim = largura > colunas_texto(fim) ? largura - colunas_texto(fim) : 0;
    if (formato.escala)
        escrever(tela, x + coluna_fim, linha_regua + 1, largura, normal, fim);

    size_t coluna = 0, ocupado_ate = 2, coluna_ponteiro = largura - 1;
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        BlocoMemoria bloco = estado.blocos[i];
        size_t w = larguras[i];
        size_t ponteiro = estado.ponteiro_next_fit;
        if (ponteiro >= bloco.inicio && ponteiro - bloco.inicio < bloco.tamanho)
            coluna_ponteiro = coluna + (size_t)((double)(ponteiro - bloco.inicio) /
                                                (double)bloco.tamanho * (double)w);
        if (!w)
            continue;

        Destaque d = destacar(v->ultimo, bloco, antes);
        Estilo estilo = {.frente = COR_TEXTO_CLARO,
                         .fundo = i % 2 ? COR_ALOCADO_B : COR_ALOCADO_A};
        if (!bloco.esta_alocado)
            estilo = (Estilo){.frente = COR_TEXTO_LIVRE, .fundo = COR_LIVRE};
        if (d.tipo != DESTAQUE_NENHUM)
            estilo = (Estilo){.frente = d.tipo == DESTAQUE_LIBERADO ? COR_TEXTO_CLARO
                                                                    : COR_TEXTO_ESCURO,
                              .fundo = destaques[d.tipo].cor};

        for (size_t l = 0; l < formato.altura_bloco; ++l)
            repetir(tela, x + coluna, y + l, w, " ", estilo);

        char nome[48], curto[32], endereco[32], tamanho[32];
        if (bloco.esta_alocado) {
            snprintf(nome, sizeof nome, "#%zu", bloco.id);
            snprintf(curto, sizeof curto, "%zu", bloco.id);
        } else {
            snprintf(nome, sizeof nome, "livre");
            snprintf(curto, sizeof curto, "·");
        }
        Estilo destaque_nome = estilo;
        destaque_nome.atributos = ATR_NEGRITO;
        centralizado(tela, x + coluna, y, w, destaque_nome, nome, curto);
        if (w == 1)
            escrever(tela, x + coluna, y, 1, destaque_nome,
                     bloco.esta_alocado && bloco.id < 10 ? curto : bloco.esta_alocado ? "#" : "·");
        if (formato.altura_bloco == 3) {
            snprintf(endereco, sizeof endereco, "@%zu", bloco.inicio);
            snprintf(tamanho, sizeof tamanho, "%zuB", bloco.tamanho);
            centralizado(tela, x + coluna, y + 1, w, estilo, endereco, "");
            snprintf(curto, sizeof curto, "%zu", bloco.tamanho);
            centralizado(tela, x + coluna, y + 2, w, estilo, tamanho, curto);
        }

        if (formato.escala) {
            repetir(tela, x + coluna, linha_regua, 1, "┬", cor(COR_REGUA));
            snprintf(endereco, sizeof endereco, "%zu", bloco.inicio);
            size_t n = colunas_texto(endereco);
            if (i > 0 && coluna >= ocupado_ate && coluna + n + 1 < coluna_fim) {
                escrever(tela, x + coluna, linha_regua + 1, n, normal, endereco);
                ocupado_ate = coluna + n + 1;
            }
        }

        if (d.ordem && tem_ordem(v->ultimo, antes)) {
            char ordem[32];
            snprintf(ordem, sizeof ordem, "%zuº", d.ordem);
            snprintf(curto, sizeof curto, "%zu", d.ordem);
            Estilo marca = {.frente = destaques[d.tipo].cor, .atributos = ATR_NEGRITO};
            if (w == 1)
                escrever(tela, x + coluna, linha_ordem, 1, marca, curto);
            else
                centralizado(tela, x + coluna, linha_ordem, w, marca, ordem, curto);
        }
        coluna += w;
    }

    if (formato.ponteiro) {
        if (coluna_ponteiro >= largura)
            coluna_ponteiro = largura - 1;
        Estilo marca = {.frente = COR_PONTEIRO, .atributos = ATR_NEGRITO};
        escrever(tela, x + coluna_ponteiro, linha_ponteiro, 1, marca, "▼");
        char rotulo[64];
        snprintf(rotulo, sizeof rotulo, "Next Fit @%zu", estado.ponteiro_next_fit);
        size_t n = colunas_texto(rotulo);
        if (coluna_ponteiro + 2 + n <= largura)
            escrever(tela, x + coluna_ponteiro + 2, linha_ponteiro, n, marca, rotulo);
        else if (coluna_ponteiro >= n + 1)
            escrever(tela, x + coluna_ponteiro - 1 - n, linha_ponteiro, n, marca, rotulo);
    }
    free(larguras);
}

static void desenhar_legenda(Tela *tela, size_t x, size_t y, size_t largura, bool next_fit)
{
    static const struct { const char *nome; unsigned char fundo; const char *simbolo; } itens[] = {
        {"alocado", COR_ALOCADO_A, "  "}, {"livre", COR_LIVRE, "  "},
        {"examinado", COR_EXAMINADO, "  "}, {"escolhido", COR_ESCOLHIDO, "  "},
        {"novo", COR_NOVO, "  "}, {"liberado", COR_LIBERADO, "  "},
        {"coalescido", COR_COALESCIDO, "  "}, {"movido", COR_MOVIDO, "  "},
    };
    size_t coluna = 0;
    for (size_t i = 0; i < sizeof itens / sizeof itens[0]; ++i) {
        size_t n = colunas_texto(itens[i].nome) + 4;
        if (coluna + n > largura)
            break;
        escrever(tela, x + coluna, y, 2, (Estilo){.fundo = itens[i].fundo}, itens[i].simbolo);
        escrever(tela, x + coluna + 3, y, n - 3, normal, itens[i].nome);
        coluna += n;
    }
    if (next_fit && coluna + 10 <= largura)
        escrever(tela, x + coluna, y, largura - coluna, cor(COR_PONTEIRO), "▼ Next Fit");
}

/* ------------------------------------------------------------------------
 * Tabela de blocos e estatísticas.
 * ------------------------------------------------------------------------ */

static void desenhar_tabela(Tela *tela, size_t x, size_t y, size_t largura, size_t altura,
                            const VisaoSessao *v, bool antes, size_t pagina)
{
    EstadoMemoria estado = antes ? v->anterior : v->atual;
    caixa(tela, x, y, largura, altura, antes ? " Blocos (antes do passo) " : " Blocos ");
    if (altura < 4)
        return;
    size_t interno = largura - 2;
    bool estreita = interno < 56;
    // Larguras: ID, Início, Fim, Tamanho, Estado (omitido em tela estreita).
    const size_t c[] = {4, estreita ? 8 : 9, estreita ? 8 : 9, estreita ? 10 : 11, 8};
    size_t cx = x + 1;
    size_t cy = y + 1;
    size_t pos = cx;
    static const char *const nomes[] = {"ID", "Início", "Fim", "Tamanho", "Estado"};
    for (size_t i = 0; i < (estreita ? 4u : 5u); ++i) {
        size_t n = colunas_texto(nomes[i]);
        escrever(tela, i < 4 && c[i] > n ? pos + c[i] - n : pos + 1, cy, c[i], negrito, nomes[i]);
        pos += c[i];
    }
    escrever(tela, pos + 1, cy, x + largura - 1 > pos + 1 ? x + largura - 2 - pos : 0,
             negrito, "Passo atual");
    repetir(tela, cx, cy + 1, interno, "─", normal);

    size_t visiveis = altura - 4;
    if (!estado.quantidade_blocos) {
        escrever(tela, cx + 1, cy + 2, interno - 1, fraco, "nenhum bloco");
        return;
    }
    if (pagina >= estado.quantidade_blocos)
        pagina = estado.quantidade_blocos > visiveis ? estado.quantidade_blocos - visiveis : 0;

    size_t linha = 0;
    for (size_t i = pagina; i < estado.quantidade_blocos && linha < visiveis; ++i, ++linha) {
        BlocoMemoria bloco = estado.blocos[i];
        Destaque d = destacar(v->ultimo, bloco, antes);
        Estilo estilo = bloco.esta_alocado ? normal : fraco;
        if (d.tipo != DESTAQUE_NENHUM)
            estilo = (Estilo){.frente = destaques[d.tipo].cor, .atributos = ATR_NEGRITO};

        char campos[4][32];
        if (bloco.esta_alocado)
            snprintf(campos[0], sizeof campos[0], "%zu", bloco.id);
        else
            snprintf(campos[0], sizeof campos[0], "—");
        snprintf(campos[1], sizeof campos[1], "%zu", bloco.inicio);
        snprintf(campos[2], sizeof campos[2], "%zu", bloco.inicio + bloco.tamanho - 1);
        snprintf(campos[3], sizeof campos[3], "%zu B", bloco.tamanho);

        size_t ly = cy + 2 + linha;
        pos = cx;
        for (size_t j = 0; j < 4; ++j) {
            size_t n = colunas_texto(campos[j]);
            escrever(tela, c[j] > n ? pos + c[j] - n : pos, ly, c[j], estilo, campos[j]);
            pos += c[j];
        }
        if (!estreita) {
            escrever(tela, pos + 1, ly, c[4] - 1, estilo,
                     bloco.esta_alocado ? "alocado" : "livre");
            pos += c[4];
        }

        char passo[96] = "";
        const BlocoMemoria *origem = d.tipo == DESTAQUE_MOVIDO && !antes
                                         ? buscar_id(v->anterior, bloco.id) : NULL;
        if (origem)
            snprintf(passo, sizeof passo, "movido (de @%zu)", origem->inicio);
        else if (d.ordem)
            snprintf(passo, sizeof passo, "%s (%zuº)", destaques[d.tipo].nome, d.ordem);
        else if (d.tipo != DESTAQUE_NENHUM)
            snprintf(passo, sizeof passo, "%s", destaques[d.tipo].nome);
        else if (estreita && !bloco.esta_alocado)
            snprintf(passo, sizeof passo, "livre");
        if (x + largura - 1 > pos + 1)
            escrever(tela, pos + 1, ly, x + largura - 2 - pos, estilo, passo);
    }

    if (estado.quantidade_blocos > visiveis)
        escreverf(tela, x + 2, y + altura - 1, interno - 2, fraco,
                  " %zu–%zu de %zu · [ ] paginam ", pagina + 1, pagina + linha,
                  estado.quantidade_blocos);
}

static EstatisticasMemoria estatisticas_de(EstadoMemoria estado)
{
    EstatisticasMemoria s = {0};
    for (size_t i = 0; i < estado.quantidade_blocos; ++i) {
        BlocoMemoria b = estado.blocos[i];
        if (b.esta_alocado) {
            s.memoria_ocupada += b.tamanho;
        } else {
            ++s.quantidade_buracos;
            if (b.tamanho > s.maior_buraco)
                s.maior_buraco = b.tamanho;
        }
    }
    s.memoria_livre = estado.tamanho_total - s.memoria_ocupada;
    return s;
}

// Rótulo à esquerda; valor e variação do passo à direita.
static void linha_estatistica(Tela *tela, size_t x, size_t y, size_t largura,
                              const char *rotulo, const char *valor,
                              size_t atual, size_t anterior, Estilo estilo)
{
    char delta[32] = "";
    if (atual != anterior)
        snprintf(delta, sizeof delta, " %c%zu", atual > anterior ? '+' : '-',
                 atual > anterior ? atual - anterior : anterior - atual);
    escrever(tela, x, y, largura, fraco, rotulo);
    size_t nd = colunas_texto(delta), nv = colunas_texto(valor);
    if (nd + nv > largura)
        return;
    escrever(tela, x + largura - nd - nv, y, nv, estilo, valor);
    escrever(tela, x + largura - nd, y, nd,
             cor(atual > anterior ? COR_SUCESSO : COR_ERRO), delta);
}

static void desenhar_estatisticas(Tela *tela, size_t x, size_t y, size_t largura,
                                  size_t altura, const VisaoSessao *v, bool next_fit)
{
    caixa(tela, x, y, largura, altura, " Estatísticas ");
    if (altura < 3)
        return;
    size_t cx = x + 1, w = largura - 2, ly = y + 1, ultima = y + altura - 1;
    if (!v->atual.tamanho_total) {
        escrever(tela, cx, ly, w, fraco, "sem dados");
        return;
    }
    EstatisticasMemoria s = v->estatisticas;
    EstatisticasMemoria a = v->anterior.tamanho_total ? estatisticas_de(v->anterior) : s;
    Estilo ponteiro = {.frente = COR_PONTEIRO, .atributos = ATR_NEGRITO};

    // Em telas baixas, as linhas menos importantes são omitidas.
    bool compacta = altura < 11;
    char valor[64];
#define LINHA(rotulo, campo, formato)                                                   \
    do {                                                                                \
        if (ly < ultima) {                                                              \
            snprintf(valor, sizeof valor, formato, s.campo);                            \
            linha_estatistica(tela, cx, ly++, w, rotulo, valor, s.campo, a.campo, negrito); \
        }                                                                               \
    } while (0)
    if (!compacta && ly < ultima) {
        snprintf(valor, sizeof valor, "%zu B", v->atual.tamanho_total);
        linha_estatistica(tela, cx, ly++, w, "Tamanho total", valor, 0, 0, negrito);
    }
    LINHA("Ocupada", memoria_ocupada, "%zu B");
    LINHA("Livre", memoria_livre, "%zu B");
    LINHA("Buracos", quantidade_buracos, "%zu");
    LINHA("Maior buraco", maior_buraco, "%zu B");
#undef LINHA

    if (ly < ultima) {
        char percentual[32];
        snprintf(percentual, sizeof percentual, " %.2f%%", s.percentual_uso);
        size_t np = colunas_texto(percentual);
        size_t barra = w > 4 + np ? w - 4 - np : 0;
        size_t cheias = (size_t)(s.percentual_uso / 100.0 * (double)barra + 0.5);
        unsigned char c = s.percentual_uso >= 85 ? COR_ERRO
                          : s.percentual_uso >= 60 ? COR_EXAMINADO : COR_ESCOLHIDO;
        escrever(tela, cx, ly, 4, fraco, "Uso ");
        repetir(tela, cx + 4, ly, barra, "░", cor(COR_REGUA));
        repetir(tela, cx + 4, ly, cheias, "█", cor(c));
        escrever(tela, cx + 4 + barra, ly++, np, negrito, percentual);
    }
    if (!compacta && ly < ultima)
        repetir(tela, cx, ly++, w, "─", normal);
    if (ly < ultima) {
        snprintf(valor, sizeof valor, "%zu", v->atual.proximo_id);
        linha_estatistica(tela, cx, ly++, w, "Próximo ID", valor, 0, 0, negrito);
    }
    if (next_fit && ly < ultima) {
        snprintf(valor, sizeof valor, "@%zu", v->atual.ponteiro_next_fit);
        linha_estatistica(tela, cx, ly, w, "Ponteiro ▼ Next Fit", valor, 0, 0, ponteiro);
    }
}

/* ------------------------------------------------------------------------
 * Cabeçalho, passo e rodapé.
 * ------------------------------------------------------------------------ */

static const char *nome_base(const char *caminho)
{
    const char *barra = strrchr(caminho, '/');
    return barra ? barra + 1 : caminho;
}

static void desenhar_cabecalho(Tela *tela, const SessaoSimulacao *sessao,
                               const VisaoSessao *v)
{
    size_t w = tela->colunas;
    Estilo titulo = {.atributos = ATR_NEGRITO | ATR_INVERSO};
    size_t x = escrever(tela, 0, 0, w, titulo, " Simulador de Alocação de Memória ");

    char passo[64];
    snprintf(passo, sizeof passo, "Passo %zu/%zu ", v->passo, v->total);
    size_t np = colunas_texto(passo);
    if (w > np)
        escrever(tela, w - np, 0, np, negrito, passo);
    size_t livre = w > np + x + 2 ? w - np - x - 2 : 0;

    const char *roteiro = v->caminho ? nome_base(v->caminho) : "(sem roteiro)";
    size_t usado = escrever(tela, x + 1, 0, livre, fraco, roteiro);

    if (livre > usado + 14) {
        char proximo[256];
        if (v->proximo_comando)
            snprintf(proximo, sizeof proximo, "próximo: %s", v->proximo_comando);
        else
            snprintf(proximo, sizeof proximo, "%s", v->total ? "fim do roteiro" : "");
        size_t n = colunas_texto(proximo), maximo = livre - usado - 2;
        if (n > maximo)
            n = maximo;
        escrever(tela, w - np - 2 - n, 0, n, normal, proximo);
    }

    size_t cheias = v->total ? w * v->passo / v->total : 0;
    repetir(tela, 0, 1, w, "─", cor(COR_REGUA));
    repetir(tela, 0, 1, cheias, "█", cor(COR_ALOCADO_A));

    // Informações da arena (próprias da versão com Huge Pages).
    InfoArena info;
    EvidenciaArena evidencia = {0};
    ErroMemoria erro = sessao_info_arena(sessao, &info, &evidencia);
    const char *backend = nome_backend(v->backend);
    if (erro == MEM_NAO_INICIALIZADA) {
        escreverf(tela, 0, 2, w, fraco, " Arena %s · Arena ainda não inicializada", backend);
    } else {
        char smaps[64] = "smaps não verificado";
        if (erro == MEM_OK && (evidencia.campos & SMAPS_VMFLAGS))
            snprintf(smaps, sizeof smaps, "smaps: ht=%d nh=%d", evidencia.hugetlb,
                     evidencia.sem_thp);
        escreverf(tela, 0, 2, w, fraco,
                  " Arena %s · mapeado: %zu B · página: %zu B · %s", backend,
                  info.comprimento_mapeado, info.tamanho_pagina, smaps);
    }
}

// Comando e resultado à esquerda; o que mudou na memória à direita.
static void desenhar_passo(Tela *tela, size_t y, size_t altura, const VisaoSessao *v,
                           OpcoesVisuais opcoes, bool next_fit)
{
    size_t w = tela->colunas, interno = altura - 2;
    caixa(tela, 0, y, w, altura, NULL);

    if (opcoes.diagnostico.codigo != SESSAO_OK) {
        char texto[1024] = "";
        FILE *arquivo = tmpfile();
        if (arquivo) {
            visual_diagnostico(arquivo, opcoes.diagnostico, v->backend);
            rewind(arquivo);
            size_t n = fread(texto, 1, sizeof texto - 1, arquivo);
            texto[n] = '\0';
            fclose(arquivo);
        }
        paragrafo(tela, 2, y + 1, w - 4, interno, cor(COR_ERRO), texto);
        return;
    }
    const ResultadoExecucao *r = v->ultimo;
    if (!r) {
        escrever(tela, 2, y + 1, w - 4, fraco,
                 v->total ? "Nenhum comando executado ainda — avance para começar"
                          : "Nenhum roteiro carregado — pressione o para abrir um");
        return;
    }

    size_t esquerda = w * 2 / 5;
    size_t largura_esquerda = esquerda - 2;
    for (size_t i = 0; i < interno; ++i)
        repetir(tela, esquerda, y + 1 + i, 1, "│", fraco);

    size_t x = escrever(tela, 1, y + 1, largura_esquerda, fraco, "Comando: ");
    x += escrever(tela, 1 + x, y + 1, largura_esquerda - x, negrito, v->comando_atual);
    escreverf(tela, 1 + x, y + 1, largura_esquerda - x, fraco, "  (linha %zu)", v->linha_atual);

    char mensagem[512];
    if (r->erro == MEM_OK && r->comando.tipo == COMANDO_ARENA)
        snprintf(mensagem, sizeof mensagem, "arena consultada (dados no topo)");
    else if (r->erro == MEM_OK && r->comando.tipo == COMANDO_BLOCOS)
        snprintf(mensagem, sizeof mensagem, "blocos a partir do índice %zu",
                 r->comando.dados.primeiro_bloco);
    else
        mensagem_resultado(r, mensagem, sizeof mensagem);

    Estilo estilo = cor(r->erro == MEM_OK ? COR_SUCESSO : COR_ERRO);
    escrever(tela, 1, y + 2, 1, estilo, r->erro == MEM_OK ? "✔" : "✘");
    paragrafo(tela, 3, y + 2, largura_esquerda - 2, interno - 1, estilo, mensagem);

    Observacoes o = {0};
    if (r->erro != MEM_OK) {
        observar(&o, "a memória não foi alterada (nem IDs, nem ponteiro Next Fit)");
    } else if (mutacao(r)) {
        if (r->comando.tipo == COMANDO_ALLOC)
            observar_alocacao(&o, v);
        else if (r->comando.tipo == COMANDO_DEFRAG)
            observar_defrag(&o, v, next_fit);
        else
            observar_liberacao(&o, v);
    }
    size_t usadas = 0;
    for (size_t i = 0; i < o.total && usadas < interno; ++i) {
        escrever(tela, esquerda + 2, y + 1 + usadas, 1, fraco, "•");
        usadas += paragrafo(tela, esquerda + 4, y + 1 + usadas, w - esquerda - 5,
                            interno - usadas, normal, o.texto[i]);
    }
}

typedef struct {
    Botao botao;
    const char *longo;
    const char *curto;
} RotuloBotao;

static size_t rotulos_botoes(OpcoesVisuais opcoes, RotuloBotao rotulos[6])
{
    rotulos[0] = (RotuloBotao){BOTAO_VOLTAR, "[ ◀ Voltar ]", "[◀ Voltar]"};
    rotulos[1] = (RotuloBotao){BOTAO_AVANCAR, "[ Avançar ▶ ]", "[Avançar ▶]"};
    rotulos[2] = opcoes.reproduzindo
        ? (RotuloBotao){BOTAO_REPRODUZIR, "[ Pausar ]", "[Pausar]"}
        : (RotuloBotao){BOTAO_REPRODUZIR, "[ Reproduzir ]", "[Tocar]"};
    rotulos[3] = (RotuloBotao){BOTAO_REINICIAR, "[ Reiniciar ]", "[Reiniciar]"};
    rotulos[4] = (RotuloBotao){BOTAO_INTERVALO, "[ Intervalo… ]", "[Intervalo]"};
    rotulos[5] = (RotuloBotao){BOTAO_ABRIR, "[ Abrir roteiro… ]", "[Abrir]"};
    return 6;
}

static size_t limitar(size_t valor, size_t minimo, size_t maximo)
{
    return valor < minimo ? minimo : valor > maximo ? maximo : valor;
}

Botao visual_botao_em(OpcoesVisuais opcoes, size_t coluna, size_t linha)
{
    size_t w = limitar(opcoes.colunas, 1, MAX_COLUNAS);
    size_t h = limitar(opcoes.linhas, 1, MAX_LINHAS);
    if (w < MIN_COLUNAS || h < MIN_LINHAS || linha != h - 2)
        return BOTAO_NENHUM;
    RotuloBotao rotulos[6];
    size_t n = rotulos_botoes(opcoes, rotulos), x = 0;
    for (size_t i = 0; i < n; ++i) {
        size_t largura = colunas_texto(w < 90 ? rotulos[i].curto : rotulos[i].longo);
        if (coluna >= x && coluna < x + largura)
            return rotulos[i].botao;
        x += largura + 1;
    }
    return BOTAO_NENHUM;
}

static void formatar_intervalo(int ms, char *texto, size_t capacidade)
{
    int resto = ms % 1000;
    if (!resto) {
        snprintf(texto, capacidade, "%d", ms / 1000);
        return;
    }
    snprintf(texto, capacidade, "%d,%03d", ms / 1000, resto);
    for (size_t n = strlen(texto); n > 0 && texto[n - 1] == '0'; --n)
        texto[n - 1] = '\0';
}

static void desenhar_rodape(Tela *tela, const VisaoSessao *v, OpcoesVisuais opcoes)
{
    size_t w = tela->colunas, y = tela->linhas - 4;
    repetir(tela, 0, y, w, "─", normal);

    Estilo situacao = opcoes.reproduzindo
        ? (Estilo){.frente = COR_TEXTO_ESCURO, .fundo = COR_ESCOLHIDO, .atributos = ATR_NEGRITO}
        : (Estilo){.atributos = ATR_NEGRITO | ATR_INVERSO};
    size_t x = escrever(tela, 0, y + 1, w, situacao,
                        opcoes.reproduzindo ? " REPRODUZINDO " : " PAUSADO ");
    char intervalo[32];
    formatar_intervalo(opcoes.intervalo_ms, intervalo, sizeof intervalo);
    x += escreverf(tela, x, y + 1, w - x, fraco, "  intervalo: %s s", intervalo);

    const char *aviso = opcoes.aviso;
    if (!aviso && v->total && v->passo == v->total)
        aviso = "Fim do roteiro";
    if (aviso && colunas_texto(aviso) + x + 2 < w)
        escrever(tela, w - colunas_texto(aviso) - 1, y + 1, w, cor(COR_EXAMINADO), aviso);

    RotuloBotao rotulos[6];
    size_t n = rotulos_botoes(opcoes, rotulos), bx = 0;
    for (size_t i = 0; i < n; ++i) {
        const char *rotulo = w < 90 ? rotulos[i].curto : rotulos[i].longo;
        bx += escrever(tela, bx, y + 2, w - (bx < w ? bx : w), normal, rotulo) + 1;
    }

    if (opcoes.entrada == ENTRADA_NENHUMA) {
        escrever(tela, 0, y + 3, w, fraco,
                 " ←/h voltar · →/l avançar · espaço tocar · r reiniciar · i intervalo"
                 " · o abrir · ? ajuda · q sair");
        return;
    }
    size_t usado = escrever(tela, 0, y + 3, w, negrito,
                            opcoes.entrada == ENTRADA_INTERVALO
                                ? " Intervalo em segundos (ex.: 0,5): "
                                : " Caminho do roteiro (Enter confirma, Esc cancela): ");
    const char *digitado = opcoes.digitado ? opcoes.digitado : "";
    // Mostra o final do texto quando ele não cabe na linha.
    size_t disponivel = w > usado + 1 ? w - usado - 1 : 0;
    for (size_t sobra = colunas_texto(digitado); sobra > disponivel; --sobra) {
        do
            ++digitado;
        while (((unsigned char)*digitado & 0xc0) == 0x80);
    }
    usado += escrever(tela, usado, y + 3, disponivel, normal, digitado);
    escrever(tela, usado, y + 3, 1, negrito, "▌");
}

static void desenhar_ajuda(Tela *tela, size_t y, size_t altura)
{
    static const char *const linhas[] = {
        "←/h e →/l  voltar e avançar (pausam a reprodução)",
        "espaço/p   reproduzir ou pausar          r  reiniciar",
        "i          mudar o intervalo             o  abrir outro roteiro",
        "v          alternar blocos antes/depois  [ ]  paginar a tabela",
        "q ou Esc   sair                          os botões aceitam clique",
    };
    for (size_t i = 0; i < altura; ++i)
        repetir(tela, 0, y + i, tela->colunas, " ", normal);
    caixa(tela, 0, y, tela->colunas, altura, " Ajuda (? fecha) ");
    for (size_t i = 0; i < sizeof linhas / sizeof linhas[0] && i + 2 < altura; ++i)
        escrever(tela, 2, y + 1 + i, tela->colunas - 4, normal, linhas[i]);
}

size_t visual_desenhar(FILE *saida, const SessaoSimulacao *sessao, OpcoesVisuais opcoes)
{
    VisaoSessao v = sessao_visao(sessao);
    Tela tela = {.colunas = limitar(opcoes.colunas, 1, MAX_COLUNAS),
                 .linhas = limitar(opcoes.linhas, 1, MAX_LINHAS)};
    if (tela.colunas < MIN_COLUNAS || tela.linhas < MIN_LINHAS) {
        fprintf(saida, "Amplie o terminal (mínimo %dx%d).", MIN_COLUNAS, MIN_LINHAS);
        return 1;
    }
    tela.celulas = malloc(tela.colunas * tela.linhas * sizeof *tela.celulas);
    if (!tela.celulas) {
        fputs("Sem recursos para desenhar a tela.", saida);
        return 1;
    }
    for (size_t i = 0; i < tela.colunas * tela.linhas; ++i)
        tela.celulas[i] = (Celula){.glifo = " "};

    size_t w = tela.colunas, h = tela.linhas;
    bool next_fit = v.usa_next_fit;
    desenhar_cabecalho(&tela, sessao, &v);

    size_t y = 3;
    size_t altura_passo = h >= 36 ? 6 : h >= 28 ? 5 : 4;
    desenhar_passo(&tela, y, altura_passo, &v, opcoes, next_fit);
    y += altura_passo;

    // Escolhe o mapa mais detalhado que ainda deixa espaço para a tabela.
    size_t disponivel = h - 4 - y;
    bool tem_antes = mutacao(v.ultimo) && v.anterior.tamanho_total;
    bool antes = tem_antes, legenda = true;
    FormatoMapa medio = {next_fit, 3, true};
    const struct { size_t altura; bool escala; bool antes; bool legenda; size_t tabela; }
    formatos[] = {
        {3, true, true, true, 9}, {3, true, true, true, 6}, {3, false, true, true, 6},
        {1, true, true, true, 6}, {1, false, true, true, 5}, {1, false, true, false, 4},
        {3, true, false, true, 6}, {1, true, false, false, 4}, {1, false, false, false, 0},
    };
    size_t altura_mapas = 0;
    for (size_t i = 0; i < sizeof formatos / sizeof formatos[0]; ++i) {
        medio = (FormatoMapa){next_fit, formatos[i].altura, formatos[i].escala};
        antes = tem_antes && formatos[i].antes;
        legenda = formatos[i].legenda;
        altura_mapas = 2 + altura_mapa(v.ultimo, false, medio) + legenda +
                       (antes ? altura_mapa(v.ultimo, true, medio) + 1 : 0);
        if (altura_mapas + formatos[i].tabela <= disponivel)
            break;
    }

    // Quando o mapa anterior não cabe, `v` alterna qual deles aparece.
    bool so_anterior = !antes && tem_antes && opcoes.mostrar_antes;
    if (v.atual.tamanho_total && altura_mapas <= disponivel) {
        caixa(&tela, 0, y, w, altura_mapas, " Mapa de memória ");
        size_t ly = y + 1;
        if (antes) {
            desenhar_mapa(&tela, 1, ly, w - 2, &v, true, medio);
            ly += altura_mapa(v.ultimo, true, medio);
            repetir(&tela, 1, ly++, w - 2, "─", fraco);
        }
        desenhar_mapa(&tela, 1, ly, w - 2, &v, so_anterior, medio);
        ly += altura_mapa(v.ultimo, so_anterior, medio);
        if (legenda)
            desenhar_legenda(&tela, 2, ly, w - 4, next_fit);
        y += altura_mapas;
    }

    size_t altura_tabela = h - 4 > y ? h - 4 - y : 0;
    size_t lateral = limitar(w * 2 / 5, 28, 46);
    bool tabela_anterior = opcoes.mostrar_antes && v.anterior.tamanho_total;
    desenhar_tabela(&tela, 0, y, w - lateral, altura_tabela, &v, tabela_anterior, opcoes.pagina);
    desenhar_estatisticas(&tela, w - lateral, y, lateral, altura_tabela, &v, next_fit);

    desenhar_rodape(&tela, &v, opcoes);
    if (opcoes.ajuda)
        desenhar_ajuda(&tela, 3, h - 7 < 7 ? h - 7 : 7);

    emitir(saida, &tela, opcoes.cores);
    free(tela.celulas);
    return altura_tabela > 4 ? altura_tabela - 4 : 1;
}
