#include "heap.hpp"

#include <algorithm>
#include <ostream>

namespace jwm {
Heap::Heap(Id capacity, bool stress, std::ostream* log)
    : capacity(capacity), stress(stress), log(log) {
    active.reserve(capacity);
    spare.reserve(capacity);
}

Value& Heap::slot(Ref ref, Id index) {
    if (index >= header(ref).length) throw RuntimeError("выход за границы объекта");
    return active.at(ref.offset + 1 + index);
}

Ref Heap::allocate(Id type, Id length, std::span<Frame> roots) {
    if (length >= capacity) throw RuntimeError("объект больше доступной кучи");
    Id size = length + 1;
    if (stress || size > capacity - used()) collect(roots);
    if (size > capacity - used())
        throw RuntimeError("недостаточно памяти после сборки мусора, занято " +
                           std::to_string(used()) + " из " + std::to_string(capacity) +
                           ", нужно ещё " + std::to_string(size));
    Ref ref{used()};
    active.emplace_back(Header{type, length});
    active.resize(active.size() + length);
    ++totals.allocations;
    totals.peak = std::max(totals.peak, used());
    return ref;
}

// Подменяем заголовок старой копии адресом новой до обхода полей.
// Две ссылки на общий объект и цикл ведут к одной и той же копии.
void Heap::forward(Value& v) {
    auto ref = std::get_if<Ref>(&v);
    if (!ref) return;
    auto& old = active.at(ref->offset);
    if (auto fwd = std::get_if<Forward>(&old)) {
        ref->offset = fwd->to;
        return;
    }
    Id size = std::get<Header>(old).length + 1;
    Id dest = Id(spare.size());
    auto start = active.begin() + ref->offset;
    spare.insert(spare.end(), start, start + size);
    old = Forward{dest};
    ref->offset = dest;
    ++totals.moved;
}

void Heap::collect(std::span<Frame> roots) {
    Id before = used();
    auto moved = totals.moved;
    for (auto& frame : roots)
        for (auto& reg : frame.regs) forward(reg);

    // Алгоритм Чейни. Хвост [scan, spare.size()) служит очередью обхода.
    // Оба полупространства зарезервированы заранее, ссылки на ячейки стабильны.
    Id scan = 0;
    while (scan < spare.size()) {
        Id length = std::get<Header>(spare[scan++]).length;
        for (Id i = 0; i < length; ++i) forward(spare[scan++]);
    }
    active.swap(spare);
    spare.clear();
    ++totals.collections;
    totals.reclaimed += before - used();
    if (log) {
        *log << "[gc] #" << totals.collections << " before=" << before << " after=" << used()
             << " moved=" << totals.moved - moved << " reclaimed=" << before - used() << '\n';
    }
}
} // namespace jwm
