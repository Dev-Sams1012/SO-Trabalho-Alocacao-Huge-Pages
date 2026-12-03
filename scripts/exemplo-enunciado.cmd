# Sessão de exemplo do enunciado (memória de 64 bytes).
# Na CLI, o show no final imprime o mapa e as estatísticas;
# na TUI ele é ignorado, pois a tela já mostra os dois.
init 64
alloc 10 first
alloc 8 first
freeid 2
alloc 6 best
show
# Esperado: id=1 @0 +10B e id=3 @10 +6B.
# Ocupado 16 B | Livre 48 B | Buracos 1 | Maior buraco 48 | Uso efetivo 25.00%
