#pragma once

#include "heap.hpp"

namespace jwm {
struct Options {
    Id heap = 65536;
    Id max_depth = 4096;
    std::uint64_t max_steps = 10000000;
    bool trace{}, stress{}, gc_log{}, stats{};
};

struct Stats {
    std::uint64_t steps{};
    Id peak_depth{};
    HeapStats heap;
};

Stats run(const Program& program, const Options& options, std::istream& input,
          std::ostream& output, std::ostream& diagnostics);
} // namespace jwm
