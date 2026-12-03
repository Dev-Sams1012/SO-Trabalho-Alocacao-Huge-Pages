#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sessao.h"

static bool huge_indisponivel(DiagnosticoSessao d)
{
    int erro = d.arena.erro_sistema;
    return d.codigo == SESSAO_EXECUCAO && d.erro_memoria == MEM_FALHA_ARENA &&
           d.arena.etapa == ARENA_ETAPA_MMAP &&
           (erro == ENOMEM || erro == EPERM || erro == EACCES || erro == ENOSYS);
}

static void verificar_fragmentacao(SessaoSimulacao *sessao)
{
    VisaoSessao v = sessao_visao(sessao);
    assert(v.passo == 6 && v.ultimo->erro == MEM_SEM_ESPACO_CONTIGUO);
    assert(v.atual.proximo_id == 4 && v.atual.ponteiro_next_fit == 38);
    assert(v.atual.quantidade_blocos == 4 && v.anterior.quantidade_blocos == 4);
    assert(v.estatisticas.memoria_livre == 38 && v.estatisticas.maior_buraco == 26);
    assert(v.atual.blocos[2].id == 3 && v.atual.blocos[2].inicio == 28);
}

static void verificar_defrag(SessaoSimulacao *sessao)
{
    VisaoSessao v = sessao_visao(sessao);
    assert(v.passo == 10 && v.ultimo->erro == MEM_OK);
    assert(v.atual.quantidade_blocos == 2 && v.atual.blocos[0].tamanho == 48);
    assert(v.atual.blocos[1].id == 1 && v.atual.blocos[1].inicio == 48);
    assert(v.atual.blocos[1].tamanho == 16 && v.atual.proximo_id == 5);
    assert(v.atual.ponteiro_next_fit == 0 && v.estatisticas.percentual_uso == 25);
    assert(v.ultimo->detalhes.desfragmentacao.memoria_deslocada == 16);
    assert(v.ultimo->detalhes.desfragmentacao.ids_movidos[0] == 1);
}

