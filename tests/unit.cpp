#include "machine.hpp"

#include <iostream>
#include <random>
#include <set>
#include <sstream>

namespace {
using namespace jwm;
unsigned checks = 0;
void require(bool ok, const std::string& msg) {
    ++checks;
    if (!ok) throw std::runtime_error(msg);
}

template<class Error = FormatError, class F>
void rejects(F action, std::string_view expected = "") {
    try { action(); }
    catch (const Error& e) {
        require(std::string_view(e.what()).find(expected) != std::string_view::npos, e.what());
        return;
    }
    throw std::runtime_error("ожидалась ошибка " + std::string(expected));
}

std::string execute(std::string_view src, Options opt = {}, std::string input = "") {
    std::istringstream in(input);
    std::ostringstream out, log;
    auto p = decode(encode(assemble(src)));
    run(p, opt, in, out, log);
    return out.str();
}

void format_tests() {
    auto p = assemble(R"(
.class Pair - left right
.method Pair first first
.func main 0
    .catch begin finish * failure r2
begin:
    new r0 Pair
    text r1 "a,b; c\n\t\"\\Привет"
    set r0 left r1
    invoke r1 first r0
    print r1
    halt
failure:
    print r2
    halt
finish:
.end
.func first 1
    get r0 r0 left
    ret r0
.end
)");
    auto bytes = encode(p);
    require(encode(decode(bytes)) == bytes, "бинарный цикл");
    auto text = listing(p);
    require(listing(assemble(text)) == text, "текстовый цикл");
    require(execute(text) == "a,b; c\n\t\"\\Привет\n", "экранирование");
    for (size_t i = 0; i < bytes.size(); ++i) {
        rejects([&] { decode(std::string_view(bytes).substr(0, i)); });
        auto corrupted = bytes;
        corrupted[i] ^= 1;
        rejects([&] { decode(corrupted); });
    }
    // encode вычисляет корректную сумму и для искусственно испорченной структуры.
    auto invalid = [&](auto mutate) {
        Program other = p;
        mutate(other);
        auto data = encode(other);
        rejects([&] { decode(data); });
    };
    invalid([](auto& q) { q.functions[0].code[0].regs[0] = 32; });
    invalid([](auto& q) { q.functions[0].code[0].regs.clear(); });
    invalid([](auto& q) { q.functions[0].code[0].number = 123; });
    invalid([](auto& q) { q.classes[0].parent = 0; });
    invalid([](auto& q) { q.classes[0].methods["first"] = 88; });
    invalid([](auto& q) { q.functions[0].handlers[0].target = 5000; });
    invalid([](auto& q) { q.functions[0].handlers[0].dest = 255; });
}

void verifier_tests() {
    for (auto program : {
        "", ".func main 1\nhalt\n.end", ".func main 0\nhalt",
        ".func main 0\n.end", ".func main 0\nnonop\n.end",
        ".func main 0\njmp nowhere\n.end", ".func main 0\njmp end\nend:\n.end",
        ".func main 0\nfoo:\nfoo:\nhalt\n.end", ".func main 0\nprint r32\nhalt\n.end",
        ".func main 0\ntext r0 \"open\nhalt\n.end", ".func main 0\nread r1\n.end",
        ".func main 0\nlit r0 9223372036854775808\nhalt\n.end",
        ".func main 0\nread r1\ncall r2 main r1\nhalt\n.end",
        ".func main 0\nread r1\njz r1 out\nlit r2 9\nout:\nprint r2\nhalt\n.end",
        ".func main 0\nlit r1 1\nloop:\nadd r2 r1 r2\njmp loop\n.end",
        ".func main 0\n.catch a b Input c r1\na:\nread r0\nb:\nhalt\nc:\nprint r0\nhalt\n.end",
        ".class A - x\n.class B A x\n.func main 0\nhalt\n.end",
        ".class A -\n.class B A\n.method A f a\n.method B f b\n.func a 1\nret r0\n.end\n"
        ".func b 2\nret r0\n.end\n.func main 0\nhalt\n.end",
        ".func main 0\nread r0\nlit r1 1\nhalt\n.end\n.func main 0\nhalt\n.end"
    }) rejects([&] { assemble(program); });

    auto src = ".func main 0\nread r0\njz r0 alt\nlit r1 1\njmp out\nalt:\nlit r1 2\nout:\nprint r1\nhalt\n.end";
    require(execute(src, {}, "0") == "2\n", "значение из альтернативной ветви");
    require(execute(src, {}, "1") == "1\n", "значение из основной ветви");
}

void arithmetic_tests() {
    require(execute(R"(
.func main 0
    lit r0 9223372036854775807
    lit r1 1
    add r2 r0 r1
    print r2
    lit r3 -1
    div r4 r2 r3
    print r4
    mod r4 r2 r3
    print r4
    mul r4 r2 r3
    print r4
    sub r4 r2 r1
    print r4
    lit r5 -7
    lit r6 3
    div r7 r5 r6
    print r7
    mod r7 r5 r6
    print r7
    ne r7 r5 r6
    print r7
    ret r0
.end
)") == "-9223372036854775808\n-9223372036854775808\n0\n-9223372036854775808\n"
       "9223372036854775807\n-2\n-1\n1\n", "арифметика int64");
}

void exception_tests() {
    auto s = R"(
.class Box - data
.class Child Box
.method Box read_value value
.func main 0
    .catch begin end User handle r0
begin:
    call r1 make
end:
    halt
handle:
    gc
    is r1 r0 Box
    print r1
    invoke r1 read_value r0
    print r1
    halt
.end
.func make 0
    new r0 Child
    lit r1 123
    set r0 data r1
    throw r0
.end
.func value 1
    get r1 r0 data
    ret r1
.end
)";
    require(execute(s) == "1\n123\n", "исключение переносит объект, наследование метода");
    auto recursive = ".func main 0\nlit r0 5000\ncall r1 f r0\nprint r1\nhalt\n.end\n"
                     ".func f 1\njz r0 done\nlit r1 1\nsub r0 r0 r1\ncall r0 f r0\ndone:\nret r0\n.end";
    Options opt;
    opt.max_depth = 10;
    rejects<RuntimeError>([&] { execute(recursive, opt); }, "глубина");
    opt.max_depth = 6000;
    require(execute(recursive, opt) == "0\n", "глубокие вызовы");
}

