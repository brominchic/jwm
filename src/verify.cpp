#include "program.hpp"

#include <algorithm>
#include <bitset>
#include <deque>
#include <set>

namespace jwm {
bool identifier(std::string_view s) {
    auto letter = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
    };
    return !s.empty() && s.size() <= 128 && letter(s.front()) &&
           std::all_of(s.begin(), s.end(), [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

namespace {
[[noreturn]] void error(const Function& fn, Id pc, const std::string& msg) {
    throw FormatError(fn.name + ", строка " + std::to_string(fn.code[pc].line) +
                      ", pc=" + std::to_string(pc) + ": " + msg);
}

void link_classes(Program& p) {
    std::set<std::string> names;
    for (Id i = 0; i < p.classes.size(); ++i) {
        auto& c = p.classes[i];
        if (!identifier(c.name) || !names.insert(c.name).second)
            throw FormatError("неверное или повторное имя класса " + c.name);
        c.layout.clear();
        c.dispatch.clear();
        if (c.parent != no_id) {
            if (c.parent >= i) throw FormatError(c.name + ": родителя нужно объявить раньше класса");
            c.layout = p.classes[c.parent].layout;
            c.dispatch = p.classes[c.parent].dispatch;
        }
        for (auto& field : c.fields) {
            if (!identifier(field) || !c.layout.emplace(field, c.layout.size()).second)
                throw FormatError(c.name + ": неверное или повторное поле " + field);
        }
        for (auto& [method, id] : c.methods) {
            if (!identifier(method) || id >= p.functions.size() || p.functions[id].arity == 0)
                throw FormatError(c.name + ": некорректный метод " + method + ", нужен параметр this");
            auto it = c.dispatch.find(method);
            if (it != c.dispatch.end() && p.functions[it->second].arity != p.functions[id].arity)
                throw FormatError(c.name + ": при переопределении изменено число параметров " + method);
            c.dispatch[method] = id;
        }
        if (c.layout.size() > max_fields || c.dispatch.size() > max_methods)
            throw FormatError(c.name + ": слишком много полей или методов");
    }
}

void structure(const Program& p, const Function& fn) {
    static const std::set<std::string> kinds{
        "*", "User", "ZeroDivision", "Size", "Type", "Input", "Bounds", "Null", "Member"
    };
    if (fn.handlers.size() > max_handlers) throw FormatError(fn.name + ": слишком много обработчиков");
    for (auto& h : fn.handlers) {
        if (h.begin >= h.end || h.end > fn.code.size() || h.target >= fn.code.size() ||
            h.dest >= registers || !kinds.contains(h.kind))
            throw FormatError(fn.name + ": неверный диапазон, регистр или тип .catch " + h.kind);
    }
    for (Id pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        auto args = spec(ins.op).args;
        auto has = [&](char ch) { return args.find(ch) != args.npos; };
        auto fixed = size_t(std::count(args.begin(), args.end(), 'r') + std::count(args.begin(), args.end(), 'd'));
        if (ins.regs.size() < fixed || ins.regs.size() > (has('*') ? registers + 1 : fixed))
            error(fn, pc, "неверное число регистров");
        for (Reg r : ins.regs) if (r >= registers) error(fn, pc, "неверный индекс регистра");
        if (has('j') && (ins.number < 0 || size_t(ins.number) >= fn.code.size()))
            error(fn, pc, "переход за пределы функции");
        if (has('c') && (ins.number < 0 || size_t(ins.number) >= p.classes.size()))
            error(fn, pc, "неверный номер класса");
        if (has('f')) {
            if (ins.number < 0 || size_t(ins.number) >= p.functions.size())
                error(fn, pc, "неверный номер функции");
            auto& target = p.functions[ins.number];
            if (ins.regs.size() != target.arity + 1)
                error(fn, pc, "неверное число аргументов " + target.name);
        }
        if (has('n') && !identifier(ins.text)) error(fn, pc, "неверное имя члена класса");
        if (ins.text.size() > UINT16_MAX) error(fn, pc, "слишком длинная строка");
    }
}

bool can_throw(Op op) {
    switch (op) {
        case Op::Lit: case Op::Text: case Op::Null: case Op::Mov:
        case Op::Eq: case Op::Ne: case Op::Jmp: case Op::Ret: case Op::Halt:
        case Op::Print: case Op::Write: case Op::Gc: case Op::Is: case Op::New:
            return false;
        default: return true;
    }
}

// На входе в инструкцию известны только значения, записанные на ВСЕХ путях.
void dataflow(const Function& fn) {
    using Set = std::bitset<registers>;
    std::vector<Set> in(fn.code.size());
    std::vector<bool> reached(fn.code.size()), queued(fn.code.size());
    std::deque<Id> work;
    auto merge = [&](Id pc, Set state) {
        if (reached[pc]) {
            state &= in[pc];
            if (state == in[pc]) return;
        }
        reached[pc] = true;
        in[pc] = state;
        if (!queued[pc]) work.push_back(pc);
        queued[pc] = true;
    };
    Set params;
    for (unsigned i = 0; i < fn.arity; ++i) params.set(i);
    merge(0, params);
    while (!work.empty()) {
        Id pc = work.front();
        work.pop_front();
        queued[pc] = false;
        const auto& ins = fn.code[pc];
        Set state = in[pc];
        bool writes = spec(ins.op).args.starts_with('d');
        for (size_t i = writes ? 1 : 0; i < ins.regs.size(); ++i) {
            if (!state[ins.regs[i]])
                error(fn, pc, "регистр r" + std::to_string(ins.regs[i]) + " не инициализирован на всех путях");
        }
        // При исключении принимающий регистр инструкции ещё не изменён.
        if (can_throw(ins.op)) {
            for (auto& h : fn.handlers)
                if (h.begin <= pc && pc < h.end) merge(h.target, Set(state).set(h.dest));
        }
        if (writes) state.set(ins.regs[0]);
        if (ins.op == Op::Jmp || ins.op == Op::Jz || ins.op == Op::Jnz) merge(Id(ins.number), state);
        if (ins.op == Op::Halt || ins.op == Op::Ret || ins.op == Op::Throw || ins.op == Op::Jmp) continue;
        if (pc + 1 == fn.code.size()) error(fn, pc, "достижим выход за конец функции без ret или halt");
        merge(pc + 1, state);
    }
}
} // namespace

void verify(Program& p) {
    if (p.classes.size() > max_classes || p.functions.size() > max_functions)
        throw FormatError("превышено число классов или функций");
    std::set<std::string> names;
    p.entry = no_id;
    size_t count = 0;
    for (Id i = 0; i < p.functions.size(); ++i) {
        auto& fn = p.functions[i];
        if (!identifier(fn.name) || !names.insert(fn.name).second)
            throw FormatError("неверное или повторное имя функции " + fn.name);
        if (fn.name == "main") p.entry = i;
        if (fn.code.empty() || fn.arity > registers)
            throw FormatError(fn.name + ": пустая функция или слишком много параметров");
        count += fn.code.size();
        if (count > max_code) throw FormatError("слишком много инструкций");
    }
    if (p.entry == no_id || p.functions[p.entry].arity != 0) throw FormatError("нужна функция .func main 0");
    link_classes(p);
    for (auto& fn : p.functions) {
        structure(p, fn);
        dataflow(fn);
    }
}
} // namespace jwm
