#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "visual.h"

typedef struct {
    SessaoSimulacao *sessao;
    OpcoesVisuais visual;
    DiagnosticoSessao diagnostico;
    double ultimo_avanco;
    size_t linhas_tabela;
    bool sair;
    unsigned escape;
    char sequencia[32]; // parâmetros de uma sequência de escape (mouse)
    size_t tamanho_sequencia;
    char digitado[4096];
    size_t comprimento;
    bool texto_longo;
    char aviso[128];
} Aplicacao;

enum { INTERVALO_PADRAO_MS = 1000, INTERVALO_MINIMO_MS = 50, INTERVALO_MAXIMO_MS = 60000 };

static volatile sig_atomic_t sinal_saida;
static volatile sig_atomic_t redimensionar;

static void sinal_terminal(int sinal)
{
    if (sinal == SIGWINCH)
        redimensionar = 1;
    else
        sinal_saida = sinal;
}

static bool registrar_sinais(void)
{
    const int sinais[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGTSTP, SIGPIPE, SIGWINCH};
    struct sigaction acao = {.sa_handler = sinal_terminal};
    sigemptyset(&acao.sa_mask);
    for (size_t i = 0; i < sizeof sinais / sizeof sinais[0]; ++i) {
        if (sigaction(sinais[i], &acao, NULL) != 0)
            return false;
    }
    return true;
}

static bool iniciar_terminal(struct termios *original)
{
    if (tcgetattr(STDIN_FILENO, original) != 0)
        return false;
    struct termios modo = *original;
    modo.c_lflag &= (tcflag_t)~(ICANON | ECHO);
    modo.c_cc[VMIN] = 0;
    modo.c_cc[VTIME] = 0;
    return tcsetattr(STDIN_FILENO, TCSAFLUSH, &modo) == 0;
}

static void atualizar_dimensoes(OpcoesVisuais *visual)
{
    struct winsize tamanho = {0};
    (void)ioctl(STDOUT_FILENO, TIOCGWINSZ, &tamanho);
    visual->colunas = tamanho.ws_col ? tamanho.ws_col : 80;
    visual->linhas = tamanho.ws_row ? tamanho.ws_row : 24;
}

static bool medir_agora(double *agora)
{
    struct timespec instante;
    if (clock_gettime(CLOCK_MONOTONIC, &instante) != 0)
        return false;
    *agora = (double)instante.tv_sec * 1000.0 + instante.tv_nsec / 1000000.0;
    return true;
}

static void limpar_pagina(Aplicacao *app)
{
    app->aviso[0] = '\0';
    app->visual.pagina = 0;
    app->visual.mostrar_antes = false;
}

static void mover_passo(Aplicacao *app, bool para_frente)
{
    app->diagnostico = para_frente ? sessao_avancar(app->sessao) : sessao_voltar(app->sessao);
    VisaoSessao visao = sessao_visao(app->sessao);
    if (app->diagnostico.codigo == SESSAO_OK) {
        limpar_pagina(app);
        const ResultadoExecucao *r = visao.ultimo;
        if (r && r->erro == MEM_OK && r->comando.tipo == COMANDO_BLOCOS &&
            r->comando.dados.primeiro_bloco < visao.atual.quantidade_blocos)
            app->visual.pagina = r->comando.dados.primeiro_bloco;
    } else {
        app->visual.reproduzindo = false;
    }

    if (visao.passo == visao.total)
        app->visual.reproduzindo = false;
}

static void redesenhar(Aplicacao *app)
{
    atualizar_dimensoes(&app->visual);
    app->visual.digitado = app->digitado;
    app->visual.aviso = app->aviso[0] ? app->aviso : NULL;
    app->visual.diagnostico = app->diagnostico;
    // Sobrescreve a tela anterior a partir do topo, sem piscar.
    fputs("\033[H\033[2J", stdout);
    app->linhas_tabela = visual_desenhar(stdout, app->sessao, app->visual);
    fflush(stdout);
}

static void abrir_campo(Aplicacao *app, ModoEntrada modo)
{
    app->visual.reproduzindo = false;
    app->visual.entrada = modo;
    app->visual.ajuda = false;
    app->comprimento = 0;
    app->texto_longo = false;
    app->digitado[0] = '\0';
    app->aviso[0] = '\0';
    app->diagnostico = (DiagnosticoSessao){0};
}

