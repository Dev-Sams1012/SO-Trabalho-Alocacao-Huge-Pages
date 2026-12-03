#undef NDEBUG
#include <assert.h>
#include <stdlib.h>

#include "gerenciador_memoria.h"

static bool falhar_malloc;
static bool falhar_realloc;

void *__real_malloc(size_t tamanho);
void *__real_realloc(void *ponteiro, size_t tamanho);

void *__wrap_malloc(size_t tamanho)
{
    return falhar_malloc ? NULL : __real_malloc(tamanho);
}

void *__wrap_realloc(void *ponteiro, size_t tamanho)
{
    return falhar_realloc ? NULL : __real_realloc(ponteiro, tamanho);
}

static void conferir_estado(const GerenciadorMemoria *memoria, size_t total)
{
    EstadoMemoria estado = memoria_estado(memoria);
    assert(estado.tamanho_total == total && estado.proximo_id == 1);
    assert(estado.ponteiro_next_fit == 0);
    if (total == 0) {
        assert(estado.quantidade_blocos == 0);
    } else {
        assert(estado.quantidade_blocos == 1);
        BlocoMemoria bloco = estado.blocos[0];
        assert(bloco.id == 0 && !bloco.esta_alocado);
        assert(bloco.inicio == 0 && bloco.tamanho == total);
    }
}

int main(void)
{
    falhar_malloc = true;
    assert(!memoria_criar());
    falhar_malloc = false;

    GerenciadorMemoria *memoria = memoria_criar();
    assert(memoria);
    falhar_realloc = true;
    assert(memoria_init(memoria, 20) == MEM_SEM_RECURSOS);
    conferir_estado(memoria, 0);
    falhar_realloc = false;

    assert(memoria_init(memoria, 20) == MEM_OK);
    ResultadoAlocacao resultado = {0};

    falhar_malloc = true;
    assert(memoria_alloc(memoria, 5, FIT_FIRST, &resultado) == MEM_SEM_RECURSOS);
    conferir_estado(memoria, 20);
    assert(!resultado.buracos_examinados && resultado.id == 0);
    falhar_malloc = false;

    falhar_realloc = true;
    assert(memoria_alloc(memoria, 5, FIT_FIRST, &resultado) == MEM_SEM_RECURSOS);
    conferir_estado(memoria, 20);
    assert(!resultado.buracos_examinados && resultado.id == 0);
    falhar_realloc = false;

    assert(memoria_alloc(memoria, 5, FIT_FIRST, &resultado) == MEM_OK);
    assert(resultado.id == 1 && resultado.inicio == 0);
    resultado_alocacao_limpar(&resultado);
    memoria_destruir(memoria);
    memoria_destruir(NULL);
    return 0;
}
