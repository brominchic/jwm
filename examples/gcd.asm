; Алгоритм Евклида для неотрицательных чисел.
.func main 0
    read r0
    read r1
    lit r2 0
again:
    ne r3 r1 r2
    jz r3 done
    mod r4 r0 r1
    mov r0 r1
    mov r1 r4
    jmp again
done:
    print r0
    halt
.end
