#ifndef BENCHMARK_H
#define BENCHMARK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define MIB ((size_t)1024 * 1024)

typedef enum { SEQUENCIAL, ALEATORIO, QUANTOS_PADROES } PadraoAcesso;
typedef enum { COMPARAR, SOMENTE_NORMAL, SOMENTE_HUGE } ModoBenchmark;

typedef struct {
    size_t bytes;
    size_t repeticoes;
    size_t passadas;
    uint64_t semente;
    bool padroes[QUANTOS_PADROES];
    ModoBenchmark modo;
    bool detalhes;
} ConfiguracaoBenchmark;

typedef enum { ARGUMENTOS_OK, ARGUMENTOS_AJUDA, ARGUMENTOS_INVALIDOS } EstadoArgumentos;
EstadoArgumentos ler_configuracao(int argc, char *const argv[],
                                  ConfiguracaoBenchmark *configuracao,
                                  const char **diagnostico);
bool contar_acessos(size_t posicoes, size_t passadas, size_t *acessos);

typedef struct {
    size_t posicoes;
    size_t acessos;
    size_t passo;
    size_t *ordens[QUANTOS_PADROES];
    uint64_t checksum_esperado;
} CargaBenchmark;

typedef struct {
    size_t acessos;
    uint64_t checksum;
} ResultadoCarga;

// A carga é inicialmente vazia. As ordens contêm offsets em bytes.
bool carga_preparar(CargaBenchmark *carga, const ConfiguracaoBenchmark *cfg, size_t passo);
void carga_limpar(CargaBenchmark *carga);
void carga_primeiro_toque(unsigned char *dados, const CargaBenchmark *carga);
ResultadoCarga carga_ler(const volatile unsigned char *dados, const size_t *ordem,
                         size_t posicoes, size_t passadas);
bool carga_validar(ResultadoCarga resultado, size_t acessos, uint64_t checksum);

typedef struct {
    double mediana;
    double minimo;
    double maximo;
} ResumoBenchmark;

double tempo_ms(struct timespec inicio, struct timespec fim);
// Ordena as amostras em lugar. Rejeita tempos não positivos ou não finitos.
bool resumir_tempos(double *amostras, size_t quantidade, ResumoBenchmark *resumo);
bool comparar_tempos(double normal, double huge, double *speedup, double *ganho);

#endif
