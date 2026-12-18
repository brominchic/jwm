#include "program.hpp"

#include <algorithm>
#include <charconv>
#include <sstream>

namespace jwm {
namespace {
using Symbols = std::map<std::string, Id>;
using Tokens = std::vector<std::string>;

[[noreturn]] void fail(Id line, const std::string& reason) {
    throw FormatError("строка " + std::to_string(line) + ": " + reason);
}

Tokens split(std::string_view s, Id line) {
    Tokens words;
    constexpr auto space = " \t\r,";
    while (true) {
        auto pos = s.find_first_not_of(space);
        if (pos == s.npos || s[pos] == ';') break;
        s.remove_prefix(pos);
        if (words.size() > max_fields + 3) fail(line, "слишком много операндов");
        if (s.front() != '"') {
            auto end = std::min(s.size(), s.find_first_of(" \t\r,;"));
            words.emplace_back(s.substr(0, end));
            s.remove_prefix(end);
            continue;
        }
        // Начальная кавычка отличает литерал от идентификатора.
        std::string token(1, '"');
        s.remove_prefix(1);
        while (!s.empty() && s.front() != '"') {
            char ch = s.front();
            s.remove_prefix(1);
            if (ch == '\\') {
                if (s.empty()) fail(line, "незавершённое экранирование");
                switch (s.front()) {
                    case 'n': ch = '\n'; break;
                    case 't': ch = '\t'; break;
                    case 'r': ch = '\r'; break;
                    case '"': case '\\': ch = s.front(); break;
                    default: fail(line, "неизвестное экранирование");
                }
                s.remove_prefix(1);
            }
            token += ch;
        }
        if (s.empty()) fail(line, "незакрытая строка");
        s.remove_prefix(1);
        if (!s.empty() && s.find_first_of(" \t\r,;") != 0) fail(line, "ожидался разделитель");
        words.push_back(std::move(token));
    }
    return words;
}

std::string quote(std::string_view s) {
    std::string out(1, '"');
    for (char c : s) {
        switch (c) {
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            case '"': case '\\': out += '\\'; [[fallthrough]];
            default: out += c;
        }
    }
    return out + '"';
}

Id lookup(const Symbols& names, const std::string& name, Id line) {
    auto it = names.find(name);
    if (it == names.end()) fail(line, "неизвестное имя " + name);
    return it->second;
}
void define(Symbols& names, const std::string& name, Id id, Id line) {
    if (!identifier(name)) fail(line, "некорректное имя " + name);
    if (!names.emplace(name, id).second) fail(line, "повторное определение " + name);
}
Int parse_number(std::string_view s, Id line) {
    try { return integer(s); }
    catch (const FormatError& e) { fail(line, e.what()); }
}
Reg parse_reg(const std::string& name, Id line) {
    unsigned r = 0;
    if (name.size() >= 2 && name[0] == 'r') {
        auto end = name.data() + name.size();
        auto result = std::from_chars(name.data() + 1, end, r);
        if (result.ec == std::errc{} && result.ptr == end && r < registers) return Reg(r);
    }
    fail(line, "ожидался регистр r0..r31, получено " + name);
}

struct Pending {
    Id line, function;
    Tokens words;
};

struct Assembler {
    Program program;
    Symbols classes, functions;
    std::map<std::string, Int> constants;
    std::vector<Symbols> labels;
    std::vector<Pending> pending;
    Id current = no_id;
    Id count = 0;

    void collect(Tokens words, Id line) {
        if (words.empty()) return;
        const auto& op = words[0];
        auto size = words.size();
        if (op == ".func") {
            if (size != 3 || current != no_id) fail(line, "ожидалось .func имя число_параметров");
            Int n = parse_number(words[2], line);
            if (n < 0 || n > registers) fail(line, "параметров должно быть от 0 до 32");
            current = program.functions.size();
            if (current >= max_functions) fail(line, "слишком много функций");
            define(functions, words[1], current, line);
            auto& fn = program.functions.emplace_back();
            fn.name = words[1];
            fn.arity = unsigned(n);
            labels.emplace_back();
        } else if (op == ".end") {
            if (size != 1 || current == no_id) fail(line, "лишняя директива .end");
            current = no_id;
        } else if (current == no_id) {
            if (op == ".class" && size >= 3) {
                if (classes.size() >= max_classes) fail(line, "слишком много классов");
                auto& cls = program.classes.emplace_back();
                cls.name = words[1];
                if (words[2] != "-") cls.parent = lookup(classes, words[2], line);
                define(classes, cls.name, classes.size(), line);
                cls.fields.assign(words.begin() + 3, words.end());
            } else if (op == ".const" && size == 3) {
                if (!identifier(words[1]) || !constants.emplace(words[1], parse_number(words[2], line)).second)
                    fail(line, "некорректная или повторная константа " + words[1]);
            } else if (op == ".method" && size == 4) {
                pending.push_back({line, current, std::move(words)});
            } else fail(line, "ожидалось объявление, получено " + op);
        } else if (op.ends_with(':')) {
            if (size != 1) fail(line, "метка должна стоять на отдельной строке");
            define(labels[current], op.substr(0, op.size() - 1),
                   program.functions[current].code.size(), line);
        } else {
            if (op != ".catch") {
                if (++count > max_code) fail(line, "слишком много инструкций");
                program.functions[current].code.emplace_back().line = line;
            }
            pending.push_back({line, current, std::move(words)});
        }
    }

