.func main 0
    lit r0 10
    call r1 factorial r0
    print r1
    halt
.end

.func factorial 1
    lit r1 1
    le r2 r0 r1
    jz r2 recurse
    ret r1
recurse:
    sub r3 r0 r1
    call r4 factorial r3
    mul r5 r4 r0
    ret r5
.end
