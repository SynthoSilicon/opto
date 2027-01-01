// opto's Tcl commands' C++ (built into the le_tcl module only): thin wrappers
// that make a context for the console's session and call the core.

#include "opto/simplify.hpp"

#include <le/extension_tcl.hpp>

#include <cstdlib>
#include <expected>
#include <format>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    // Per session, never in statics.
    struct Buffers
    {
        std::string result;     // what the command returns
        std::string last_error; // why it failed
    };

    le::ext::ExtensionContext context() { return le::ext::ExtensionContext(le::ext::tcl_session(), "opto"); }

    // Prints a line at once, through Tcl, as the console shows what goes through its `puts`.
    void print(Tcl_Interp *interp, const std::string &line)
    {
        Tcl_Obj *words[] = {Tcl_NewStringObj("puts", -1), Tcl_NewStringObj(line.c_str(), -1)};
        for (Tcl_Obj *word : words)
            Tcl_IncrRefCount(word);
        Tcl_EvalObjv(interp, 2, words, TCL_EVAL_GLOBAL);
        Tcl_ResetResult(interp);
        for (Tcl_Obj *word : words)
            Tcl_DecrRefCount(word);
    }

    std::expected<std::vector<le::InstanceId>, std::string> cells_of(const le::ext::ReadView &view, const char *tokens)
    {
        std::vector<le::InstanceId> cells;
        std::istringstream lines(tokens);
        for (std::string token; std::getline(lines, token);)
        {
            const auto found = view.resolve_occurrence_token(token);
            if (!found)
                return std::unexpected(found.error());
            const le::InstanceId *cell = std::get_if<le::InstanceId>(&found->id);
            if (!cell)
                return std::unexpected(std::format("{} isn't a cell", token));
            cells.push_back(*cell);
        }
        return cells;
    }

    // The progress table, a row at a time.
    class Table
    {
    public:
        Table(Tcl_Interp *interp, std::string changes, const le::UserUnits &units) : interp_(interp), changes_(std::move(changes)), time_(units.time) {}

        void row(const opto::Progress &row)
        {
            if (!started_)
                header(row.timing.has_value());
            started_ = true;
            std::string line = std::format("{:>10} {:>10} {:>14.3f}", row.changes, row.cells, row.area);
            if (row.timing)
                line += slacks(row.timing->setup) + slacks(row.timing->hold);
            print(interp_, line + std::format(" {:>9.2f}", row.seconds));
        }

    private:
        void header(bool timing)
        {
            const std::string unit = le::format_user_unit(*le::find_user_unit_quantity("time"), time_);
            std::string above = std::format("{:>10} {:>10} {:>14}", "", "", ""), names = std::format("{:>10} {:>10} {:>14}", changes_, "Cells", "Area");
            if (timing)
                for (const char *check : {"setup", "hold"})
                {
                    above += std::format(" | {:<32}", std::format("{} slack ({})", check, unit));
                    names += std::format(" | {:>10} {:>12} {:>8}", "Worst", "Sum below 0", "Failing");
                }
            if (timing)
                print(interp_, above);
            print(interp_, names + std::format(" {:>9}", "Time (s)"));
        }

        std::string slacks(const opto::SlackNumbers &slacks) const
        {
            return std::format(" | {:>10} {:>12.4f} {:>8}", slacks.worst ? std::format("{:.4f}", *slacks.worst / time_) : "-", slacks.total_negative / time_, slacks.failing);
        }

        Tcl_Interp *interp_;
        std::string changes_;
        double time_;
        bool started_ = false;
    };

    std::string count(std::size_t n, std::string_view one, std::string_view many) { return std::format("{} {}", n, n == 1 ? one : many); }

    void print_summary(Tcl_Interp *interp, const opto::SimplifyReport &report)
    {
        print(interp, std::format("opto: {} and {} removed", count(report.buffers, "buffer", "buffers"), count(report.inverters, "inverter", "inverters")));
        for (std::size_t i = 0; i < opto::kept_count; ++i)
            if (report.kept[i] > 0)
                print(interp, std::format("opto: {} kept: {}", report.kept[i], opto::describe(opto::Kept(i))));
        const std::pair<std::size_t, std::pair<const char *, const char *>> deleted[] = {
            {report.placements, {"placement", "placements"}},
            {report.routes, {"route", "routes"}},
            {report.global_routes, {"global route", "global routes"}},
            {report.parasitics, {"net's parasitics", "nets' parasitics"}},
        };
        std::string text;
        for (const auto &[n, names] : deleted)
            if (n > 0)
                text += (text.empty() ? "" : ", ") + count(n, names.first, names.second);
        if (!text.empty())
            print(interp, "opto: deleted with them, or as they no longer fit their nets: " + text);
        if (report.constraints > 0)
            print(interp, std::format("opto: {} named cells or nets that are gone, such as derates and limits", count(report.constraints, "constraint", "constraints")));
        if (!report.no_timing.empty() && report.no_timing != "not asked for")
            print(interp, "opto: no timing in the table: " + report.no_timing);
    }
}

// `every` is how many changes to make between rows, 0 for only the first and the last row.
int opto_simplify_cmd(Tcl_Interp *interp, const char *keep, int join_ports, int timing, int every)
{
    le::ext::ExtensionContext ctx = context();
    Buffers &buffers = ctx.data<Buffers>();
    buffers = {};
    opto::SimplifyOptions options{.join_ports = join_ports != 0};
    options.progress.timing = timing != 0;
    if (every > 0)
        options.progress.every = std::size_t(every);
    le::UserUnits units;
    {
        const le::ext::ReadView view = ctx.read();
        auto cells = cells_of(view, keep);
        if (!cells)
        {
            buffers.last_error = cells.error();
            return 1;
        }
        options.keep = std::move(*cells);
        units = view.user_units();
    }
    Table table(interp, "Removed", units);
    const auto report = opto::simplify(ctx, options, [&](const opto::Progress &row) { table.row(row); });
    if (!report)
    {
        buffers.last_error = report.error();
        return 1;
    }
    print_summary(interp, *report);
    buffers.result = std::to_string(report->buffers + report->inverters);
    return 0;
}

const char *opto_last_error_cmd() { return context().data<Buffers>().last_error.c_str(); }
const char *opto_last_result_cmd() { return context().data<Buffers>().result.c_str(); }