    void resolve() {
        std::vector<Id> pc(program.functions.size());
        for (auto& [line, fid, w] : pending) {
            if (fid == no_id) {
                Class& cls = program.classes[lookup(classes, w[1], line)];
                if (!cls.methods.emplace(w[2], lookup(functions, w[3], line)).second)
                    fail(line, "повторный метод " + w[2]);
                continue;
            }
            auto& fn = program.functions[fid];
            auto label = [&](const std::string& s) { return lookup(labels[fid], s, line); };
            if (w[0] == ".catch") {
                if (w.size() != 6) fail(line, "ожидалось .catch начало конец тип обработчик регистр");
                fn.handlers.push_back({label(w[1]), label(w[2]), label(w[4]), parse_reg(w[5], line), w[3]});
                continue;
            }
            auto& ins = fn.code[pc[fid]++];
            auto it = std::find_if(std::begin(isa), std::end(isa), [&](Spec s) { return s.name == w[0]; });
            if (it == std::end(isa)) fail(line, "неизвестная инструкция " + w[0]);
            ins.op = Op(it - std::begin(isa));
            unsigned k = 1;
            for (char kind : it->args) {
                if (kind == '*') {
                    while (k < w.size()) ins.regs.push_back(parse_reg(w[k++], line));
                    break;
                }
                if (k >= w.size()) fail(line, "не хватает операндов " + w[0]);
                const auto& arg = w[k++];
                switch (kind) {
                    case 'd': case 'r': ins.regs.push_back(parse_reg(arg, line)); break;
                    case 'i': ins.number = constants.contains(arg) ? constants.at(arg) : parse_number(arg, line); break;
                    case 'f': ins.number = lookup(functions, arg, line); break;
                    case 'c': ins.number = lookup(classes, arg, line); break;
                    case 'j': ins.number = label(arg); break;
                    case 'n': ins.text = arg; break;
                    case 's':
                        if (arg.front() != '"') fail(line, "ожидалась строка в кавычках");
                        ins.text = arg.substr(1);
                        break;
                }
            }
            if (k != w.size()) fail(line, "лишние операнды " + w[0]);
        }
    }
};
} // namespace

Int integer(std::string_view s) {
    Int n;
    auto end = s.data() + s.size();
    auto result = std::from_chars(s.data(), end, n);
    if (result.ec != std::errc{} || result.ptr != end)
        throw FormatError("ожидалось целое число int64, получено " + std::string(s));
    return n;
}

Program assemble(std::string_view source) {
    if (source.size() > max_file) throw FormatError("исходный файл больше 8 МиБ");
    if (source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);
    Assembler a;
    Id line = 0;
    while (!source.empty()) {
        auto end = source.find('\n');
        ++line;
        a.collect(split(source.substr(0, end), line), line);
        if (end == source.npos) break;
        source.remove_prefix(end + 1);
    }
    if (a.current != no_id) fail(line, "пропущен .end");
    a.resolve();
    verify(a.program);
    return std::move(a.program);
}

std::string listing(const Program& p) {
    std::ostringstream out;
    for (auto& c : p.classes) {
        out << ".class " << c.name << ' ' << (c.parent == no_id ? "-" : p.classes[c.parent].name);
        for (auto& field : c.fields) out << ' ' << field;
        out << '\n';
        for (auto& [name, id] : c.methods)
            out << ".method " << c.name << ' ' << name << ' ' << p.functions[id].name << '\n';
    }
    for (auto& fn : p.functions) {
        out << ".func " << fn.name << ' ' << fn.arity << '\n';
        std::vector<bool> targets(fn.code.size() + 1);
        for (auto& h : fn.handlers) {
            out << "    .catch L" << h.begin << " L" << h.end << ' ' << h.kind
                << " L" << h.target << " r" << unsigned(h.dest) << '\n';
            targets[h.begin] = targets[h.end] = targets[h.target] = true;
        }
        for (auto& ins : fn.code)
            if (spec(ins.op).args.find('j') != std::string_view::npos) targets[ins.number] = true;
        for (Id pc = 0; pc <= fn.code.size(); ++pc) {
            if (targets[pc]) out << 'L' << pc << ":\n";
            if (pc == fn.code.size()) break;
            auto& ins = fn.code[pc];
            auto [name, args] = spec(ins.op);
            out << "    " << name;
            unsigned r = 0;
            for (char kind : args) {
                if (kind == '*') {
                    while (r < ins.regs.size()) out << " r" << unsigned(ins.regs[r++]);
                    continue;
                }
                out << ' ';
                switch (kind) {
                    case 'd': case 'r': out << 'r' << unsigned(ins.regs[r++]); break;
                    case 'i': out << ins.number; break;
                    case 'f': out << p.functions[ins.number].name; break;
                    case 'c': out << p.classes[ins.number].name; break;
                    case 'j': out << 'L' << ins.number; break;
                    case 'n': out << ins.text; break;
                    case 's': out << quote(ins.text); break;
                }
            }
            out << '\n';
        }
        out << ".end\n\n";
    }
    return out.str();
}
} // namespace jwm
