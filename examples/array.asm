; Обращаем порядок четырёх чисел в массиве.
.func main 0
    lit r0 4
    array r1 r0
    lit r2 0
    lit r3 1
fill:
    read r4
    store r1 r2 r4
    add r2 r2 r3
    lt r5 r2 r0
    jnz r5 fill
reverse:
    sub r2 r2 r3
    load r4 r1 r2
    print r4
    jnz r2 reverse
    halt
.end
