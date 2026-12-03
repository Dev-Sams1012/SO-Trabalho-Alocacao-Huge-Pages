# Arquitetura

A porta em C17 preserva o núcleo lógico do simulador C++23 e associa aos
offsets uma região real de memória virtual Linux. A diferença entre blocos
lógicos e páginas do sistema é central. Um bloco pode medir poucos bytes
ou atravessar páginas. A escolha do buraco é independente da granularidade
usada para respaldar a região.

## Domínio e memória real

- [Modelos de memória](../core/include/modelos_memoria.h) são structs e enums.
  O gerenciador opaco em [gerenciador_memoria.c](../core/src/gerenciador_memoria.c)
  é dono de um vetor dinâmico de metadados e da arena. Criação, crescimento
  e destruição dos recursos são explícitos.
- O vetor ordenado cobre toda a quantidade solicitada, sem lacunas ou
  sobreposições. Buracos têm ID zero. IDs alocados são positivos e sequenciais.
  A liberação une vizinhos livres. Falhas preservam o layout, os IDs e o
  ponteiro do Next Fit.
- [As estratégias](../alocadores/src/alocadores.c) substituem classes virtuais
  por funções escolhidas por uma tabela. Elas consultam a vista do vetor,
  retornam o índice escolhido e registram a ordem de exame. O gerenciador
  converte índices examinados em offsets antes da divisão do buraco. Todo
  `alloc` bem-sucedido move o cursor para o fim do novo bloco, seja qual for
  a estratégia. Next Fit examina integralmente um buraco que contém o cursor
  e dá a volta ao início se necessário.
- [A arena Linux](../arena/src/arena_linux.c) encapsula `mmap` e `munmap`.
  No modo normal, `MADV_NOHUGEPAGE` é aplicado antes do primeiro toque.
  No modo HugeTLB, o programa pede explicitamente páginas de 2 MiB e
  propaga a falha do kernel sem fallback. O comprimento arredondado do
  mapeamento nunca aumenta a capacidade lógica. A VMA pode ser inspecionada
  em `/proc/self/smaps` pela API do gerenciador.
- `memoria_ler` e `memoria_escrever` validam ID, offset e intervalo. A
  vista `memoria_vista_dados`, usada pelo benchmark, é emprestada. O
  chamador não libera seus bytes e precisa descartá-la após operações
  que invalidam o bloco. Liberar um bloco devolve o intervalo ao simulador,
  mantendo o mapeamento. Uma nova alocação pode encontrar bytes do uso anterior.

## Desfragmentação

[O planejador](../core/src/desfragmentacao.c) preserva IDs, tamanhos e ordem
relativa. INIT acumula o livre no início, END no fim, e OPT usa custos de
prefixo e sufixo para avaliar um único buraco. Em empate, vale o maior ponto
de divisão. A métrica soma o tamanho de cada bloco cujo endereço inicial
mudou. O cursor do Next Fit volta a zero.

O plano reserva recursos antes de alterar os dados. Cada movimentação usa
`memmove`. O prefixo se move em ordem crescente para a esquerda, o sufixo
em ordem decrescente para a direita. Essa ordem evita sobrescrever a origem de
outro bloco que ainda precisa ser movido. O gerenciador publica o novo layout
após os movimentos.

## Entrada, execução e apresentação

[Parser e leitor](../io/) tratam sintaxe e entrada. O parser produz um
`Comando` com `enum` discriminante e `union`, substituindo o
`std::variant` do C++. O [executor](../simulacao/src/executor_comandos.c)
faz o despacho para o gerenciador e devolve erro ou dados estruturados. O
resultado possui os vetores retornados por alocação e desfragmentação.
A [formatação compartilhada](../simulacao/src/formatacao.c) interpreta
esses resultados para CLI e TUI e fica em um alvo separado do executor.

A [CLI](../cli/src/main.c) processa linhas à medida que chegam. A
[sessão visual](../simulacao/src/sessao.c) lê e valida todo o roteiro antes
de trocar a sessão ativa. `show` e `stats` são ignorados como passos,
conforme a referência. Comandos válidos que falham por domínio são
registrados e exibidos. Falhas de recursos, mapeamento ou inconsistência
interrompem o passo e preservam o estado anterior.

## Sessão, replay e terminal

O roteiro possui os comandos tipados, os textos originais e suas linhas.
Cada passo contado guarda o código de resultado para conferência no
replay. A sessão retém somente o último resultado e a cópia dos metadados
do layout imediatamente anterior para renderizar os destaques. Não há
snapshot integral da arena a cada passo.

Para voltar, um gerenciador candidato reexecuta o prefixo até o destino
com o mesmo backend. O histórico leve permite detectar falhas de domínio
divergentes. Se o replay falhar, o candidato é destruído e a sessão ativa
continua válida. O custo cresce com o número de passos reexecutados. Pode
haver uma arena ativa e uma candidata simultaneamente, e um `init` dentro
do replay ainda pode precisar preparar outra arena antes da troca. No
modo HugeTLB, essas arenas simultâneas precisam de páginas adicionais.
O replay é determinístico para os comandos do roteiro. Alterações de
conteúdo feitas externamente não fazem parte do histórico. Os comandos
textuais atuais não incluem escritas de conteúdo.

[A TUI](../app/src/main.c) usa ANSI, `termios`, `poll` e
`CLOCK_MONOTONIC`, numa única thread. A reprodução é temporizada, para
no fim e pausa em ações manuais. A configuração do terminal é restaurada
na saída e em interrupções tratadas, como SIGINT e SIGTERM. SIGTSTP encerra
a interface de forma limpa. A interface não consegue restaurar o terminal
após um sinal incontornável, como SIGKILL.

[O renderizador](../app/src/visual.c) mapeia cada coluna a um offset da
arena lógica e limita a barra a 96 colunas ou à largura disponível. Blocos
pequenos podem ficar abaixo da resolução do mapa e continuam acessíveis
na tabela paginada. Os mapas antes/depois e os símbolos de busca,
escolha, alocação, liberação, coalescência e movimento usam os resultados
reais do executor. A tabela anterior mostra a ordem completa de exame dos
buracos por meio da paginação. `NO_COLOR` mantém os símbolos sem cores.

## Benchmark

O [benchmark](../benchmark/src/experimento.c) usa o gerenciador e First Fit
para obter a mesma carga real nos dois backends. Mede com relógio monotônico,
após primeiro toque e aquecimento, e confere checksums e evidência da VMA.
O executável não depende da TUI nem da sessão. A metodologia, configuração
e preparação do host estão em [benchmark.md](benchmark.md).
