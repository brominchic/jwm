#pragma once

#include "program.hpp"

#include <array>
#include <span>
#include <variant>

namespace jwm {
struct Ref {
    Id offset;
    bool operator==(const Ref&) const = default;
};
struct Header {
    Id type;   // no_id означает массив
    Id length;
    bool operator==(const Header&) const = default;
};
struct Forward {
    Id to;
    bool operator==(const Forward&) const = default;
};

// Header и Forward встречаются только внутри кучи. Нулевое значение — null.
using Value = std::variant<std::monostate, Int, std::string_view, Ref, Header, Forward>;
struct Frame {
    Id function, pc;
    Reg result;
    std::array<Value, registers> regs{};
};

struct HeapStats {
    std::uint64_t allocations{}, collections{}, moved{}, reclaimed{};
    Id peak{};
};

class Heap {
public:
    Heap(Id capacity, bool stress, std::ostream* log);
    Ref allocate(Id type, Id length, std::span<Frame> roots);
    void collect(std::span<Frame> roots);
    Header header(Ref ref) const { return std::get<Header>(active.at(ref.offset)); }
    Value& slot(Ref ref, Id index);
    Id used() const { return Id(active.size()); }
    const HeapStats& stats() const { return totals; }

private:
    Id capacity;
    bool stress;
    std::ostream* log;
    std::vector<Value> active, spare;
    HeapStats totals;
    void forward(Value& v);
};
} // namespace jwm
