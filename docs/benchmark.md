# Benchmark de acesso à memória

O executável compara páginas-base com HugeTLB explícito de 2 MiB no mesmo
binário C17. Páginas-base são a granularidade convencional do sistema. THP
é um mecanismo transparente do kernel. HugeTLB usa um mapeamento explícito
e um pool reservado. A arena normal aplica `MADV_NOHUGEPAGE` para impedir THP.
Os dois modos usam os mesmos offsets lógicos e as mesmas operações.

## Compilar e executar

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc
cmake --build build-release --parallel

./build-release/benchmark/simulador_benchmark --comparar \
  --size-mib 256 --repetitions 7 --passes 64 --seed 42 --padrao ambos

./build-release/benchmark/simulador_benchmark --normal --size-mib 256
./build-release/benchmark/simulador_benchmark --huge --size-mib 256

ctest --test-dir build-release --output-on-failure -R benchmark_
```

Use uma build otimizada sem sanitizadores para as medições. No workspace do
Codex, se o CMake estiver fora do PATH, use
`/workspace/.tooling/alocacao-memoria-cmake/bin/cmake` e o `ctest` do mesmo
diretório.

| Opção | Padrão e efeito |
|---|---|
| `--comparar`, `--normal`, `--huge` | Comparação por padrão, ou uma condição isolada. |
| `--size-mib N` | 256 MiB. Deve ser positivo e alinhado à página-base. HugeTLB e comparação exigem também múltiplo de 2 MiB. |
| `--repetitions N` | 7 amostras por backend e padrão. |
| `--passes N` | 64 passadas completas por amostra. Aumente para medições muito curtas. |
| `--seed N` | 42. Inteiro decimal sem sinal de até 64 bits, inclusive zero. |
| `--padrao ambos\|sequencial\|aleatorio` | Ambos por padrão. |
| `--detalhes` | Exibe diagnósticos de mapeamento, amostras individuais e checksums. |
| `--ajuda`, `--help` | Mostra o uso. |

Códigos de saída: `0` indica medição solicitada concluída ou ajuda,
`2` indica configuração inválida e `3` indica execução incompleta,
incluindo impossibilidade de confirmar o mapeamento ou divergência da carga.

## Como a medição funciona

1. O programa cria as ordens de acesso uma vez. A sequencial segue os
   offsets crescentes. A pseudoaleatória usa Fisher–Yates com SplitMix64
   para permutar exatamente os mesmos offsets. Ambas usam o mesmo laço
   de leitura dos vetores de offsets.
2. Para cada amostra, o programa cria um gerenciador e inicializa a arena
   solicitada. First Fit aloca um único bloco com a capacidade lógica total.
   O benchmark usa a vista emprestada do bloco e descarta a vista ao destruir
   o gerenciador.
3. O primeiro toque escreve um byte determinístico por página-base relevante.
   Na configuração padrão com página-base de 4 KiB, são 65.536 posições.
   O programa inspeciona a VMA após o toque. O modo normal exige tamanho de
   página-base confirmado, `ht` ausente, `nh` presente e `AnonHugePages` zero.
   HugeTLB exige `ht` e `KernelPageSize` de 2 MiB. Os demais campos,
   incluindo `MMUPageSize` e a contabilização HugeTLB, são exibidos quando
   disponíveis.
4. Antes da medição de cada padrão, uma passada aquece a mesma região naquele
   padrão. `CLOCK_MONOTONIC` delimita o laço das passadas medidas. A carga lê
   por uma vista `volatile const unsigned char *` e acumula um checksum de
   64 bits. A quantidade de acessos é limitada para evitar overflow da soma.
   O resultado é conferido com o valor esperado fora da medição.
5. O programa destrói a arena ao fim da amostra. Em comparação, alterna a
   ordem dos backends entre pares. Há apenas uma arena principal por vez.
   O tempo de `init` inclui o mapeamento e o estado inicial. O de `alloc`
   mede First Fit. O primeiro toque é registrado separadamente.

A medição de acesso exclui preparação, aquecimento, inspeção da VMA,
validação e impressão. O resumo apresenta o tamanho de página verificado,
a contagem de amostras válidas e as medianas em milissegundos lado a lado.
O ganho mostra a redução percentual em relação à mediana sem Huge Pages.
Um valor negativo indica que HugeTLB levou mais tempo. Se um backend
estiver indisponível, a tabela mantém a mediana disponível e omite o ganho.
Use `--detalhes` para consultar os tempos individuais, mínimo, máximo,
nanossegundos por acesso, evidência de `smaps` e checksum.
Cache, prefetch, TLB, escalonamento e outros
processos podem afetar os resultados. A afinidade de CPU é herdada do
processo lançador.

## Preparar uma máquina Linux

### Consultas sem alterar o sistema

```sh
getconf PAGESIZE
grep -i huge /proc/meminfo
ls /sys/kernel/mm/hugepages/
pool=/sys/kernel/mm/hugepages/hugepages-2048kB
cat "$pool/nr_hugepages" "$pool/free_hugepages" "$pool/resv_hugepages"
cat /proc/sys/vm/hugetlb_shm_group
cat /proc/self/cgroup
```

A quantidade necessária é o comprimento mapeado dividido por 2 MiB, com
arredondamento para cima quando houver sobra. **256 MiB exigem 128 páginas
HugeTLB de 2 MiB**. O benchmark reserva uma arena principal por amostra,
sequencialmente. Outras execuções simultâneas ou páginas reservadas por
terceiros precisam de capacidade separada. Reserve também memória
convencional para a execução normal e as tabelas de offsets. Com páginas-base
de 4 KiB e ponteiros de 64 bits, as duas tabelas de offsets para uma arena de 256 MiB somam 1 MiB.

### Alteração administrativa manual

Em um host onde você tem autorização, registre o valor anterior e combine a
reserva com quem administra o pool. O exemplo abaixo pede 128 páginas
**adicionais** ao total atual para disponibilizar a carga padrão. Confira os
valores efetivos após a operação, pois a reserva dinâmica pode ser parcial
ou falhar por falta de memória contígua.

```sh
pool=/sys/kernel/mm/hugepages/hugepages-2048kB
hugetlb_pool_anterior=$(cat "$pool/nr_hugepages")
printf '%s\n' "$((hugetlb_pool_anterior + 128))" | sudo tee "$pool/nr_hugepages"
cat "$pool/nr_hugepages" "$pool/free_hugepages" "$pool/resv_hugepages"
```

O processo pode precisar de `CAP_IPC_LOCK` ou pertencer ao grupo autorizado
por `vm.hugetlb_shm_group`, conforme a política da máquina. Confira limites
HugeTLB do cgroup efetivo, como `hugetlb.2MB.max` e, onde disponível,
`hugetlb.2MB.rsvd.max`. Um pool global disponível ainda pode ser insuficiente
para o processo restringido por permissões ou cgroup.

Ao terminar, encerre suas execuções e confira com o administrador se nenhuma
reserva adicional está sendo usada por outros processos e se o total não foi
ajustado por terceiros durante o teste. Só então restaure o valor guardado na
mesma sessão e confira o total efetivo:

```sh
printf '%s\n' "$hugetlb_pool_anterior" | sudo tee "$pool/nr_hugepages"
cat "$pool/nr_hugepages" "$pool/free_hugepages"
```

O benchmark não ajusta o kernel. Em um host sem pool ou permissão, a execução
comparativa informa a falha e omite tempo HugeTLB, speedup e ganho quando não
há medição válida dessa condição. O teste condicionado a HugeTLB real fica
marcado como pulado. A presença do pool por si só não comprova o mapeamento
da arena, que é verificado na VMA do próprio processo.
