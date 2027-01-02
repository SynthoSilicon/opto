#include "opto/simplify.hpp"

#include "equivalence.hpp"
#include "meter.hpp"
#include "module.hpp"
#include "physical.hpp"
#include "references.hpp"
#include "simplify_plan.hpp"

#include <liberty/compiled.hpp>
#include <liberty/session.hpp>

#include <algorithm>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>

namespace opto
{
    std::string_view describe(Kept why)
    {
        switch (why)
        {
        case Kept::asked:
            return "as asked";
        case Kept::marked:
            return "marked dont_touch or size_only, or inside a block that is marked dont_touch";
        case Kept::special:
            return "the library says not to touch it, or that it does more than buffer";
        case Kept::named:
            return "a timing constraint or the power intent names it or its output net";
        case Kept::ports:
            return "without it, two nets that have to stay, as those of ports, would be one";
        case Kept::drivers:
            return "a net beside it has several drivers, or one that can be off";
        case Kept::unknown:
            return "a net beside it has a pin that is bidirectional or of unknown direction";
        case Kept::supply:
            return "a net beside it is power or ground";
        case Kept::unconnected:
            return "its input is on no net";
        case Kept::routing_rule:
            return "the nets beside it have different routing rules or shields";
        case Kept::loop:
            return "a loop of buffers and inverters drives it";
        case Kept::block:
            return "its block would have no cells left";
        }
        return {};
    }

    namespace
    {
        struct Gone
        {
            le::InstanceId instance;
            bool inverter = false;
            double area = 0;
        };

        // One Schematic and what is to happen to it.
        struct Work
        {
            le::SchematicId schematic;
            std::vector<le::SchematicId> blocks;
            std::size_t places = 0;
            std::size_t cells = 0;
            double area = 0;
            ModulePlan plan;
            std::vector<Gone> gone; // as plan.remove
            Signature before;
        };

        struct Design
        {
            le::DesignId top;
            std::vector<Work> modules; // blocks before what places them
            std::vector<le::DesignId> library_blocks;
            std::size_t constraints = 0;
            std::size_t cells = 0;
            double area = 0;
        };

        // Steps of modules that are edited in one go.
        struct Batch
        {
            struct Part
            {
                std::size_t module = 0;
                std::size_t first = 0, end = 0; // steps
            };
            std::vector<Part> parts;
        };

        std::expected<std::shared_ptr<const liberty::CompiledLibraries>, std::string> libraries(le::ext::ExtensionContext &ctx, const le::Root &root)
        {
            auto liberty_ctx = ctx.other("liberty");
            if (!liberty_ctx)
                return std::unexpected(liberty_ctx.error());
            auto found = liberty::libraries(*liberty_ctx, root);
            if (!found || found->libraries().empty())
                return std::unexpected(std::string("no Liberty library is loaded, so which cells are buffers and inverters isn't known"));
            return found;
        }

        using KeptSchematics = std::unordered_map<le::SchematicId, Kept>;

        // Every Schematic below and with the one of a kept block. One that is in `kept` has all those below it there too.
        void keep_below(const le::Root &root, le::SchematicId schematic, Kept why, KeptSchematics &kept)
        {
            if (!root.get_schematic(schematic) || !kept.try_emplace(schematic, why).second)
                return;
            for (const le::InstanceId id : root.get_schematic_instances(schematic))
                keep_below(root, root.get_design_schematic(root.get_instance(id)->reference_design), why, kept);
        }

        class Reader
        {
        public:
            Reader(const le::Root &root, Cells &cells, const SimplifyOptions &options) : root_(root), cells_(cells), join_ports_(options.join_ports), named_(named_by_constraints(root))
            {
                root.for_each_physical_port_id([&](le::PhysicalPortId id) {
                    if (const le::NetId net = root.get_physical_port(id)->net; root.get_net(net))
                        physical_.insert(net);
                });
            }