// Aceita segundos com vírgula ou ponto ("0,5").
static void definir_intervalo(Aplicacao *app)
{
    double segundos = 0, escala = 1;
    bool fracao = false, digito = false, valido = true;
    for (const char *p = app->digitado; *p && valido; ++p) {
        if (*p >= '0' && *p <= '9') {
            digito = true;
            if (fracao)
                segundos += (*p - '0') * (escala /= 10);
            else
                segundos = segundos * 10 + (*p - '0');
        } else if ((*p == ',' || *p == '.') && !fracao) {
            fracao = true;
        } else if (*p != ' ') {
            valido = false;
        }
    }
    double ms = segundos * 1000 + 0.5;
    if (!valido || !digito)
        snprintf(app->aviso, sizeof app->aviso, "Erro: intervalo inválido (ex.: 0,5)");
    else if (ms < INTERVALO_MINIMO_MS || ms >= INTERVALO_MAXIMO_MS + 1)
        snprintf(app->aviso, sizeof app->aviso, "Erro: use um intervalo entre 0,05 e 60 s");
    else
        app->visual.intervalo_ms = (int)ms;
}

static void digitar(Aplicacao *app, unsigned char tecla)
{
    if (tecla == 27 || tecla == 4) {
        app->visual.entrada = ENTRADA_NENHUMA;
    } else if (tecla == '\n' || tecla == '\r') {
        if (app->texto_longo)
            return;
        if (app->visual.entrada == ENTRADA_INTERVALO) {
            definir_intervalo(app);
        } else if (app->comprimento > 0) {
            app->diagnostico = sessao_carregar(app->sessao, app->digitado);
            if (app->diagnostico.codigo == SESSAO_OK)
                limpar_pagina(app);
        }
        app->visual.entrada = ENTRADA_NENHUMA;
    } else if (tecla == 127 || tecla == '\b') {
        if (app->comprimento > 0) {
            // Apaga o último caractere UTF-8, mesmo quando ocupa vários bytes.
            while (--app->comprimento > 0 &&
                   ((unsigned char)app->digitado[app->comprimento] & 0xc0) == 0x80) {}
            app->digitado[app->comprimento] = '\0';
        }
        app->texto_longo = false;
        app->aviso[0] = '\0';
    } else if (tecla >= 32) {
        if (app->comprimento + 1 < sizeof app->digitado) {
            app->digitado[app->comprimento++] = (char)tecla;
            app->digitado[app->comprimento] = '\0';
        } else {
            app->texto_longo = true;
            snprintf(app->aviso, sizeof app->aviso, "texto excede o limite; Esc cancela");
        }
    }
}

static void paginar(Aplicacao *app, bool proxima)
{
    size_t n = app->linhas_tabela ? app->linhas_tabela : 1;
    if (!proxima) {
        app->visual.pagina = app->visual.pagina > n ? app->visual.pagina - n : 0;
        return;
    }
    VisaoSessao v = sessao_visao(app->sessao);
    size_t total = app->visual.mostrar_antes && v.anterior.tamanho_total
                   ? v.anterior.quantidade_blocos : v.atual.quantidade_blocos;
    if (app->visual.pagina < total && total - app->visual.pagina > n)
        app->visual.pagina += n;
}

static void tecla_controle(Aplicacao *app, unsigned char tecla, double agora)
{
    switch (tecla) {
    case 4:
    case 27:
    case 'q':
        app->sair = true;
        break;
    case 'l':
    case 'h':
        app->visual.reproduzindo = false;
        mover_passo(app, tecla == 'l');
        break;
    case 'r':
        app->visual.reproduzindo = false;
        app->diagnostico = sessao_reiniciar(app->sessao);
        if (app->diagnostico.codigo == SESSAO_OK)
            limpar_pagina(app);
        break;
    case 'p':
    case ' ': {
        VisaoSessao v = sessao_visao(app->sessao);
        app->aviso[0] = '\0';
        app->visual.reproduzindo = !app->visual.reproduzindo && v.passo < v.total;
        if (!app->visual.reproduzindo && v.passo == v.total)
            snprintf(app->aviso, sizeof app->aviso, "%s",
                     v.total ? "Roteiro concluído: reinicie (r)" : "Abra um roteiro (o)");
        app->ultimo_avanco = agora;
        break;
    }
    case 'v':
        app->visual.mostrar_antes = !app->visual.mostrar_antes;
        app->visual.pagina = 0;
        break;
    case '[': paginar(app, false); break;
    case ']': paginar(app, true); break;
    case '?': app->visual.ajuda = !app->visual.ajuda; break;
    case 'i': abrir_campo(app, ENTRADA_INTERVALO); break;
    case 'o': abrir_campo(app, ENTRADA_CAMINHO); break;
    default:
        break;
    }
}

