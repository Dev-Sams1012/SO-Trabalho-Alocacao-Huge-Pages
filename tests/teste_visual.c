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
                    (OpcoesVisuais){.colunas = 100, .linhas = 30, .mostrar_antes = antes});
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
    char saida[4096];
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "Arena ainda não inicializada"));
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "Depois  [....") && strstr(saida, "Uso 0.00%"));

    for (size_t passo = 2; passo <= 10; ++passo) {
        assert(sessao_avancar(sessao).codigo == SESSAO_OK);
        desenhar(sessao, passo == 7, saida, sizeof saida);
        if (passo == 6) {
            assert(strstr(saida, "sem espaço contíguo para 28 bytes"));
            assert(strstr(saida, "Estado da memória preservado"));
            assert(strstr(saida, "Buracos 2 | Maior 26 B | Next Fit @38"));
        } else if (passo == 7) {
            assert(strstr(saida, "Escolhido @38 | 2 examinado(s): @16 @38"));
            assert(strstr(saida, "@16 +12B examinado (exame #1)"));
            assert(strstr(saida, "@38 +26B escolhido (exame #2)"));
            assert(strstr(saida, "Antes   [") && strchr(saida, '*'));
        } else if (passo == 9) {
            assert(strstr(saida, "@16 +48B coalescido"));
        } else if (passo == 10) {
            assert(strstr(saida, "16 bytes deslocados") && strstr(saida, "Next Fit @0"));
            assert(strstr(saida, "id=1 @48 +16B movido"));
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
    assert(strstr(saida, "id=1 @0 +1B novo"));
    assert(strstr(saida, "@1 +1048575B livre"));
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    desenhar(sessao, false, saida, sizeof saida);
    assert(strstr(saida, "Livre 0 B | Uso 100.00%"));
    const char *mapa = strstr(saida, "Depois  [");
    assert(mapa);
    const char *fim = strchr(mapa, ']');
    assert(fim && fim - mapa < 110);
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