            std::expected<void, std::string> keep(const std::vector<le::InstanceId> &instances)
            {
                for (const le::InstanceId id : instances)
                {
                    const le::InstanceData *instance = root_.get_instance(id);
                    if (!instance)
                        return std::unexpected(std::string("a cell to keep doesn't exist"));
                    keep_.insert(id);
                    const auto cell = cells_.of(*instance);
                    if (!cell)
                        return std::unexpected(cell.error());
                    if ((*cell)->block.valid())
                        keep_below(root_, (*cell)->block, Kept::asked, keep_all_);
                }
                return {};
            }

            // Keeps what is inside each block marked dont_touch. A mark anywhere in the session counts, as one
            // above the current schematic covers what is in it too.
            void keep_marked()
            {
                root_.for_each_instance_id([&](le::InstanceId id) {
                    if (const le::InstanceData *instance = root_.get_instance(id); instance->dont_touch)
                        keep_below(root_, root_.get_design_schematic(instance->reference_design), Kept::marked, keep_all_);
                });
            }

            // Reads `schematic` and those below it, each once.
            std::expected<void, std::string> read(le::SchematicId schematic, std::vector<Work> &out)
            {
                if (const auto known = at_.find(schematic); known != at_.end())
                {
                    if (known->second == none)
                        return std::unexpected(std::format("module {} is inside itself", root_.get_design(root_.get_schematic(schematic)->design)->name));
                    return {};
                }
                at_[schematic] = none;
                Work work{.schematic = schematic};
                {
                    Observed observed;
                    const auto module = Module::read(root_, cells_, schematic, numbers_, &observed);
                    if (!module)
                        return std::unexpected(module.error());
                    PlanInput input{.named = named_, .physical = physical_, .keep = keep_, .keep_all = std::nullopt, .join_ports = join_ports_};
                    if (const auto kept = keep_all_.find(schematic); kept != keep_all_.end())
                        input.keep_all = kept->second;
                    work.plan = plan(root_, *module, input);
                    if (!work.plan.empty())
                        work.before = observed.signature(*module);
                    for (const Index r : work.plan.remove)
                    {
                        const Repeater &repeater = module->repeaters[r];
                        work.gone.push_back({repeater.instance, repeater.inverts(), repeater.cell->area});
                    }
                    work.cells = module->cells;
                    work.area = module->area;
                    work.blocks = module->blocks;
                }
                for (const le::SchematicId block : work.blocks)
                    if (auto below = read(block, out); !below)
                        return below;
                at_[schematic] = Index(out.size());
                out.push_back(std::move(work));
                return {};
            }

            void count_places(std::vector<Work> &modules) const
            {
                modules.back().places = 1;
                for (std::size_t i = modules.size(); i-- > 0;)
                    for (const le::SchematicId block : modules[i].blocks)
                        modules[at_.at(block)].places += modules[i].places;
            }

        private:
            const le::Root &root_;
            Cells &cells_;
            bool join_ports_;
            Named named_;
            IdSet<le::NetId> physical_;
            IdSet<le::InstanceId> keep_;
            KeptSchematics keep_all_;
            std::vector<Index> numbers_;
            std::unordered_map<le::SchematicId, Index> at_;
        };

