; Ошибка на глубине трёх кадров, выбор первого подходящего обработчика.
.func main 0
    .catch start finish ZeroDivision recover r5
    .catch start finish * other r6
    lit r0 0
start:
    call r1 middle r0
finish:
    print r1
    halt
recover:
    print r5
    lit r0 2
    jmp start
other:
    print r6
    halt
.end

.func middle 1
    call r0 divide r0
    ret r0
.end

.func divide 1
    lit r1 84
    div r2 r1 r0
    ret r2
.end
