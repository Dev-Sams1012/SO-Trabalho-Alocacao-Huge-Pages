# Simulador de Alocação de Memória com Huge Pages

Trabalho de laboratório de Sistemas Operacionais. Este projeto porta para
C17/Linux o [simulador C++23 do Trabalho 02](https://github.com/Dev-Sams1012/SO-Trabalho-02-Alocacao-de-Memoria),
mantém First, Best, Worst e Next Fit e acrescenta uma arena real respaldada por
páginas convencionais ou HugeTLB de 2 MiB. A CLI executa comandos, a TUI permite
inspecionar roteiros passo a passo e o benchmark mede a mesma carga nos dois
backends.

**Equipe:** Jonathan Duarte Uchoa e Samuel Augusto de Abreu.

## Compilar e testar

Requisitos: Linux, compilador C17, CMake 3.20 ou superior e ferramenta de build
como Make. A TUI usa um terminal ANSI e não depende de biblioteca gráfica.
Python 3 é opcional para os testes da TUI em pseudoterminal.

```sh
cmake -S . -B build -DCMAKE_C_COMPILER=gcc
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`BUILD_TUI` é `ON` por padrão. Para uma build otimizada ou para excluir
somente a interface visual:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBUILD_TUI=ON
cmake --build build-release --parallel

cmake -S . -B build-sem-tui -DBUILD_TUI=OFF
cmake --build build-sem-tui --parallel
ctest --test-dir build-sem-tui --output-on-failure
```

Para verificar memória e comportamento indefinido:

```sh
cmake -S . -B build-san -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined -no-pie"
cmake --build build-san --parallel
ctest --test-dir build-san --output-on-failure
```

## CLI

```sh
./build/cli/simulador_cli
./build/cli/simulador_cli --normal scripts/apresentacao.cmd
./build/cli/simulador_cli --huge scripts/apresentacao.cmd
printf 'init 64\narena\nstats\n' | ./build/cli/simulador_cli --normal
```

Sem caminho, o programa lê de `stdin` e escreve o prompt em `stderr`. Com
um caminho, ecoa os comandos na saída. O backend padrão é normal. Use `--`
antes de um caminho que começa por hífen.

| Comando | Operação |
|---|---|
| `init <tamanho>` | Cria uma arena com a capacidade lógica em bytes. |
| `alloc <tamanho> <first\|best\|worst\|next>` | Aloca no início do buraco escolhido. |
| `freeid <id>` ou `freeaddr <endereço>` | Libera pelo ID ou offset inicial e une os buracos adjacentes. |
| `defrag <init\|end\|opt>` | Compacta os blocos e informa o custo em bytes movidos. |
| `show` e `stats` | Mostram o mapa e as estatísticas lógicas. Antes de `init`, as estatísticas são zero. |
| `arena` | Exibe a configuração da arena e os campos observados na VMA. |
| `blocos <índice>` | Lista até 32 blocos, a partir de um índice começando em zero. |
| `exit`, `quit` ou `sair` | Encerra a CLI. EOF também encerra. |

Palavras reservadas aceitam maiúsculas e minúsculas. O leitor aceita linhas
longas, CRLF e BOM UTF-8 na primeira linha. Linhas vazias e comentários
inteiros iniciados por `#` são ignorados. Os números são decimais sem sinal.
A CLI imprime erros de sintaxe e domínio e continua na próxima linha.
Argumentos inválidos da CLI ou falhas de entrada/saída retornam status não
zero. Em arenas de até 256 bytes, `show` exibe um caractere por byte. Acima
disso, apresenta um resumo e indica como paginar com `blocos <índice>`.

## TUI

```sh
./build/app/simulador_tui --normal scripts/apresentacao.cmd
./build/app/simulador_tui --huge --intervalo-ms 800 scripts/apresentacao.cmd
```

A tela segue o layout da TUI do Trabalho 02: mapa em blocos coloridos,
observações do passo, tabela, estatísticas e botões clicáveis. O caminho é opcional. A tecla `o` abre outro roteiro dentro da TUI. Use um
terminal ANSI com pelo menos 80 colunas e 24 linhas para a demonstração.
`NO_COLOR=1` desabilita as cores e preserva os textos. O intervalo padrão
é 1 s.

| Tecla | Ação |
|---|---|
| `l` ou seta direita, `h` ou seta esquerda | Avança ou volta e pausa a reprodução. |
| `p` ou espaço | Reproduz ou pausa. A reprodução para no último passo. |
| `r` | Reinicia no passo zero e mantém roteiro e backend. |
| `o` | Pede o caminho de outro roteiro. Enter carrega e Esc cancela. |
| `v`, `[` e `]` | Alterna a tabela atual/anterior e navega pelas páginas. |
| `i` | Muda o intervalo, em segundos (ex.: `0,5`). |
| `?` | Mostra ou oculta a ajuda. |
| `q`, Esc ou Ctrl+D | Encerra. |

O roteiro inteiro é validado antes de substituir a sessão. A TUI exibe
mapa e estatísticas continuamente, então `show` e `stats` não contam passos.
Uma falha de domínio conta como passo e preserva a memória. Falhas de
infraestrutura, como falta de Huge Pages, pausam sem consumir o passo.
Voltar reexecuta o prefixo do roteiro num gerenciador candidato e publica o
resultado apenas se o replay for bem-sucedido.

## Benchmark e Huge Pages

```sh
./build-release/benchmark/simulador_benchmark --normal --size-mib 2 --repetitions 2 --passes 4
./build-release/benchmark/simulador_benchmark --comparar
```

A configuração comparativa padrão usa uma arena de 256 MiB, 7 amostras
e 64 passadas de leitura sequencial. Ela exige **128 páginas HugeTLB livres de
2 MiB**. O modo normal usa páginas-base com THP desabilitado. O diagnóstico
da arena distingue capacidade lógica, comprimento mapeado e evidência em
`smaps`. Não há fallback de HugeTLB para páginas convencionais. O retorno por
replay e a reinicialização podem exigir reservas adicionais temporárias.

Em um host sem pool HugeTLB, o modo normal continua funcionando e a
comparação incompleta retorna status 3. Veja como verificar o mapeamento,
reservar e restaurar o pool manualmente e interpretar as métricas na
[metodologia de benchmark](docs/benchmark.md).

## Estrutura e apresentação

- `core/`, `alocadores/` e `arena/` implementam operações sobre blocos, seleção de buracos e mapeamentos Linux.
- `io/` e `simulacao/` reúnem parser, leitor, executor e sessão.
- `cli/`, `app/` e `benchmark/` geram os três executáveis.
- `tests/` cobre os módulos e fluxos integrados. `scripts/` contém os roteiros do Trabalho 02 e o exemplo da apresentação.

Veja a [arquitetura](docs/arquitetura.md) e o [roteiro de apresentação](docs/apresentacao.md).