        std::expected<Design, std::string> read_design(le::ext::ExtensionContext &ctx, const le::ext::ReadView &view, const SimplifyOptions &options)
        {
            const le::Root &root = view.root();
            const le::SchematicId top = view.current_schematic();
            if (!root.get_schematic(top))
                return std::unexpected(std::string("there is no current schematic"));
            const auto compiled = libraries(ctx, root);
            if (!compiled)
                return std::unexpected(compiled.error());
            Cells cells(root, *compiled);
            Design design{.top = root.get_schematic(top)->design};
            Reader reader(root, cells, options);
            if (auto kept = reader.keep(options.keep); !kept)
                return std::unexpected(kept.error());
            reader.keep_marked();
            if (auto read = reader.read(top, design.modules); !read)
                return std::unexpected(read.error());
            reader.count_places(design.modules);

            IdSet<le::InstanceId> gone;
            IdSet<le::NetId> dropped;
            for (const Work &work : design.modules)
            {
                design.cells += work.cells * work.places;
                design.area += work.area * double(work.places);
                for (const Gone &one : work.gone)
                    gone.insert(one.instance);
                for (const le::NetId net : work.plan.drop)
                    dropped.insert(net);
            }
            design.constraints = gone.size() ? going_constraints(root, gone, dropped) : 0;
            root.for_each_design_id([&](le::DesignId id) {
                const le::SchematicId schematic = root.get_design_schematic(id);
                if (root.get_schematic(schematic) && !root.get_schematic_instances(schematic).empty() && cells.in_library(root.get_design(id)->name))
                    design.library_blocks.push_back(id);
            });
            return design;
        }

        std::vector<Batch> batches(const Design &design, std::size_t every)
        {
            std::vector<Batch> out;
            std::size_t changes = every; // in the last batch, by place
            for (std::size_t m = 0; m < design.modules.size(); ++m)
            {
                const ModulePlan &plan = design.modules[m].plan;
                std::size_t from = 0;
                for (std::size_t s = 0; s < plan.steps.size(); ++s)
                {
                    if (out.empty() || changes >= every)
                    {
                        out.emplace_back();
                        changes = 0;
                    }
                    if (out.back().parts.empty() || out.back().parts.back().module != m)
                        out.back().parts.push_back({m, s, s});
                    out.back().parts.back().end = s + 1;
                    changes += (plan.steps[s].remove - from) * design.modules[m].places;
                    from = plan.steps[s].remove;
                }
            }
            return out;
        }

        // The part of a plan's list that some of its steps make.
        template <class T>
        std::span<const T> part(const std::vector<T> &list, const ModulePlan &plan, const Batch::Part &steps, std::size_t ModulePlan::Step::*end)
        {
            const std::size_t from = steps.first == 0 ? 0 : plan.steps[steps.first - 1].*end;
            return std::span(list).subspan(from, plan.steps[steps.end - 1].*end - from);
        }

        // Whether nobody else changed the netlist since `since`, as a listener could between two views.
        bool untouched(const le::ChangeLog &log, std::uint64_t since)
        {
            if (!log.covers(since))
                return false;
            bool same = true;
            log.for_each_since(since, [&](const le::ChangeLogEntry &entry) {
                using enum le::ChangeKlass;
                same = same && entry.klass != Instance && entry.klass != Pin && entry.klass != Net && entry.klass != Port && entry.klass != Schematic && entry.klass != Design;
            });
            return same;
        }

        // The edits of one row, over as many write views as it takes. Listeners hear of changes when a view opens or
        // the command ends, and of more than the change log holds only that anything may have changed: sta would time
        // the whole design again.
        class Edits
        {
        public:
            /// @brief Objects to change in one go.
            static constexpr std::size_t piece = 4096;

            Edits(le::ext::ExtensionContext &ctx, std::uint64_t &as_read) : ctx_(ctx), as_read_(as_read) {}
            ~Edits() { close(); }
            Edits(const Edits &) = delete;
            Edits &operator=(const Edits &) = delete;

            // The view to edit through, a new one once the last has many changes. An error if something else edited in between.
            std::expected<le::ext::WriteView *, std::string> view()
            {
                if (view_ && view_->root().change_log().end_sequence() - as_read_ >= many)
                    close();
                if (!view_)
                {
                    view_.reset(new le::ext::WriteView(ctx_.write("opto_simplify")));
                    if (!untouched(view_->root().change_log(), as_read_))
                        return std::unexpected(std::string("something else changed the netlist meanwhile"));
                }
                return view_.get();
            }

