#include "machine.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <limits>
#include <sstream>

namespace jwm {
namespace {
using Text = std::string_view;
using UInt = std::uint64_t;
struct Trap {
    Text kind;
    Value value;
};

Int number(Value v) {
    if (auto n = std::get_if<Int>(&v)) return *n;
    throw Trap{"Type", Text("ожидалось целое число")};
}

Int calculate(Op op, Int a, Int b) {
    // Беззнаковые операции определены по модулю 2^64.
    switch (op) {
        case Op::Add: return std::bit_cast<Int>(UInt(a) + UInt(b));
        case Op::Sub: return std::bit_cast<Int>(UInt(a) - UInt(b));
        case Op::Mul: return std::bit_cast<Int>(UInt(a) * UInt(b));
        case Op::Div: case Op::Mod:
            if (!b) throw Trap{"ZeroDivision", Text("деление на ноль")};
            if (a == std::numeric_limits<Int>::min() && b == -1) return op == Op::Div ? a : 0;
            return op == Op::Div ? a / b : a % b;
        case Op::Lt: return a < b;
        case Op::Le: return a <= b;
        case Op::Gt: return a > b;
        case Op::Ge: return a >= b;
        default: throw RuntimeError("неизвестная арифметическая операция");
    }
}

Int read_integer(std::istream& input) {
    input >> std::ws;
    std::string token;
    while (true) {
        int c = input.peek();
        if (c == std::char_traits<char>::eof() || std::isspace(static_cast<unsigned char>(c))) break;
        if (token.size() <= 128) token += char(c);
        input.get();
    }
    if (token.empty()) throw Trap{"Input", Text("конец ввода")};
    try {
        if (token.size() <= 128) return integer(token);
    } catch (const FormatError&) {}
    throw Trap{"Input", Text("ожидалось целое число int64")};
}

class Machine {
    const Program& p;
    const Options& opt;
    std::istream& in;
    std::ostream& out;
    std::ostream& log;
    Heap heap;
    std::vector<Frame> stack;
    Stats stats;

    Ref reference(Value v, bool array) const {
        if (std::holds_alternative<std::monostate>(v))
            throw Trap{"Null", Text("обращение по null")};
        auto ref = std::get_if<Ref>(&v);
        if (!ref || (heap.header(*ref).type == no_id) != array)
            throw Trap{"Type", array ? Text("ожидался массив") : Text("ожидался объект")};
        return *ref;
    }

    Value& element(Value array, Value key) {
        auto ref = reference(array, true);
        Int index = number(key);
        if (index < 0 || index >= heap.header(ref).length)
            throw Trap{"Bounds", Text("индекс за границами массива")};
        return heap.slot(ref, Id(index));
    }

    Value& field(Value object, const std::string& name) {
        auto ref = reference(object, false);
        auto& cls = p.classes[heap.header(ref).type];
        auto it = cls.layout.find(name);
        if (it == cls.layout.end()) throw Trap{"Member", Text("поле не найдено")};
        return heap.slot(ref, it->second);
    }

    Int instance(Value value, Id type) const {
        auto ref = std::get_if<Ref>(&value);
        if (!ref) return 0;
        for (Id id = heap.header(*ref).type; id != no_id; id = p.classes[id].parent)
            if (id == type) return 1;
        return 0;
    }

    void display(std::ostream& stream, const Value& v) const {
        if (auto n = std::get_if<Int>(&v)) stream << *n;
        else if (auto s = std::get_if<Text>(&v)) stream << *s;
        else if (auto ref = std::get_if<Ref>(&v)) {
            auto h = heap.header(*ref);
            stream << '<' << (h.type == no_id ? "array" : p.classes[h.type].name)
                   << '@' << ref->offset << '>';
        } else stream << "null";
    }

    std::string location(const Frame& frame) const {
        auto& fn = p.functions[frame.function];
        return fn.name + " pc=" + std::to_string(frame.pc) + " строка " +
               std::to_string(fn.code[frame.pc].line);
    }

    [[noreturn]] void stop(const std::string& reason) const {
        std::ostringstream message;
        message << reason;
        size_t shown = 0;
        for (auto it = stack.rbegin(); it != stack.rend() && shown < 12; ++it, ++shown)
            message << "\n  в " << location(*it);
        if (stack.size() > shown) message << "\n  ... ещё кадров: " << stack.size() - shown;
        throw RuntimeError(message.str());
    }

    void trace(const Frame& frame, const Instruction& ins) const {
        auto [name, args] = spec(ins.op);
        log << "[trace] #" << stats.steps << " depth=" << stack.size() << ' '
            << location(frame) << ' ' << name;
        if (args.find_first_of("ijfc") != args.npos) log << " #" << ins.number;
        if (args.find_first_of("ns") != args.npos) log << " \"" << ins.text << '"';
        for (size_t i = 0; i < ins.regs.size(); ++i) {
            auto r = ins.regs[i];
            log << " r" << unsigned(r);
            if (i == 0 && args.starts_with('d')) log << "<-";
            else {
                log << '=';
                display(log, frame.regs[r]);
            }
        }
        log << '\n';
    }

