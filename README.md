**Equipe:**
- Jonathan Duarte Uchoa
- Samuel Augusto de Abreu

## Núcleo em C17

Esta etapa implementa inicialização, alocação (First, Best, Worst e Next Fit),
liberação por ID ou endereço, coalescência, estatísticas e desfragmentação
INIT, END e OPT. Os metadados ficam separados dos dados. Blocos lógicos têm
offsets e tamanhos em bytes e referenciam uma arena de memória virtual Linux.

### Compilar e testar

Em Linux, com GCC, CMake 3.20 ou superior e uma ferramenta de build (por
exemplo, GNU Make), execute na raiz do repositório:

```sh
cmake -S . -B build -DCMAKE_C_COMPILER=gcc
cmake --build build
ctest --test-dir build --output-on-failure
```

A suíte confere invariantes, casos dos roteiros do simulador C++ e falhas
simuladas de alocação de recursos. Para compilar com os sanitizadores de
memória e de comportamento indefinido, use um diretório separado:

```sh
cmake -S . -B build-san -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined -no-pie"
cmake --build build-san
ctest --test-dir build-san --output-on-failure
```

O alvo `core` oferece a API do gerenciador em
[`core/include/gerenciador_memoria.h`](core/include/gerenciador_memoria.h).
As estratégias usam o estado somente para leitura. Chame
`resultado_alocacao_limpar` depois de usar o resultado de uma alocação e
`memoria_destruir` ao terminar de usar o gerenciador.

## Arena Linux e acesso aos dados

- `memoria_init(memoria, tamanho)` usa páginas convencionais. A arena é
  anônima, privada, de leitura e escrita. `MADV_NOHUGEPAGE` é aplicado antes
  do primeiro acesso. Uma falha em `madvise` é devolvida ao chamador.
- `memoria_init_com_backend(memoria, tamanho, ARENA_HUGETLB_2MB, &diag)`
  solicita páginas HugeTLB explícitas de 2 MiB. Se a chamada falhar,
  `DiagnosticoArena` informa a etapa e o `errno`. O backend solicitado
  permanece explícito em toda inicialização.
- `memoria_info_arena` informa capacidade lógica, comprimento mapeado,
  backend e tamanho da página solicitado. Uma capacidade lógica de 100
  bytes continua oferecendo 100 bytes mesmo que o mapeamento seja de 4 KiB
  ou 2 MiB. A arena é liberada com o comprimento mapeado.
- A reinicialização prepara uma nova arena e os metadados antes de liberar
  a arena anterior. Isso pode manter dois mapeamentos simultâneos. Falhas
  na preparação preservam layout, IDs, cursor e conteúdo anteriores.
- `memoria_escrever` e `memoria_ler` copiam bytes por ID e offset relativo.
  O intervalo deve estar inteiro no bloco alocado. Uma cópia de tamanho zero
  permite buffer nulo e offset igual ao tamanho. O acesso é feito por cópia,
  sem expor ponteiros emprestados para os dados. Após `free`, o ID deixa de
  dar acesso aos dados. O intervalo lógico volta ao simulador e o
  mapeamento permanece ativo. Um novo bloco pode receber bytes já usados no
  intervalo, então escreva seu conteúdo antes de depender desses valores.

A API `memoria_defrag` mantém IDs, tamanhos e ordem relativa. INIT coloca o
espaço livre no início, END no fim, e OPT minimiza a soma dos tamanhos dos blocos
movidos, com desempate pelo maior ponto de divisão. O planejamento reserva todos
os recursos antes de modificar os dados. Em seguida, `memmove` desloca o
prefixo à esquerda em ordem crescente e o sufixo à direita em ordem decrescente,
preservando as origens ainda não copiadas. Ao finalizar, o cursor do Next Fit
volta a zero. Libere os IDs do resultado com
`resultado_desfragmentacao_limpar`.

### Verificar HugeTLB e executar os testes

Confira a reserva de páginas de 2 MiB e execute os testes específicos:

```sh
grep -E 'HugePages_|Hugepagesize|Hugetlb' /proc/meminfo
cat /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages
cat /sys/kernel/mm/hugepages/hugepages-2048kB/free_hugepages
ctest --test-dir build -V -R 'arena|defrag'
```

O teste `arena_hugetlb_real` tenta mapear, tocar e liberar HugeTLB de 2 MiB.
Em caso de indisponibilidade do pool ou de permissão, aparece como
`Skipped`, com o diagnóstico do sistema. Na instância usada para este PR,
o pool estava vazio e `mmap` retornou `ENOMEM`. O teste normal e o teste
de falhas injetadas rodam sem reserva HugeTLB. A reserva e a permissão
para usar o pool devem ser preparadas em um host habilitado.

`memoria_inspecionar_arena` consulta a VMA correspondente em
`/proc/self/smaps`. A máscara de campos indica quais valores foram
observados, incluindo as flags `ht` (HugeTLB) e `nh` (sem THP), os
tamanhos de página do kernel e da MMU e a contabilização de páginas
grandes. A ausência de um campo ou de acesso ao arquivo significa que
essa evidência está indisponível. O estado global do pool, por si só,
não comprova como a arena do processo foi mapeada.