            // Calls `edit(view, part)` for each part of `list`.
            template <class T, class Edit>
            std::expected<void, std::string> each(std::span<const T> list, const Edit &edit)
            {
                for (std::size_t from = 0; from < list.size(); from += piece)
                {
                    const auto to = view();
                    if (!to)
                        return std::unexpected(to.error());
                    if (auto done = edit(**to, list.subspan(from, std::min(piece, list.size() - from))); !done)
                        return done;
                }
                return {};
            }

        private:
            static constexpr std::uint64_t many = le::ChangeLog::kCapacity / 4;

            void close()
            {
                if (view_)
                    as_read_ = view_->root().change_log().end_sequence();
                view_.reset();
            }

            le::ext::ExtensionContext &ctx_;
            std::uint64_t &as_read_;
            std::unique_ptr<le::ext::WriteView> view_; // a view can't be moved
        };

        std::expected<void, std::string> apply(Edits &edits, const Design &design, const Batch &batch, const PhysicalObjects &physical, SimplifyReport &report)
        {
            using View = le::ext::WriteView;
            std::vector<le::InstanceId> instances;
            std::vector<le::NetId> nets;
            for (const Batch::Part &steps : batch.parts)
            {
                const Work &work = design.modules[steps.module];
                auto moved = edits.each(part(work.plan.move, work.plan, steps, &ModulePlan::Step::move), [](View &view, auto moves) -> std::expected<void, std::string>
                                        {
                    for (const auto &[pin, net] : moves)
                        if (auto done = view.update_pin(pin, {.net = net}); !done)
                            return done;
                    return {}; });
                if (!moved)
                    return moved;
                auto joined = edits.each(part(work.plan.join, work.plan, steps, &ModulePlan::Step::join), [](View &view, auto joins) -> std::expected<void, std::string>
                                         {
                    for (const auto &[net, to] : joins)
                        if (auto done = view.update_net(net, {.joined_to = to}); !done)
                            return done;
                    return {}; });
                if (!joined)
                    return joined;
                for (const Gone &gone : part(work.gone, work.plan, steps, &ModulePlan::Step::remove))
                {
                    instances.push_back(gone.instance);
                    (gone.inverter ? report.inverters : report.buffers) += work.places;
                }
                std::ranges::copy(part(work.plan.drop, work.plan, steps, &ModulePlan::Step::drop), std::back_inserter(nets));
            }
            std::vector<le::PlacementId> placements;
            auto placed = edits.each(std::span<const le::InstanceId>(instances), [&](View &view, auto some) -> std::expected<void, std::string>
                                     {
                placements.clear();
                for (const le::InstanceId instance : some)
                    std::ranges::copy(view.root().get_instance_placements(instance), std::back_inserter(placements));
                report.placements += placements.size();
                return view.delete_placement_batch(placements); });
            report.routes += physical.routes.size();
            report.global_routes += physical.global_routes.size();
            report.parasitics += physical.parasitics.size();
            return placed.and_then([&] { return edits.each(std::span(physical.routes), [](View &view, auto some) { return view.delete_route_batch(some); }); })
                .and_then([&] { return edits.each(std::span(physical.global_routes), [](View &view, auto some) { return view.delete_global_route_batch(some); }); })
                .and_then([&] { return edits.each(std::span(physical.parasitics), [](View &view, auto some) { return view.delete_net_parasitics_batch(some); }); })
                .and_then([&] { return edits.each(std::span<const le::InstanceId>(instances), [](View &view, auto some) { return view.delete_instance_batch(some); }); })
                .and_then([&] { return edits.each(std::span<const le::NetId>(nets), [](View &view, auto some) { return view.delete_net_batch(some); }); });
        }

