#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <stdio.h>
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

int main(void)
{
    FILE *arquivo = fopen("restauracao.cmd", "w");
    assert(arquivo);
    assert(fputs("init 64\nalloc 16 next\ninit 8192\nalloc 4 first\n", arquivo) >= 0);
    assert(fclose(arquivo) == 0);
    SessaoSimulacao *sessao = sessao_criar(ARENA_NORMAL);
    assert(sessao && sessao_carregar(sessao, "restauracao.cmd").codigo == SESSAO_OK);
    for (size_t i = 0; i < 4; ++i)
        assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    assert(abertas == 1);

    // Voltar sem mudar a capacidade não mapeia memória nova.
    falhar_mapeamento = true;
    assert(sessao_voltar(sessao).codigo == SESSAO_OK && abertas == 1);
    VisaoSessao antes = sessao_visao(sessao);
    assert(antes.passo == 3 && antes.atual.tamanho_total == 8192);

    // Desfazer um init exige outra arena; a falha preserva a sessão.
    DiagnosticoSessao d = sessao_voltar(sessao);
    assert(d.codigo == SESSAO_EXECUCAO && d.erro_memoria == MEM_FALHA_ARENA);
    assert(d.arena.erro_sistema == ENOMEM && d.arena.etapa == ARENA_ETAPA_MMAP);
    VisaoSessao depois = sessao_visao(sessao);
    assert(abertas == 1 && depois.passo == antes.passo);
    assert(depois.atual.blocos == antes.atual.blocos);
    assert(depois.atual.tamanho_total == 8192);

    falhar_mapeamento = false;
    assert(sessao_voltar(sessao).codigo == SESSAO_OK && abertas == 1);
    depois = sessao_visao(sessao);
    assert(depois.passo == 2 && depois.atual.tamanho_total == 64);
    assert(depois.atual.proximo_id == 2 && depois.atual.ponteiro_next_fit == 16);
    assert(depois.ultimo->detalhes.alocacao.id == 1);

    // Reiniciar não precisa mapear: apenas fecha a arena.
    falhar_mapeamento = true;
    assert(sessao_reiniciar(sessao).codigo == SESSAO_OK && abertas == 0);
    assert(sessao_visao(sessao).atual.tamanho_total == 0);
    sessao_destruir(sessao);
    assert(remove("restauracao.cmd") == 0);
    return 0;
}
