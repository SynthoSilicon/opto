#pragma once
// Which buffers and inverters of one Schematic go, and what its netlist is then.

#include "module.hpp"
#include "references.hpp"

#include "opto/simplify.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace opto
{
    struct ModulePlan
    {
        /// @brief Edits that go together: everything behind one net that no removable cell drives.
        /// Any subset of a plan's steps leaves the logic as it was. Each says where its edits end in the lists below.
        struct Step
        {
            std::size_t remove = 0;
            std::size_t move = 0;
            std::size_t join = 0;
            std::size_t drop = 0;
            std::size_t changed = 0;
        };
        std::vector<Step> steps;
        std::vector<Index> remove; // repeaters of the Module
        std::vector<std::pair<le::PinId, le::NetId>> move;
        std::vector<std::pair<le::NetId, le::NetId>> join; // the first to the second
        std::vector<le::NetId> drop;
        /// @brief Nets whose pins or connections change, dropped ones included.
        std::vector<le::NetId> changed;
        std::array<std::size_t, kept_count> kept{};

        bool empty() const { return steps.empty(); }
    };

    struct PlanInput
    {
        /// @brief Nets and cells that constraints name.
        const Named &named;
        /// @brief Nets that a layout's ports name.
        const IdSet<le::NetId> &physical;
        const IdSet<le::InstanceId> &keep;
        /// @brief Keep every cell of this Schematic, for this reason.
        std::optional<Kept> keep_all;
        bool join_ports = false;
    };

    /// @brief Time and memory are proportional to the module's pins and nets.
    ModulePlan plan(const le::Root &root, const Module &module, const PlanInput &input);
}
