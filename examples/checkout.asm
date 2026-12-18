; Касса книжной ярмарки. В комплекте две книги, у второй скидка 25%.
.class Book - price
.class SaleBook Book discount
.method Book cost book_cost
.method SaleBook cost discounted_cost
.const HUNDRED 100

.func main 0
    .catch begin ready Input bad_input r10
    .catch begin ready User bad_input r10
    text r0 "Сколько комплектов?"
    print r0
begin:
    read r1
    call r1 validate r1
ready:
    lit r2 2
    array r3 r2
    new r4 Book
    lit r5 400
    set r4 price r5
    lit r6 0
    store r3 r6 r4
    new r4 SaleBook
    lit r5 600
    set r4 price r5
    lit r5 25
    set r4 discount r5
    lit r7 1
    store r3 r7 r4
    null r4

    lit r8 0
    len r2 r3
next:
    ge r9 r6 r2
    jnz r9 done
    load r4 r3 r6
    invoke r5 cost r4 r1
    add r8 r8 r5
    add r6 r6 r7
    jmp next
done:
    text r0 "Итого, руб. "
    write r0
    print r8
    halt
bad_input:
    print r10
    halt
.end

.func validate 1
    lit r1 1
    lt r2 r0 r1
    jnz r2 invalid
    lit r1 10000
    gt r2 r0 r1
    jnz r2 invalid
    ret r0
invalid:
    text r0 "Количество должно быть от 1 до 10000"
    throw r0
.end

; r0 — книга, r1 — количество
.func book_cost 2
    get r2 r0 price
    mul r2 r2 r1
    ret r2
.end

.func discounted_cost 2
    call r2 book_cost r0 r1
    get r3 r0 discount
    lit r4 HUNDRED
    sub r3 r4 r3
    mul r2 r2 r3
    div r2 r2 r4
    ret r2
.end
