#pragma once
// Whether a netlist still does the same after buffers and inverters came or went.

#include "module.hpp"

#include <cstdint>
#include <vector>

namespace opto
{
    /// @brief What drives each pin of a Schematic that isn't a buffer's or an inverter's, and each output port,
    /// through any buffers and inverters, and whether inverted: as one number of 128 bits, whatever the order.
    /// Two netlists with the same one do the same, but for a chance of about 1 in 2^64.
    struct Signature
    {
        std::uint64_t low = 0;
        std::uint64_t high = 0;
        bool operator==(const Signature &) const = default;
    };

    /// @brief Notes the pins and ports that a signature is of, as Module::read comes past them.
    class Observed final : public PinVisitor
    {
    public:
        void pin(le::PinId pin, PinRole role, Index group) override { seen_.push_back({(std::uint64_t{pin.index} << 4) | (std::uint64_t(role) << 1) | 1, group}); }
        void port(le::PortId port, PinRole role, Index group) override { seen_.push_back({(std::uint64_t{port.index} << 4) | (std::uint64_t(role) << 1), group}); }

        /// @brief The signature of the module read with this. Time and memory are proportional to its size.
        Signature signature(const Module &module) const;

    private:
        struct Seen
        {
            std::uint64_t what; // the pin or port and what it does, as one that stops driving is a difference too
            Index group;
        };
        std::vector<Seen> seen_;
    };
}
