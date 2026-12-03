**Equipe:**
- Jonathan Duarte Uchoa
- Samuel Augusto de Abreu

## Núcleo lógico em C17

Esta etapa implementa inicialização, alocação (First, Best, Worst e Next Fit),
liberação por ID ou endereço, coalescência e estatísticas. Os blocos são
metadados de uma memória lógica, com offsets e tamanhos em bytes.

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