// Clique do mouse no formato SGR: "botão;coluna;linha".
static void clique(Aplicacao *app, double agora)
{
    unsigned botao, coluna, linha;
    if (sscanf(app->sequencia, "<%u;%u;%u", &botao, &coluna, &linha) != 3 ||
        botao != 0 || !coluna || !linha)
        return;
    static const char teclas[] = {
        [BOTAO_VOLTAR] = 'h', [BOTAO_AVANCAR] = 'l', [BOTAO_REPRODUZIR] = 'p',
        [BOTAO_REINICIAR] = 'r', [BOTAO_INTERVALO] = 'i', [BOTAO_ABRIR] = 'o'
    };
    Botao alvo = visual_botao_em(app->visual, coluna - 1, linha - 1);
    if (alvo != BOTAO_NENHUM) {
        app->visual.entrada = ENTRADA_NENHUMA;
        tecla_controle(app, (unsigned char)teclas[alvo], agora);
    }
}

static void tecla_simples(Aplicacao *app, unsigned char byte, double agora)
{
    if (app->visual.entrada != ENTRADA_NENHUMA)
        digitar(app, byte);
    else
        tecla_controle(app, byte, agora);
}

static void tecla(Aplicacao *app, unsigned char byte, double agora)
{
    if (app->escape == 2) {
        // Acumula os parâmetros até o byte final da sequência.
        if (byte < 0x40 || byte > 0x7e) {
            if (app->tamanho_sequencia + 1 < sizeof app->sequencia)
                app->sequencia[app->tamanho_sequencia++] = (char)byte;
            return;
        }
        app->escape = 0;
        app->sequencia[app->tamanho_sequencia] = '\0';
        if (byte == 'M' && app->sequencia[0] == '<')
            clique(app, agora);
        else if ((byte == 'C' || byte == 'D') && app->visual.entrada == ENTRADA_NENHUMA)
            tecla_controle(app, byte == 'C' ? 'l' : 'h', agora);
        return;
    }
    if (app->escape == 1) {
        app->escape = 0;
        if (byte == '[' || byte == 'O') {
            app->escape = 2;
            app->tamanho_sequencia = 0;
            return;
        }
        tecla_simples(app, 27, agora);
    }
    if (byte == 27)
        app->escape = 1;
    else
        tecla_simples(app, byte, agora);
}

static int laco_terminal(Aplicacao *app)
{
    bool atualizar = true;
    while (!app->sair && !sinal_saida) {
        if (atualizar || redimensionar) {
            redimensionar = 0;
            redesenhar(app);
            if (ferror(stdout))
                return EXIT_FAILURE;
            atualizar = false;
        }

        double agora;
        if (!medir_agora(&agora))
            return EXIT_FAILURE;
        int espera = 250; // Limite para perceber sinais entre a checagem e poll.
        if (app->visual.reproduzindo) {
            double restante = app->visual.intervalo_ms - (agora - app->ultimo_avanco);
            if (restante <= 0) {
                mover_passo(app, true);
                // Agenda a partir do fim do passo, sem disparar uma fila
                // de avanços se a execução dele atrasar.
                if (!medir_agora(&app->ultimo_avanco))
                    return EXIT_FAILURE;
                atualizar = true;
                continue;
            }
            if (restante < espera)
                espera = (int)restante + 1;
        }

        if (app->escape == 1 && espera > 50)
            espera = 50;

        struct pollfd fd = {.fd = STDIN_FILENO, .events = POLLIN};
        int pronta = poll(&fd, 1, espera);
        if (pronta < 0) {
            if (errno == EINTR)
                continue;
            return EXIT_FAILURE;
        }
        // Um ESC sozinho (sem o resto de uma sequência) é a tecla Esc.
        if (pronta == 0 && app->escape == 1) {
            app->escape = 0;
            tecla_simples(app, 27, agora);
            atualizar = true;
            continue;
        }
        if (fd.revents & (POLLERR | POLLNVAL))
            return EXIT_FAILURE;
        if (fd.revents & POLLIN) {
            unsigned char bytes[64];
            ssize_t lidos = read(STDIN_FILENO, bytes, sizeof bytes);
            if (lidos < 0) {
                if (errno == EINTR)
                    continue;
                return EXIT_FAILURE;
            }
            if (!medir_agora(&agora))
                return EXIT_FAILURE;
            for (ssize_t i = 0; i < lidos && !app->sair && !sinal_saida; ++i)
                tecla(app, bytes[i], agora);

            if (lidos > 0)
                atualizar = true;
        }
        if (fd.revents & POLLHUP)
            break;
    }
    return sinal_saida ? 128 + sinal_saida : EXIT_SUCCESS;
}

