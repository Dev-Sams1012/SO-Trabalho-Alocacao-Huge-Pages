# 64 bytes. First, Best e Next Fit criam blocos em @0, @16 e @28.
init 64
alloc 16 first
alloc 12 best
alloc 10 next

# Livre total: 38 B. Maior buraco: 26 B. O pedido contíguo de 28 B falha.
freeid 2
alloc 28 first

# O maior buraco começa em @38. A falha anterior não consumiu o ID 4.
alloc 8 worst

# A última liberação une os buracos dos dois lados.
freeaddr 28
freeid 4

# Desloca o id=1 de @0 para @48. São 16 bytes movidos e o cursor volta a 0.
defrag init
show
stats
