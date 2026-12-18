; Автоматическая сборка. Сохраняем массив и создаём 10 000 циклов.
.func main 0
    lit r0 1
    lit r1 0
    array r2 r0
    lit r3 2026
    store r2 r1 r3
    lit r4 10000
loop:
    array r5 r0
    store r5 r1 r5
    null r5
    sub r4 r4 r0
    jnz r4 loop
    load r6 r2 r1
    print r6
    halt
.end
