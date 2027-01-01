#pragma once
// Measures the rows of a command's progress table.

#include "opto/progress.hpp"

#include <chrono>
#include <expected>
#include <string>

namespace opto
{
    class Meter
    {
    public:
        /// @brief Starts the clock. With no view open.
        Meter(le::ext::ExtensionContext &ctx, le::DesignId top, const ProgressOptions &options);

        /// @brief Why rows have no timing; empty when they have.
        const std::string &no_timing() const { return no_timing_; }

        /// @brief Fills in a row's timing and seconds. With no view open.
        std::expected<void, std::string> measure(Progress &row);

    private:
        std::expected<TimingNumbers, std::string> time();

        le::ext::ExtensionContext &ctx_;
        le::DesignId top_;
        std::string no_timing_;
        std::chrono::steady_clock::time_point start_;
        double timing_seconds_ = 0;
    };
}
