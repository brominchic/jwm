#pragma once

#include <cstdint>
#include <iosfwd>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace jwm {
using Id = std::uint32_t;
using Reg = std::uint8_t;
using Int = std::int64_t;
constexpr Id no_id = UINT32_MAX;
constexpr unsigned registers = 32;
constexpr unsigned max_file = 8 * 1024 * 1024;
constexpr unsigned max_code = 100000;
constexpr unsigned max_classes = 512;
constexpr unsigned max_functions = 8192;
constexpr unsigned max_fields = 256;
constexpr unsigned max_methods = 256;
constexpr unsigned max_handlers = 64;

struct FormatError : std::runtime_error { using runtime_error::runtime_error; };
struct RuntimeError : std::runtime_error { using runtime_error::runtime_error; };

enum class Op : std::uint8_t {
#define OP(code, name, args) code,
#include "opcodes.def"
#undef OP
};
struct Spec { std::string_view name, args; };
inline constexpr Spec isa[] = {
#define OP(code, name, args) {name, args},
#include "opcodes.def"
#undef OP
};
inline const Spec& spec(Op op) {
    auto id = static_cast<unsigned>(op);
    if (id >= std::size(isa)) throw FormatError("неизвестный код операции");
    return isa[id];
}

struct Instruction {
    Op op{};
    Id line{};
    std::vector<Reg> regs;
    Int number{};       // константа, номер функции, класса или инструкции
    std::string text;   // строковый литерал или имя члена класса
};
struct Handler {
    Id begin, end, target;
    Reg dest;
    std::string kind;
};
struct Function {
    std::string name;
    unsigned arity{};
    std::vector<Instruction> code;
    std::vector<Handler> handlers;
};
struct Class {
    std::string name;
    Id parent = no_id;
    std::vector<std::string> fields;
    std::map<std::string, Id> methods;
    // Эти таблицы строятся при проверке, в файл не попадают.
    std::map<std::string, Id> layout, dispatch;
};
struct Program {
    std::vector<Class> classes;
    std::vector<Function> functions;
    Id entry = no_id;
};

bool identifier(std::string_view name);
Int integer(std::string_view text);
Program assemble(std::string_view source);
std::string listing(const Program& program);
std::string encode(const Program& program);
Program decode(std::string_view bytes);
void verify(Program& program);
} // namespace jwm
