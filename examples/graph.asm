; Три узла занимают по 3 ячейки. Первый образует недостижимый цикл.
.class Node - value next
.func main 0
    new r0 Node
    set r0 next r0
    new r1 Node
    new r2 Node
    set r1 next r2
    set r2 next r1
    lit r3 42
    set r2 value r3
    null r0
    null r2
    ; Две ссылки на A в разных кадрах. B доступен только через A.next.
    call r4 visit r1
    get r5 r4 next
    eq r6 r1 r5
    print r6
    get r7 r4 value
    print r7
    null r1
    null r4
    null r5
    gc
    halt
.end

.func visit 1
    gc
    get r1 r0 next
    ret r1
.end
