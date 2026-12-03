#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <linux/mman.h>
#include <stdlib.h>
#include <sys/mman.h>

#include "gerenciador_memoria.h"

static bool falhar_malloc;
static bool falhar_realloc;
static bool falhar_hugetlb;
static bool falhar_madvise;
static size_t mapas_abertos;
static size_t chamadas_mmap;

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

void *__real_mmap(void *endereco, size_t tamanho, int protecao,
                  int flags, int fd, off_t offset);
int __real_madvise(void *endereco, size_t tamanho, int orientacao);
int __real_munmap(void *endereco, size_t tamanho);

void *__wrap_mmap(void *endereco, size_t tamanho, int protecao,
                  int flags, int fd, off_t offset)
{
    ++chamadas_mmap;
    if (falhar_hugetlb && (flags & MAP_HUGETLB)) {
        assert((flags & MAP_HUGE_2MB) == MAP_HUGE_2MB);
        assert(tamanho == 2u * 1024u * 1024u);
        errno = ENOMEM;
        return MAP_FAILED;
    }
    void *resultado = __real_mmap(endereco, tamanho, protecao, flags, fd, offset);
    if (resultado != MAP_FAILED)
        ++mapas_abertos;
    return resultado;
}

int __wrap_madvise(void *endereco, size_t tamanho, int orientacao)
{
    if (falhar_madvise) {
        assert(orientacao == MADV_NOHUGEPAGE);
        errno = EINVAL;
        return -1;
    }
    return __real_madvise(endereco, tamanho, orientacao);
}

int __wrap_munmap(void *endereco, size_t tamanho)
{
    int resultado = __real_munmap(endereco, tamanho);
    if (resultado == 0) {
        assert(mapas_abertos > 0);
        --mapas_abertos;
    }
    return resultado;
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

static void conferir_reinit_e_defrag(GerenciadorMemoria *memoria)
{
    const unsigned char padrao[] = {1, 2, 3, 4, 5};
    unsigned char lido;
    assert(memoria_escrever(memoria, 1, 0, padrao, sizeof padrao) == MEM_OK);
    assert(mapas_abertos == 1);

    DiagnosticoArena diagnostico;
    size_t anterior = chamadas_mmap;
    falhar_hugetlb = true;
    assert(memoria_init_com_backend(memoria, 100, ARENA_HUGETLB_2MB,
                                   &diagnostico) == MEM_FALHA_ARENA);
    falhar_hugetlb = false;
    assert(diagnostico.etapa == ARENA_ETAPA_MMAP && diagnostico.erro_sistema == ENOMEM);
    assert(chamadas_mmap == anterior + 1 && mapas_abertos == 1);

    falhar_madvise = true;
    assert(memoria_init_com_backend(memoria, 100, ARENA_NORMAL,
                                   &diagnostico) == MEM_FALHA_ARENA);
    falhar_madvise = false;
    assert(diagnostico.etapa == ARENA_ETAPA_MADVISE && diagnostico.erro_sistema == EINVAL);
    assert(mapas_abertos == 1);

    falhar_realloc = true;
    assert(memoria_init(memoria, 100) == MEM_SEM_RECURSOS);
    falhar_realloc = false;
    assert(mapas_abertos == 1);

    ResultadoDesfragmentacao defrag = {0};
    // INIT aloca o vetor de IDs. OPT começa pelo vetor de prefixos.
    const OpcaoDefrag opcoes[] = {DEFRAG_INIT, DEFRAG_OPT};
    for (size_t teste = 0; teste < sizeof opcoes / sizeof opcoes[0]; ++teste) {
        OpcaoDefrag opcao = opcoes[teste];
        falhar_malloc = true;
        assert(memoria_defrag(memoria, opcao, &defrag) == MEM_SEM_RECURSOS);
        falhar_malloc = false;
        assert(defrag.blocos_movidos == 0 && !defrag.ids_movidos);

        EstadoMemoria estado = memoria_estado(memoria);
        assert(estado.proximo_id == 2 && estado.ponteiro_next_fit == 5);
        assert(estado.tamanho_total == 20 && estado.quantidade_blocos == 2);
        assert(estado.blocos[0].id == 1 && estado.blocos[0].inicio == 0);
        assert(estado.blocos[0].tamanho == sizeof padrao);
        for (size_t i = 0; i < sizeof padrao; ++i) {
            assert(memoria_ler(memoria, 1, i, &lido, 1) == MEM_OK);
            assert(lido == padrao[i]);
        }
    }

    assert(memoria_init(memoria, 100) == MEM_OK);
    assert(mapas_abertos == 1);
    conferir_estado(memoria, 100);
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
    conferir_reinit_e_defrag(memoria);
    memoria_destruir(memoria);
    assert(mapas_abertos == 0);
    memoria_destruir(NULL);
    return 0;
}
