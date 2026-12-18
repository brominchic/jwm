#include "program.hpp"

#include <bit>
#include <utility>

namespace jwm {
namespace {
constexpr std::string_view magic = "JWM\x01";

Id checksum(std::string_view bytes) {
    Id hash = 2166136261u;
    for (unsigned char c : bytes) hash = (hash ^ c) * 16777619u;
    return hash;
}

struct Writer {
    std::string bytes;
    void put(std::uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i) {
            bytes.push_back(char(value & 255));
            value >>= 8;
        }
    }
    void str(std::string_view s) {
        if (s.size() > UINT16_MAX) throw FormatError("слишком длинная строка");
        put(s.size(), 2);
        bytes.append(s);
    }
};

struct Reader {
    std::string_view bytes;
    std::string_view take(size_t n) {
        if (n > bytes.size()) throw FormatError("обрыв байткода");
        auto part = bytes.substr(0, n);
        bytes.remove_prefix(n);
        return part;
    }
    std::uint64_t get(unsigned width) {
        std::uint64_t n = 0;
        auto raw = take(width);
        for (unsigned i = 0; i < width; ++i)
            n |= std::uint64_t(static_cast<unsigned char>(raw[i])) << (8 * i);
        return n;
    }
    Id count(unsigned width, Id limit) {
        auto n = get(width);
        if (n > limit) throw FormatError("превышен допустимый размер секции байткода");
        return Id(n);
    }
    std::string str() { return std::string(take(get(2))); }
    Id id() { return Id(get(4)); }
    Reg byte() { return Reg(get(1)); }
};
} // namespace

std::string encode(const Program& p) {
    Writer w;
    w.put(p.classes.size(), 2);
    for (auto& c : p.classes) {
        w.str(c.name);
        w.put(c.parent, 4);
        w.put(c.fields.size(), 2);
        for (auto& field : c.fields) w.str(field);
        w.put(c.methods.size(), 2);
        for (auto& [name, id] : c.methods) {
            w.str(name);
            w.put(id, 4);
        }
    }
    w.put(p.functions.size(), 2);
    for (auto& fn : p.functions) {
        w.str(fn.name);
        w.put(fn.arity, 1);
        w.put(fn.code.size(), 4);
        for (auto& ins : fn.code) {
            w.put(static_cast<Reg>(ins.op), 1);
            w.put(ins.line, 4);
            w.put(ins.regs.size(), 1);
            for (auto r : ins.regs) w.put(r, 1);
            for (char kind : spec(ins.op).args) {
                switch (kind) {
                    case 'i': w.put(std::bit_cast<std::uint64_t>(ins.number), 8); break;
                    case 'c': case 'f': case 'j': w.put(ins.number, 4); break;
                    case 's': case 'n': w.str(ins.text); break;
                }
            }
        }
        w.put(fn.handlers.size(), 1);
        for (auto& h : fn.handlers) {
            w.put(h.begin, 4);
            w.put(h.end, 4);
            w.put(h.target, 4);
            w.put(h.dest, 1);
            w.str(h.kind);
        }
    }
    if (w.bytes.size() + 8 > max_file) throw FormatError("байткод больше 8 МиБ");
    Writer file;
    file.bytes = magic;
    file.put(checksum(w.bytes), 4);
    file.bytes += w.bytes;
    return file.bytes;
}

Program decode(std::string_view bytes) {
    if (bytes.size() > max_file) throw FormatError("байткод больше 8 МиБ");
    Reader r{bytes};
    if (r.take(4) != magic) throw FormatError("неверная сигнатура или версия JWB");
    auto expected = r.id();
    if (checksum(r.bytes) != expected) throw FormatError("не совпала контрольная сумма JWB");
    Program p;
    p.classes.resize(r.count(2, max_classes));
    for (auto& c : p.classes) {
        c.name = r.str();
        c.parent = r.id();
        c.fields.resize(r.count(2, max_fields));
        for (auto& f : c.fields) f = r.str();
        for (Id n = r.count(2, max_methods); n; --n) {
            auto name = r.str();
            if (!c.methods.emplace(name, r.id()).second) throw FormatError("повторный метод " + name);
        }
    }
    p.functions.resize(r.count(2, max_functions));
    Id remaining = max_code;
    for (auto& fn : p.functions) {
        fn.name = r.str();
        fn.arity = r.byte();
        Id size = r.count(4, remaining);
        remaining -= size;
        fn.code.resize(size);
        for (auto& ins : fn.code) {
            ins.op = Op(r.byte());
            ins.line = r.id();
            ins.regs.resize(r.count(1, registers + 1));
            for (auto& reg : ins.regs) reg = r.byte();
            for (char kind : spec(ins.op).args) {
                switch (kind) {
                    case 'i': ins.number = std::bit_cast<Int>(r.get(8)); break;
                    case 'c': case 'f': case 'j': ins.number = r.id(); break;
                    case 's': case 'n': ins.text = r.str(); break;
                }
            }
        }
        fn.handlers.resize(r.count(1, max_handlers));
        for (auto& h : fn.handlers) h = {r.id(), r.id(), r.id(), r.byte(), r.str()};
    }
    if (!r.bytes.empty()) throw FormatError("лишние данные в конце JWB");
    verify(p);
    return p;
}
} // namespace jwm
