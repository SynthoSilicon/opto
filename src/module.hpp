#pragma once
// One Schematic's connections as dense arrays: its nets, joined ones together, what
// is on each, and its buffers and inverters.

#include "cells.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace opto
{
    using Index = std::uint32_t;
    inline constexpr Index none = std::numeric_limits<Index>::max();

    /// @brief Nets that are one signal: a net and those joined to it.
    struct Group
    {
        /// @brief The net the others are joined to.
        le::NetId net;
        /// @brief A hash of everything that drives it, in any order.
        std::uint64_t driven_by = 0;
        /// @brief Pins of cells and blocks that read it.
        Index loads = 0;
        /// @brief Pins and ports that drive it; what is in `both` or `unknown` isn't counted.
        Index drivers = 0;
        /// @brief The buffer or inverter that drives it, the last one of several.
        Index repeater = none;
        /// @brief A net with a routing rule or shields; invalid for none.
        le::NetId routed;
        /// @brief Nets in it that have a rule or shields unlike `routed`'s, or none.
        bool mixed_routing = false;
        bool tristate = false;
        bool both = false;
        bool unknown = false;
        bool supply = false;
        bool port = false;
        std::optional<le::LogicValue> constant;

        /// @brief Whether exactly one thing drives it, a buffer or an inverter.
        bool repeated() const { return repeater != none && drivers == 1 && !tristate && !both && !unknown && !supply && !constant; }
    };

    struct Repeater
    {
        le::InstanceId instance;
        const Cell *cell = nullptr;
        std::array<le::PinId, 2> pins;  // input, output; invalid without one
        std::array<Index, 2> groups{none, none}; // the same; none when unconnected

        bool inverts() const { return cell->kind == Cell::Kind::inverter; }
        Index input() const { return groups[0]; }
        Index output() const { return groups[1]; }
    };

    /// @brief Hears of each pin that isn't a buffer's or an inverter's, and of each port.
    class PinVisitor
    {
    public:
        virtual ~PinVisitor() = default;
        virtual void pin(le::PinId pin, PinRole role, Index group) = 0;
        virtual void port(le::PortId port, PinRole role, Index group) = 0;
    };

    struct Module
    {
        le::SchematicId schematic;
        std::vector<Group> groups;
        std::vector<Repeater> repeaters;
        std::size_t instances = 0;
        /// @brief Library cells and others that aren't blocks, and the area of those in a library.
        std::size_t cells = 0;
        double area = 0;
        /// @brief The blocks placed in it, one entry for each instance.
        std::vector<le::SchematicId> blocks;

        /// @brief The nets of a group.
        std::span<const le::NetId> nets(Index group) const { return std::span(grouped_).subspan(first_[group], first_[group + 1] - first_[group]); }
        /// @brief The group of a net of this Schematic.
        Index group(le::NetId net) const;

        /// @brief Reads `schematic`. `numbers` is room that calls can share. An error where the netlist isn't all
        /// there: logic left out when it was read, or a connection that isn't to a net.
        static std::expected<Module, std::string> read(const le::Root &root, Cells &cells, le::SchematicId schematic, std::vector<Index> &numbers,
                                                       PinVisitor *visitor = nullptr);

    private:
        std::vector<le::NetId> grouped_;
        std::vector<Index> first_;
        const std::vector<Index> *numbers_ = nullptr;
    };

    /// @brief Scrambles a number, so that sums of them tell sets apart.
    constexpr std::uint64_t mix(std::uint64_t x)
    {
        x += 0x9e3779b97f4a7c15;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9;
        x = (x ^ (x >> 27)) * 0x94d049bb133111eb;
        return x ^ (x >> 31);
    }

    /// @brief Whether two nets have the same routing rule and shields; an invalid id has neither.
    bool same_routing(const le::Root &root, le::NetId a, le::NetId b);
}
