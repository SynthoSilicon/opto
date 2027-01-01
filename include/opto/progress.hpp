#pragma once
// The table that every opto command fills as it goes: the size of the design and
// its timing.

#include <le/extension.hpp>

#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <string>

namespace opto
{
    /// @brief The endpoints' slacks, each endpoint's worst over scenarios and path groups.
    struct SlackNumbers
    {
        std::optional<double> worst; // s; none without endpoints
        double total_negative = 0;   // s
        std::size_t failing = 0;
    };

    struct TimingNumbers
    {
        SlackNumbers setup;
        SlackNumbers hold;
    };

    struct Progress
    {
        /// @brief Changes made since the start.
        std::size_t changes = 0;
        /// @brief Leaf cells, counting each place of a block, and their area as in the library.
        std::size_t cells = 0;
        double area = 0;
        std::optional<TimingNumbers> timing;
        /// @brief Since the command started, timing included.
        double seconds = 0;
        /// @brief The part of `seconds` that timing took.
        double timing_seconds = 0;
    };

    struct ProgressOptions
    {
        /// @brief Whether to time the design at all.
        bool timing = true;
        /// @brief How many changes to make between rows; at the start and the end only, by default.
        /// Each row costs a timing update.
        std::size_t every = std::numeric_limits<std::size_t>::max();
    };

    /// @brief Called with each row when it is known, with no view open.
    using ProgressListener = std::function<void(const Progress &)>;
}
