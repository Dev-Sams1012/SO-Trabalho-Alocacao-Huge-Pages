# Roteiro de apresentação

## A. Prepare a máquina Linux

1. Confira o tamanho de página-base e o pool de 2 MiB.
   ```sh
   getconf PAGESIZE
   grep -i huge /proc/meminfo
   cat /sys/kernel/mm/hugepages/hugepages-2048kB/free_hugepages
   ```
2. A configuração de benchmark de 256 MiB precisa de **128 páginas de 2 MiB
   livres** para uma arena. Se precisar de reserva ou permissão, siga a
   [preparação manual do host](benchmark.md#preparar-uma-máquina-linux).
   Registre a configuração anterior e considere os demais usuários do pool.
3. Compile em Release e rode os testes.
   ```sh
   cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBUILD_TUI=ON
   cmake --build build-release --parallel
   ctest --test-dir build-release --output-on-failure
   ```
   Confira o teste de arena, o de sessão e o de benchmark com HugeTLB real.
   Um teste pulado indica que a condição ainda não foi demonstrada.

## B. Mostre o simulador

```sh
./build-release/app/simulador_tui --normal --intervalo-ms 700 scripts/apresentacao.cmd
```

- Avance com a seta direita ou `l`. Nos quatro primeiros passos, o simulador
  inicializa 64 bytes e aloca blocos em @0, @16 e @28.
- Após liberar o ID 2, mostre o pedido de 28 bytes que falha. Há 38 bytes
  livres, mas o maior buraco tem 26 bytes. A falha conta como passo. Use
  `h` e depois `l` para reproduzir a mesma falha com os mesmos offsets.
- Avance para Worst Fit. O próximo bloco recebe ID 4 e começa em @38.
  Mostre os buracos examinados e o escolhido, na tabela anterior com `v`.
- Nas liberações seguintes, observe a coalescência. No último passo,
  `defrag init` move o ID 1 de @0 para @48, contabiliza 16 bytes movidos,
  deixa 48 bytes livres no início e zera o cursor.
- Use `p` para reproduzir e pausar, `r` para reiniciar e `q` para sair.

O mesmo roteiro roda pela CLI, que também executa os comandos finais de
consulta:

```sh
./build-release/cli/simulador_cli --normal scripts/apresentacao.cmd
```

## C. Mostre a diferença entre os backends

```sh
printf 'init 64\nalloc 16 first\narena\n' | ./build-release/cli/simulador_cli --normal
printf 'init 64\nalloc 16 first\narena\n' | ./build-release/cli/simulador_cli --huge
```

Compare o mesmo ID, offset e tamanho lógico. A capacidade solicitada é de
64 bytes nos dois casos. O comprimento mapeado depende do backend. Confira
`ht` e o tamanho de página em `smaps`. Para demonstrar também a navegação
HugeTLB, use a TUI com `--huge`. Deixe reserva para duas arenas durante o
replay deste roteiro, e capacidade adicional se o roteiro usado reinicializar
a arena no prefixo.

## D. Meça os tempos

```sh
./build-release/benchmark/simulador_benchmark --comparar \
  --size-mib 256 --repetitions 7 --passes 64 --seed 42 --padrao ambos
```

Mostre as medianas normal e HugeTLB para a mesma carga. A ordem sequencial
e a pseudoaleatória acessam os mesmos offsets. Compare os checksums e a
evidência de ambos os mapeamentos. O speedup é a razão normal/HugeTLB e um
ganho negativo significa que HugeTLB foi mais lento nessa medição. Os tempos
comparativos representam leituras após o primeiro toque e o aquecimento.

No Codex o pool estava vazio e a condição HugeTLB retornou `ENOMEM`. É
necessário colher os resultados comparativos na máquina habilitada da
apresentação. Se a comparação ficar incompleta, mostre o diagnóstico e
identifique as medições que realmente foram concluídas.

## E. Encerre e indique o código

Saia da TUI com `q` e deixe o benchmark terminar. Se houve alteração
administrativa, restaure a configuração anterior conforme
[benchmark.md](benchmark.md#alteração-administrativa-manual), depois de
conferir as reservas de outros processos.

Se pedirem o código, mostre [as estratégias](../alocadores/src/alocadores.c),
[a arena](../arena/src/arena_linux.c), [a desfragmentação](../core/src/desfragmentacao.c),
[o replay](../simulacao/src/sessao.c) e [a medição](../benchmark/src/experimento.c).
