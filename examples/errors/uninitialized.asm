.func main 0
    read r0
    jz r0 output
    lit r1 42
output:
    print r1
    halt
.end
