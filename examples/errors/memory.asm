; С --heap=4 оба массива одновременно не поместятся.
.func main 0
    lit r0 2
    array r1 r0
    array r2 r0
    print r1
    print r2
    halt
.end