static void testar_carregamento(SessaoSimulacao *sessao)
{
    FILE *arquivo = fopen("sessao-invalido.cmd", "w");
    assert(arquivo);
    assert(fputs("init 8\nshow\nalloc 1 invalido\n", arquivo) >= 0 && fclose(arquivo) == 0);
    DiagnosticoSessao d = sessao_carregar(sessao, "sessao-invalido.cmd");
    assert(d.codigo == SESSAO_SINTAXE && d.linha == 3 && d.sintaxe == SINTAXE_ALGORITMO);
    verificar_defrag(sessao);
    assert(remove("sessao-invalido.cmd") == 0);
    assert(sessao_carregar(sessao, "sessao-invalido.cmd").codigo == SESSAO_ARQUIVO);
    verificar_defrag(sessao);
    assert(sessao_carregar(sessao, ".").codigo == SESSAO_ARQUIVO);
    verificar_defrag(sessao);

    arquivo = fopen("sessao-vazio.cmd", "w");
    assert(arquivo);
    assert(fputs("\xEF\xBB\xBF  # comentário\r\n\r\nshow\nstats\n", arquivo) >= 0);
    assert(fclose(arquivo) == 0);
    assert(sessao_carregar(sessao, "sessao-vazio.cmd").codigo == SESSAO_OK);
    VisaoSessao v = sessao_visao(sessao);
    assert(v.total == 0 && v.passo == 0 && v.atual.tamanho_total == 0);
    assert(sessao_avancar(sessao).codigo == SESSAO_LIMITE);
    assert(remove("sessao-vazio.cmd") == 0);

    // As consultas adicionais são passos válidos; arena pode falhar antes de init.
    arquivo = fopen("sessao-consultas.cmd", "w");
    assert(arquivo);
    assert(fputs("arena\nblocos 0\n", arquivo) >= 0 && fclose(arquivo) == 0);
    assert(sessao_carregar(sessao, "sessao-consultas.cmd").codigo == SESSAO_OK);
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    v = sessao_visao(sessao);
    assert(v.passo == 1 && v.total == 2 && v.ultimo->erro == MEM_NAO_INICIALIZADA);
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    assert(sessao_visao(sessao).ultimo->comando.tipo == COMANDO_BLOCOS);
    assert(sessao_voltar(sessao).codigo == SESSAO_OK);
    assert(sessao_visao(sessao).ultimo->erro == MEM_NAO_INICIALIZADA);
    assert(remove("sessao-consultas.cmd") == 0);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    bool huge = strcmp(argv[1], "huge") == 0;
    BackendArena backend = huge ? ARENA_HUGETLB_2MB : ARENA_NORMAL;
    SessaoSimulacao *sessao = sessao_criar(backend);
    assert(sessao);
    assert(sessao_avancar(sessao).codigo == SESSAO_LIMITE);
    assert(sessao_voltar(sessao).codigo == SESSAO_LIMITE);
    assert(sessao_carregar(sessao, argv[2]).codigo == SESSAO_OK);
    assert(sessao_visao(sessao).total == 10 && sessao_visao(sessao).passo == 0);

    DiagnosticoSessao d = sessao_avancar(sessao);
    InfoArena info;
    EvidenciaArena evidencia;
    if (huge && huge_indisponivel(d)) {
        assert(sessao_visao(sessao).passo == 0 && sessao_visao(sessao).backend == backend);
        assert(sessao_info_arena(sessao, &info, &evidencia) == MEM_NAO_INICIALIZADA);
        printf("HugeTLB indisponível no avanço: errno=%d\n", d.arena.erro_sistema);
        sessao_destruir(sessao);
        return 77;
    }
    assert(d.codigo == SESSAO_OK && sessao_visao(sessao).passo == 1);
    ErroMemoria inspecao = sessao_info_arena(sessao, &info, &evidencia);
    assert(inspecao == MEM_OK || inspecao == MEM_INSPECAO_INDISPONIVEL);
    assert(info.backend == backend && info.capacidade_logica == 64);
    if (inspecao == MEM_OK && (evidencia.campos & SMAPS_VMFLAGS))
        assert(evidencia.hugetlb == huge);

    for (size_t passo = 2; passo <= 10; ++passo) {
        assert(sessao_avancar(sessao).codigo == SESSAO_OK);
        assert(sessao_visao(sessao).passo == passo);
        if (passo == 6)
            verificar_fragmentacao(sessao);
    }
    verificar_defrag(sessao);
    assert(sessao_avancar(sessao).codigo == SESSAO_LIMITE);

    d = sessao_voltar(sessao);
    if (huge && huge_indisponivel(d)) {
        verificar_defrag(sessao);
        printf("HugeTLB sem reserva adicional para replay: errno=%d\n", d.arena.erro_sistema);
        sessao_destruir(sessao);
        return 77;
    }
    assert(d.codigo == SESSAO_OK && sessao_visao(sessao).passo == 9);
    assert(sessao_visao(sessao).ultimo->detalhes.liberacao.id == 4);
    assert(sessao_visao(sessao).atual.blocos[0].inicio == 0);
    for (size_t passo = 8; passo >= 6; --passo) {
        assert(sessao_voltar(sessao).codigo == SESSAO_OK);
        assert(sessao_visao(sessao).passo == passo);
    }
    verificar_fragmentacao(sessao);
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    VisaoSessao v = sessao_visao(sessao);
    assert(v.ultimo->detalhes.alocacao.id == 4 && v.ultimo->detalhes.alocacao.inicio == 38);
    assert(v.ultimo->detalhes.alocacao.quantidade_examinados == 2);
    assert(v.ultimo->detalhes.alocacao.buracos_examinados[0] == 16);
    assert(v.ultimo->detalhes.alocacao.buracos_examinados[1] == 38);

    while (sessao_visao(sessao).passo > 0)
        assert(sessao_voltar(sessao).codigo == SESSAO_OK);
    assert(sessao_voltar(sessao).codigo == SESSAO_LIMITE);
    v = sessao_visao(sessao);
    assert(v.backend == backend && v.total == 10 && !v.ultimo);
    assert(v.atual.tamanho_total == 0 && v.atual.proximo_id == 1);
    assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    assert(sessao_reiniciar(sessao).codigo == SESSAO_OK);
    assert(sessao_visao(sessao).passo == 0);
    for (size_t i = 0; i < 10; ++i)
        assert(sessao_avancar(sessao).codigo == SESSAO_OK);
    verificar_defrag(sessao);

    if (!huge) {
        testar_carregamento(sessao);
    } else {
        assert(sessao_reiniciar(sessao).codigo == SESSAO_OK);
        assert(sessao_visao(sessao).backend == backend);
    }
    sessao_destruir(sessao);
    return EXIT_SUCCESS;
}
