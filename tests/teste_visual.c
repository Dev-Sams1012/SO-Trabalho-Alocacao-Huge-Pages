#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "visual.h"

static void desenhar(const SessaoSimulacao *sessao, bool antes, char *saida, size_t capacidade)
{
    FILE *arquivo = tmpfile();
    assert(arquivo);
    visual_desenhar(arquivo, sessao,
                    (OpcoesVisuais){.colunas = 100, .linhas = 45, .mostrar_antes = antes,
                                    .intervalo_ms = 1000});
    assert(fseek(arquivo, 0, SEEK_SET) == 0);
    size_t n = fread(saida, 1, capacidade - 1, arquivo);
    assert(feof(arquivo) && !ferror(arquivo));
    saida[n] = '\0';
    assert(fclose(arquivo) == 0);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    SessaoSimulacao *sessao = sessao_criar(ARENA_NORMAL);
    assert(sessao && sessao_carregar(sessao, argv[1]).codigo == SESSAO_OK);
    static char saida[32768];
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "Arena ainda não inicializada"));
    assert(strstr(saida, "Passo 0/10") && strstr(saida, "próximo: init 64"));
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "Estado atual") && strstr(saida, "0.00%"));

    for (size_t passo = 2; passo <= 10; ++passo) {
        assert(sessao_avancar(sessao).codigo == SESSAO_OK);
        desenhar(sessao, false, saida, sizeof saida);
        if (passo == 6) {
            assert(strstr(saida, "sem espaço contíguo"));
            assert(strstr(saida, "a memória não foi alterada"));
        } else if (passo == 7) {
            assert(strstr(saida, "2 buraco(s) examinado(s)"));
            assert(strstr(saida, "Antes · busca Worst Fit"));
            assert(strstr(saida, "Depois · bloco 4 alocado"));
            desenhar(sessao, true, saida, sizeof saida);
            assert(strstr(saida, "examinado (1º)") && strstr(saida, "escolhido (2º)"));
        } else if (passo == 9) {
            assert(strstr(saida, "coalescência:") && strstr(saida, "coalescido"));
        } else if (passo == 10) {
            assert(strstr(saida, "16 bytes deslocados"));
            assert(strstr(saida, "movido (de @0)"));
        }
    }

    FILE *grande = fopen("visual-grande.cmd", "w");
    assert(grande);
    assert(fputs("init 1048576\nalloc 1 next\nalloc 1048575 first\n", grande) >= 0);
    assert(fclose(grande) == 0);
    assert(sessao_carregar(sessao, "visual-grande.cmd").codigo == SESSAO_OK);
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "bloco 1 criado em @0 (+1)"));
    assert(strstr(saida, "1048575 B") && strstr(saida, "Next Fit @1"));
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "100.00%"));
    assert(remove("visual-grande.cmd") == 0);

    FILE *texto = tmpfile();
    assert(texto);
    visual_texto_seguro(texto, "comando\033[2J\n", 30);
    rewind(texto);
    assert(fgets(saida, sizeof saida, texto));
    assert(strcmp(saida, "comando?[2J?") == 0);
    assert(fclose(texto) == 0);
    sessao_destruir(sessao);
    return EXIT_SUCCESS;
}
