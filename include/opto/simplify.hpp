#pragma once
// opto_simplify: takes out every buffer and every pair of inverters.
//
//     auto report = opto::simplify(ctx, {}, [](const opto::Progress &row) { ... });

#include "opto/progress.hpp"

#include <le/extension.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace opto
{
    /// @brief Why a buffer, or an inverter of a pair, stays.
    enum class Kept : std::uint8_t
    {
        asked,        ///< SimplifyOptions::keep has it
        marked,       ///< it is marked dont_touch or size_only, or is inside a block marked dont_touch
        special,      ///< its library says not to touch it, or that it does more (a level shifter, ...)
        named,        ///< a timing constraint or the power intent names it or its output net
        ports,        ///< two ports, or a port and a constant, would be on one net
        drivers,      ///< a net beside it has several drivers, or one that can be off
        unknown,      ///< a net beside it has a pin whose direction isn't known
        supply,       ///< it drives or reads a power or ground net
        unconnected,  ///< its input is on no net
        routing_rule, ///< the nets beside it have different routing rules or shields
        loop,         ///< a loop of buffers and inverters drives it
        block,        ///< its block would have no cells left
    };
    inline constexpr std::size_t kept_count = 12;
    /// @brief What a report says of it, after "N kept: ".
    std::string_view describe(Kept why);

    struct SimplifyOptions
    {
        /// @brief Cells to keep; a block keeps every cell below it. A block that is placed
        /// more than once is one netlist, so this keeps its cells in every place.
        std::vector<le::InstanceId> keep;
        /// @brief Also takes out a cell between two ports: their nets are joined, as
        /// Verilog's `assign` does.
        bool join_ports = false;
        ProgressOptions progress;
    };

    struct SimplifyReport
    {
        /// @brief Cells taken out, counting each place of a block.
        std::size_t buffers = 0;
        std::size_t inverters = 0;
        /// @brief Buffers and inverters of pairs that stay, by Kept; not counted by place.
        std::array<std::size_t, kept_count> kept{};
        /// @brief Objects that described the nets as they were, and were deleted.
        std::size_t placements = 0;
        std::size_t routes = 0;
        std::size_t global_routes = 0;
        std::size_t parasitics = 0;
        /// @brief Derates, limits and the like that named cells, pins or nets taken out.
        std::size_t constraints = 0;
        /// @brief Why there is no timing in the table; empty when there is.
        std::string no_timing;
        /// @brief The first and the last row, and any between.
        std::vector<Progress> rows;
    };

    /// @brief Simplifies the current Schematic and the blocks below it, as one undo step.
    /// Then compares what drives every pin that is left, and whether inverted, with before;
    /// a difference is an error. An error changes nothing. Opens views itself: call it with none open.
    std::expected<SimplifyReport, std::string> simplify(le::ext::ExtensionContext &ctx, const SimplifyOptions &options = {}, const ProgressListener &listener = {});
}
