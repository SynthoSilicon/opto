#include "meter.hpp"

#include <sta/timing.hpp>

#include <algorithm>
#include <vector>

namespace opto
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        double since(Clock::time_point start) { return std::chrono::duration<double>(Clock::now() - start).count(); }

        SlackNumbers numbers(const sta::TimingResults &results, sta::Analysis analysis)
        {
            constexpr double none = std::numeric_limits<double>::infinity();
            std::vector<double> worst(results.pin_count(), none);
            for (const le::StaScenarioId scenario : results.scenarios())
                for (const sta::EndpointSlack &end : results.endpoints(analysis, scenario))
                    worst[end.pin.index] = std::min(worst[end.pin.index], end.slack);
            SlackNumbers out;
            for (const double slack : worst)
            {
                if (slack == none)
                    continue;
                out.worst = std::min(out.worst.value_or(slack), slack);
                if (slack < 0)
                {
                    out.total_negative += slack;
                    ++out.failing;
                }
            }
            return out;
        }
    }

    Meter::Meter(le::ext::ExtensionContext &ctx, le::DesignId top, const ProgressOptions &options) : ctx_(ctx), top_(top), start_(Clock::now())
    {
        if (!options.timing)
        {
            no_timing_ = "not asked for";
            return;
        }
        // An update would make a scenario if there were none, which isn't this command's to do.
        bool any = false;
        const le::ext::ReadView view = ctx.read();
        view.root().for_each_sta_scenario_id([&](le::StaScenarioId id) { any = any || view.root().get_sta_scenario(id)->active; });
        if (!any)
            no_timing_ = "there is no active scenario";
    }

    std::expected<TimingNumbers, std::string> Meter::time()
    {
        auto timing = sta::Timing::of(ctx_);
        if (!timing)
            return std::unexpected(timing.error().text);
        const auto results = timing->update();
        if (!results)
            return std::unexpected(results.error().text);
        if (results->design() != top_)
            return std::unexpected(std::string("sta times another design than the current schematic's (sta_bind -top)"));
        return TimingNumbers{.setup = numbers(*results, sta::Analysis::setup), .hold = numbers(*results, sta::Analysis::hold)};
    }

    std::expected<void, std::string> Meter::measure(Progress &row)
    {
        if (no_timing_.empty())
        {
            const Clock::time_point start = Clock::now();
            auto timing = time();
            if (!timing)
                return std::unexpected("timing: " + timing.error());
            row.timing = *timing;
            timing_seconds_ += since(start);
        }
        row.seconds = since(start_);
        row.timing_seconds = timing_seconds_;
        return {};
    }
}
