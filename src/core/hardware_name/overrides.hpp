#pragma once

#include "core/hardware_name/formatter.hpp"

namespace hardware_name {

struct Overrides {
    Formatter values;
    struct {
        std::vector<std::wstring> stripPrefixes, stripGpuSuffixes, cpu, gpu;
    } remove;

    void ApplyTo(Formatter& defaults) const;
    // Convert a complete file to edits against the template it was copied from.
    void Subtract(const Formatter& original);
    std::wstring ToJson() const;
};

} // namespace hardware_name