        std::expected<void, std::string> check(le::ext::ExtensionContext &ctx, const Design &design)
        {
            const le::ext::ReadView view = ctx.read();
            const auto compiled = libraries(ctx, view.root());
            if (!compiled)
                return std::unexpected(compiled.error());
            Cells cells(view.root(), *compiled);
            std::vector<Index> numbers;
            for (const Work &work : design.modules)
            {
                if (work.plan.empty())
                    continue;
                Observed observed;
                const auto module = Module::read(view.root(), cells, work.schematic, numbers, &observed);
                if (!module)
                    return std::unexpected(module.error());
                if (observed.signature(*module) != work.before)
                    return std::unexpected(std::format("module {} would do something else afterwards, which is an error in opto_simplify: nothing was changed",
                                                       view.root().get_design(view.root().get_schematic(work.schematic)->design)->name));
            }
            return {};
        }

        std::expected<SimplifyReport, std::string> run(le::ext::ExtensionContext &ctx, const SimplifyOptions &options, const ProgressListener &listener)
        {
            SimplifyReport report;
            Design design;
            std::uint64_t as_read = 0;
            {
                const le::ext::ReadView view = ctx.read();
                auto read = read_design(ctx, view, options);
                if (!read)
                    return std::unexpected(std::move(read.error()));
                design = std::move(*read);
                as_read = view.root().change_log().end_sequence();
            }
            report.constraints = design.constraints;
            for (const Work &work : design.modules)
                for (std::size_t i = 0; i < kept_count; ++i)
                    report.kept[i] += work.plan.kept[i];

            Meter meter(ctx, design.top, options.progress);
            report.no_timing = meter.no_timing();
            const auto measure = [&]() -> std::expected<void, std::string>
            {
                Progress row{.changes = report.buffers + report.inverters, .cells = design.cells, .area = design.area, .timing = {}};
                if (auto done = meter.measure(row); !done)
                    return done;
                report.rows.push_back(row);
                if (listener)
                    listener(row);
                return {};
            };
            if (auto done = measure(); !done)
                return std::unexpected(done.error());

            const std::vector<Batch> work = batches(design, std::max<std::size_t>(options.progress.every, 1));
            std::vector<PhysicalObjects> physical;
            for (std::size_t b = 0; b < work.size(); ++b)
            {
                {
                    Edits edits(ctx, as_read);
                    const auto view = edits.view();
                    if (!view)
                        return std::unexpected(view.error());
                    if (b == 0)
                    {
                        NetBatches changes;
                        for (std::size_t i = 0; i < work.size(); ++i)
                            for (const Batch::Part &steps : work[i].parts)
                                for (const le::NetId net : part(design.modules[steps.module].plan.changed, design.modules[steps.module].plan, steps, &ModulePlan::Step::changed))
                                    changes.set(net, std::uint32_t(i));
                        auto found = physical_objects(**view, changes, work.size(), design.library_blocks);
                        if (!found)
                            return std::unexpected(std::move(found.error()));
                        physical = std::move(*found);
                    }
                    if (auto done = apply(edits, design, work[b], physical[b], report); !done)
                        return std::unexpected(done.error());
                    for (const Batch::Part &steps : work[b].parts)
                        for (const Gone &gone : part(design.modules[steps.module].gone, design.modules[steps.module].plan, steps, &ModulePlan::Step::remove))
                        {
                            design.cells -= design.modules[steps.module].places;
                            design.area -= gone.area * double(design.modules[steps.module].places);
                        }
                }
                if (b + 1 == work.size())
                    if (auto same = check(ctx, design); !same)
                        return std::unexpected(same.error());
                if (auto done = measure(); !done)
                    return std::unexpected(done.error());
            }
            return report;
        }
    }

    std::expected<SimplifyReport, std::string> simplify(le::ext::ExtensionContext &ctx, const SimplifyOptions &options, const ProgressListener &listener)
    {
        le::ext::Transaction transaction = ctx.transaction("opto_simplify");
        auto report = run(ctx, options, listener);
        if (!report)
            transaction.fail();
        return report;
    }
}
