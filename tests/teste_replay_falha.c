#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <sys/mman.h>

#include "sessao.h"

static bool falhar_mapeamento;
static size_t abertas;

void *__real_mmap(void *endereco, size_t tamanho, int protecao, int flags, int fd, off_t offset);
int __real_munmap(void *endereco, size_t tamanho);

void *__wrap_mmap(void *endereco, size_t tamanho, int protecao, int flags, int fd, off_t offset)
{
    if (falhar_mapeamento) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    void *resultado = __real_mmap(endereco, tamanho, protecao, flags, fd, offset);
    if (resultado != MAP_FAILED)
        ++abertas;
    return resultado;
}

int __wrap_munmap(void *endereco, size_t tamanho)
{
    int erro = __real_munmap(endereco, tamanho);
    if (erro == 0) {
        assert(abertas > 0);
        --abertas;
    }
    return erro;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    SessaoSimulacao *sessao = sessao_criar(ARENA_NORMAL);
    assert(sessao && sessao_carregar(sessao, argv[1]).codigo == SESSAO_OK);
    for (size_t i = 0; i < 7; ++i)
        assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    assert(abertas == 1);
    VisaoSessao antes = sessao_visao(sessao);

    falhar_mapeamento = true;
    DiagnosticoSessao d = sessao_voltar(sessao);
    assert(d.codigo == SESSAO_EXECUCAO && d.erro_memoria == MEM_FALHA_ARENA);
    assert(d.arena.erro_sistema == ENOMEM && d.arena.etapa == ARENA_ETAPA_MMAP);
    VisaoSessao depois = sessao_visao(sessao);
    assert(abertas == 1 && depois.passo == antes.passo);
    assert(depois.atual.blocos == antes.atual.blocos);
    assert(depois.atual.proximo_id == antes.atual.proximo_id);
    assert(depois.atual.ponteiro_next_fit == antes.atual.ponteiro_next_fit);
    assert(depois.ultimo->detalhes.alocacao.id == 4);

    falhar_mapeamento = false;
    assert(sessao_voltar(sessao).codigo == SESSAO_OK && abertas == 1);
    assert(sessao_visao(sessao).ultimo->erro == MEM_SEM_ESPACO_CONTIGUO);
    sessao_destruir(sessao);
    assert(abertas == 0);
    return 0;
}