static bool intervalo_valido(const char *texto, int *intervalo)
{
    char *fim;
    errno = 0;
    long valor = strtol(texto, &fim, 10);
    if (texto[0] < '0' || texto[0] > '9' || *fim || errno || valor <= 0 || valor > INT_MAX)
        return false;
    *intervalo = (int)valor;
    return true;
}

static void uso(FILE *saida)
{
    fputs("uso: simulador_tui [--normal|--huge] [--intervalo-ms N] [--] [roteiro.cmd]\n", saida);
}

int main(int argc, char **argv)
{
    const char *caminho = NULL;
    BackendArena backend = ARENA_NORMAL;
    Aplicacao app = {.visual = {.intervalo_ms = INTERVALO_PADRAO_MS}};
    bool aceitar_opcoes = true;
    bool backend_escolhido = false;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (aceitar_opcoes && strcmp(arg, "--") == 0) {
            aceitar_opcoes = false;
        } else if (aceitar_opcoes && (strcmp(arg, "--help") == 0 || strcmp(arg, "--ajuda") == 0)) {
            uso(stdout);
            return EXIT_SUCCESS;
        } else if (aceitar_opcoes && !backend_escolhido &&
                   (strcmp(arg, "--normal") == 0 || strcmp(arg, "--huge") == 0)) {
            backend = strcmp(arg, "--huge") == 0 ? ARENA_HUGETLB_2MB : ARENA_NORMAL;
            backend_escolhido = true;
        } else if (aceitar_opcoes && strcmp(arg, "--intervalo-ms") == 0) {
            if (++i == argc || !intervalo_valido(argv[i], &app.visual.intervalo_ms)) {
                uso(stderr);
                return EXIT_FAILURE;
            }
        } else if (!caminho && (!aceitar_opcoes || arg[0] != '-')) {
            caminho = arg;
        } else {
            uso(stderr);
            return EXIT_FAILURE;
        }
    }

    const char *term = getenv("TERM");
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) || !term ||
        !*term || strcmp(term, "dumb") == 0) {
        fputs("A TUI requer um terminal interativo com ANSI. Use simulador_cli para lotes.\n", stderr);
        return EXIT_FAILURE;
    }
    app.visual.cores = getenv("NO_COLOR") == NULL;

    app.sessao = sessao_criar(backend);
    if (!app.sessao) {
        fputs("Sem recursos para criar a sessão.\n", stderr);
        return EXIT_FAILURE;
    }
    if (caminho) {
        DiagnosticoSessao d = sessao_carregar(app.sessao, caminho);
        if (d.codigo != SESSAO_OK) {
            visual_texto_seguro(stderr, caminho, 96);
            fputs(": ", stderr);
            visual_diagnostico(stderr, d, backend);
            sessao_destruir(app.sessao);
            return EXIT_FAILURE;
        }
    }

    struct termios original;
    if (!registrar_sinais() || !iniciar_terminal(&original)) {
        perror("terminal");
        sessao_destruir(app.sessao);
        return EXIT_FAILURE;
    }

    fputs("\033[?1049h\033[?25l\033[?1000h\033[?1006h", stdout);
    int codigo = laco_terminal(&app);
    int restaurado;
    do {
        restaurado = tcsetattr(STDIN_FILENO, TCSANOW, &original);
    } while (restaurado != 0 && errno == EINTR);
    fputs("\033[?1006l\033[?1000l\033[?25h\033[?1049l", stdout);
    fflush(stdout);

    sessao_destruir(app.sessao);
    if (restaurado != 0) {
        perror("restauração do terminal");
        return EXIT_FAILURE;
    }
    if (codigo == EXIT_FAILURE)
        fputs("Falha de entrada, saída ou temporização da TUI.\n", stderr);
    return codigo;
}
