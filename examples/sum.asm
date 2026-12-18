; Сумма от 1 до n. При n <= 0 сумма равна нулю.
.func main 0
    read r0
    lit r1 0
    lit r2 1
    lit r3 0
loop:
    le r4 r0 r3
    jnz r4 done
    add r1 r1 r0
    sub r0 r0 r2
    jmp loop
done:
    print r1
    halt
.end