    void call(const Instruction& ins) {
        auto& caller = stack.back();
        Id id = Id(ins.number);
        if (ins.op == Op::Invoke) {
            auto receiver = reference(caller.regs[ins.regs[1]], false);
            auto& cls = p.classes[heap.header(receiver).type];
            auto method = cls.dispatch.find(ins.text);
            if (method == cls.dispatch.end()) throw Trap{"Member", Text("метод не найден")};
            id = method->second;
            if (ins.regs.size() != p.functions[id].arity + 1)
                throw Trap{"Member", Text("неверное число аргументов метода")};
        }
        if (stack.size() >= opt.max_depth) throw RuntimeError("превышена глубина вызовов");
        Frame next{id, 0, ins.regs[0]};
        for (size_t i = 1; i < ins.regs.size(); ++i) next.regs[i - 1] = caller.regs[ins.regs[i]];
        // pc вызывающего остаётся на call до возврата, в том числе для .catch.
        stack.push_back(next);
        stats.peak_depth = std::max(stats.peak_depth, Id(stack.size()));
    }

    void handle(const Trap& trap) {
        for (size_t depth = stack.size(); depth > 0; --depth) {
            auto& frame = stack[depth - 1];
            for (auto& h : p.functions[frame.function].handlers) {
                if (frame.pc < h.begin || frame.pc >= h.end || (h.kind != "*" && h.kind != trap.kind))
                    continue;
                if (opt.trace) log << "[catch] " << trap.kind << " unwind=" << stack.size() - depth
                                   << " target=" << h.target << '\n';
                stack.resize(depth);
                frame.regs[h.dest] = trap.value;
                frame.pc = h.target;
                return;
            }
        }
        std::ostringstream message;
        message << "необработанное исключение " << trap.kind << ": ";
        display(message, trap.value);
        stop(message.str());
    }

    void step(Frame& frame, const Instruction& ins) {
        auto reg = [&](size_t i) -> Value& { return frame.regs[ins.regs[i]]; };
        switch (ins.op) {
            case Op::Lit: reg(0) = ins.number; break;
            case Op::Text: reg(0) = Text(ins.text); break;
            case Op::Null: reg(0) = std::monostate{}; break;
            case Op::Mov: reg(0) = reg(1); break;
            case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Mod:
            case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
                reg(0) = calculate(ins.op, number(reg(1)), number(reg(2)));
                break;
            case Op::Eq: reg(0) = Int(reg(1) == reg(2)); break;
            case Op::Ne: reg(0) = Int(reg(1) != reg(2)); break;
            case Op::Jmp: frame.pc = Id(ins.number); return;
            case Op::Jz: case Op::Jnz:
                if ((number(reg(0)) == 0) == (ins.op == Op::Jz)) {
                    frame.pc = Id(ins.number);
                    return;
                }
                break;
            case Op::Read: reg(0) = read_integer(in); break;
            case Op::Write: case Op::Print:
                display(out, reg(0));
                if (ins.op == Op::Print) out << '\n';
                if (!out) throw RuntimeError("ошибка вывода");
                break;
            case Op::Call: case Op::Invoke: call(ins); return;
            case Op::Ret: {
                Value result = reg(0);
                Reg dest = frame.result;
                stack.pop_back();
                if (!stack.empty()) {
                    stack.back().regs[dest] = result;
                    ++stack.back().pc;
                }
                return;
            }
            case Op::Halt: stack.clear(); return;
            case Op::Array: {
                Int size = number(reg(1));
                if (size < 0 || size >= UINT32_MAX) throw Trap{"Size", Text("неверная длина массива")};
                reg(0) = heap.allocate(no_id, Id(size), stack);
                break;
            }
            case Op::Len: reg(0) = Int(heap.header(reference(reg(1), true)).length); break;
            case Op::Load: reg(0) = element(reg(1), reg(2)); break;
            case Op::Store: element(reg(0), reg(1)) = reg(2); break;
            case Op::New:
                reg(0) = heap.allocate(Id(ins.number), Id(p.classes[ins.number].layout.size()), stack);
                break;
            case Op::Get: reg(0) = field(reg(1), ins.text); break;
            case Op::Set: field(reg(0), ins.text) = reg(1); break;
            case Op::Is: reg(0) = instance(reg(1), Id(ins.number)); break;
            case Op::Throw: throw Trap{"User", reg(0)};
            case Op::Gc: heap.collect(stack); break;
        }
        ++frame.pc;
    }

public:
    Machine(const Program& p, const Options& opt, std::istream& in, std::ostream& out, std::ostream& log)
        : p(p), opt(opt), in(in), out(out), log(log),
          heap(opt.heap, opt.stress, (opt.gc_log || opt.trace) ? &log : nullptr) {}

    Stats execute() {
        stack.push_back({p.entry, 0, 0});
        stats.peak_depth = 1;
        while (!stack.empty()) {
            auto& frame = stack.back();
            auto& ins = p.functions[frame.function].code[frame.pc];
            if (stats.steps >= opt.max_steps) stop("превышен лимит шагов");
            ++stats.steps;
            if (opt.trace) trace(frame, ins);
            try {
                step(frame, ins);
            } catch (const Trap& trap) {
                handle(trap);
            } catch (const RuntimeError& e) {
                stop(e.what());
            }
        }
        stats.heap = heap.stats();
        if (opt.stats)
            log << "[stats] steps=" << stats.steps << " depth=" << stats.peak_depth
                << " allocations=" << stats.heap.allocations << " gc=" << stats.heap.collections
                << " moved=" << stats.heap.moved << " reclaimed=" << stats.heap.reclaimed
                << " peak=" << stats.heap.peak << " used=" << heap.used() << '\n';
        return stats;
    }
};
} // namespace

Stats run(const Program& program, const Options& options, std::istream& input,
          std::ostream& output, std::ostream& diagnostics) {
    return Machine(program, options, input, output, diagnostics).execute();
}
} // namespace jwm
