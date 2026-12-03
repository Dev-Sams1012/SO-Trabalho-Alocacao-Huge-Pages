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
    int intervalo;
    bool abrir_roteiro;
    bool ajuda;
    bool sair;
    unsigned escape;
    char caminho[4096];
    size_t comprimento;
    bool caminho_longo;
} Aplicacao;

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
    fputs("\033[H\033[2J", stdout);
    visual_desenhar(stdout, app->sessao, app->visual);

    if (app->ajuda) {
        printf("\nIntervalo de reprodução: %d ms (configure com --intervalo-ms).\n"
               "O passo manual pausa a reprodução. [/] paginam a tabela.\n"
               "v alterna entre os blocos atuais e os do passo anterior.\n", app->intervalo);
    }
    if (app->abrir_roteiro) {
        fputs("\nRoteiro (Enter confirma, Esc cancela): ", stdout);
        visual_texto_seguro(stdout, app->caminho, app->visual.colunas);
        if (app->caminho_longo)
            fputs(" [caminho excede o limite; Esc cancela]", stdout);
        fputc('\n', stdout);
    }

    visual_diagnostico(stdout, app->diagnostico, sessao_visao(app->sessao).backend);
    fflush(stdout);
}

static void digitar_caminho(Aplicacao *app, unsigned char tecla)
{
    if (tecla == 27 || tecla == 4) {
        app->abrir_roteiro = false;
    } else if (tecla == '\n' || tecla == '\r') {
        if (!app->caminho_longo && app->comprimento > 0) {
            app->diagnostico = sessao_carregar(app->sessao, app->caminho);
            if (app->diagnostico.codigo == SESSAO_OK)
                limpar_pagina(app);
        }
        if (!app->caminho_longo)
            app->abrir_roteiro = false;
    } else if (tecla == 127 || tecla == '\b') {
        if (app->comprimento > 0) {
            // Apaga o último caractere UTF-8, mesmo quando ocupa vários bytes.
            while (--app->comprimento > 0 &&
                   ((unsigned char)app->caminho[app->comprimento] & 0xc0) == 0x80) {}
            app->caminho[app->comprimento] = '\0';
        }
        app->caminho_longo = false;
    } else if (tecla >= 32) {
        if (app->comprimento + 1 < sizeof app->caminho) {
            app->caminho[app->comprimento++] = (char)tecla;
            app->caminho[app->comprimento] = '\0';
        } else {
            app->caminho_longo = true;
        }
    }
}

static void paginar(Aplicacao *app, bool proxima)
{
    size_t n = visual_linhas_tabela(app->visual.linhas);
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
        app->visual.reproduzindo = !app->visual.reproduzindo && v.passo < v.total;
        app->ultimo_avanco = agora;
        break;
    }
    case 'v':
        app->visual.mostrar_antes = !app->visual.mostrar_antes;
        app->visual.pagina = 0;
        break;
    case '[': paginar(app, false); break;
    case ']': paginar(app, true); break;
    case '?': app->ajuda = !app->ajuda; break;
    case 'o':
        app->visual.reproduzindo = false;
        app->abrir_roteiro = true;
        app->comprimento = 0;
        app->caminho_longo = false;
        app->caminho[0] = '\0';
        app->diagnostico = (DiagnosticoSessao){0};
        break;
    default:
        break;
    }
}

static void tecla(Aplicacao *app, unsigned char byte, double agora)
{
    if (app->abrir_roteiro) {
        digitar_caminho(app, byte);
        return;
    }
    if (app->escape == 2) {
        app->escape = 0;
        if (byte == 'C' || byte == 'D')
            tecla_controle(app, byte == 'C' ? 'l' : 'h', agora);
        return;
    }
    if (app->escape == 1) {
        app->escape = 0;
        if (byte == '[' || byte == 'O') {
            app->escape = 2;
            return;
        }
    }
    if (byte == 27)
        app->escape = 1;
    else
        tecla_controle(app, byte, agora);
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
            double restante = app->intervalo - (agora - app->ultimo_avanco);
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

        struct pollfd fd = {.fd = STDIN_FILENO, .events = POLLIN};
        int pronta = poll(&fd, 1, espera);
        if (pronta < 0) {
            if (errno == EINTR)
                continue;
            return EXIT_FAILURE;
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
    Aplicacao app = {.intervalo = 500};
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
            if (++i == argc || !intervalo_valido(argv[i], &app.intervalo)) {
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

    fputs("\033[?1049h\033[?25l", stdout);
    int codigo = laco_terminal(&app);
    int restaurado;
    do {
        restaurado = tcsetattr(STDIN_FILENO, TCSANOW, &original);
    } while (restaurado != 0 && errno == EINTR);
    fputs("\033[?25h\033[?1049l", stdout);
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