// Случайные графы с циклами. Эталон хранит номера узлов, а не адреса ВМ.
void graph_tests() {
    constexpr Id n = 64;
    std::mt19937 random(17);
    for (int round = 0; round < 100; ++round) {
        Heap heap(4 * n, false, nullptr);
        std::array<Frame, 2> frames{};
        std::array<Ref, n> refs{};
        std::array<std::array<Id, 2>, n> edges{};
        for (Id i = 0; i < n; ++i) refs[i] = heap.allocate(no_id, 3, frames);
        for (Id i = 0; i < n; ++i) {
            heap.slot(refs[i], 0) = Int(i);
            for (Id k = 0; k < 2; ++k) {
                edges[i][k] = random() % n;
                heap.slot(refs[i], k + 1) = refs[edges[i][k]];
            }
        }
        frames[0].regs[0] = refs[0];
        frames[1].regs[31] = refs[1];
        frames[1].regs[2] = refs[0];
        heap.collect(frames);
        require(frames[0].regs[0] == frames[1].regs[2], "общая ссылка в двух кадрах");
        std::map<Id, Ref> visited;
        std::vector<std::pair<Id, Ref>> todo{{0, std::get<Ref>(frames[0].regs[0])},
                                            {1, std::get<Ref>(frames[1].regs[31])}};
        while (!todo.empty()) {
            auto [id, ref] = todo.back();
            todo.pop_back();
            auto [it, first] = visited.emplace(id, ref);
            require(it->second == ref, "один узел скопирован дважды");
            if (!first) continue;
            require(std::get<Int>(heap.slot(ref, 0)) == id, "повреждено поле");
            for (Id k = 0; k < 2; ++k)
                todo.emplace_back(edges[id][k], std::get<Ref>(heap.slot(ref, k + 1)));
        }
        require(heap.used() == 4 * visited.size(), "лишние объекты после сборки");
        heap.collect({});
        require(heap.used() == 0, "цикл остался без корней");
    }
}
} // namespace

int main() {
    try {
        format_tests();
        verifier_tests();
        arithmetic_tests();
        exception_tests();
        graph_tests();
        std::cout << "OK checks=" << checks << '\n';
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
