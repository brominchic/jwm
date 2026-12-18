.class Counter - count
.class StepCounter Counter step
.method Counter tick tick
.method StepCounter tick tick_step
.method Counter value value

.func main 0
    new r0 StepCounter
    lit r1 10
    set r0 count r1
    lit r1 3
    set r0 step r1
    is r2 r0 Counter
    print r2
    invoke r2 tick r0
    invoke r2 tick r0
    invoke r3 value r0
    print r3
    halt
.end

.func tick 1
    lit r1 1
    get r2 r0 count
    add r2 r2 r1
    set r0 count r2
    ret r2
.end

.func tick_step 1
    get r1 r0 step
    get r2 r0 count
    add r2 r2 r1
    set r0 count r2
    ret r2
.end

.func value 1
    get r1 r0 count
    ret r1
.end
