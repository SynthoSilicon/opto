#include "simplify_plan.hpp"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <optional>
#include <ranges>

namespace opto
{
    namespace
    {
        // Each net (a Group) gets a home: the net whose signal it can join, once the
        // cells between are gone. It is its own home when what drives it stays. Going from
        // each net that no candidate drives towards the loads, a buffer's output gets its
        // input's home; an inverter's gets the home of the input of the inverter that drives its
        // own input's home, if there is one. That one goes too once nothing reads its output.
        class Planner
        {
        public:
            Planner(const le::Root &root, const Module &module, const PlanInput &input) : root_(root), module_(module), input_(input) {}

            ModulePlan run()
            {
                classify();
                spread();
                drop_paired();
                count_kept();
                if (module_.instances > 0 && removed_count_ == module_.instances)
                {
                    // A module without cells would be read as a library cell.
                    ModulePlan none_go;
                    none_go.kept = out_.kept;
                    none_go.kept[std::size_t(Kept::block)] += removed_count_;
                    return none_go;
                }
                write();
                return std::move(out_);
            }

        private:
            const Repeater &repeater(Index r) const { return module_.repeaters[r]; }
            const Group &group(Index g) const { return module_.groups[g]; }

            // Why a cell can't go, whatever is around it.
            std::optional<Kept> fixed(const Repeater &r) const
            {
                if (input_.keep.contains(r.instance))
                    return Kept::asked;
                if (input_.keep_all)
                    return input_.keep_all;
                if (const le::InstanceData *instance = root_.get_instance(r.instance); instance->dont_touch || instance->size_only)
                    return Kept::marked;
                if (r.cell->special)
                    return Kept::special;
                const bool output = r.output() != none;
                if (input_.named.cells.contains(r.instance) || (output && named_[r.output()]))
                    return Kept::named;
                if (!output)
                    return std::nullopt; // drives nothing, so nothing else matters
                if (r.input() == none)
                    return Kept::unconnected;
                const Group &in = group(r.input()), &out = group(r.output());
                if (in.supply || out.supply)
                    return Kept::supply;
                if (in.both || in.unknown || out.both || out.unknown)
                    return Kept::unknown;
                if (in.drivers > 1 || in.tristate || (in.constant && in.drivers > 0) || !out.repeated())
                    return Kept::drivers;
                if (in.mixed_routing || out.mixed_routing || !same_routing(root_, in.routed, out.routed))
                    return Kept::routing_rule;
                return std::nullopt;
            }

            void classify()
            {
                const std::size_t groups = module_.groups.size(), repeaters = module_.repeaters.size();
                named_.assign(groups, 0);
                anchored_.assign(groups, 0);
                for (Index g = 0; g < groups; ++g)
                {
                    anchored_[g] = group(g).port || group(g).constant.has_value();
                    for (const le::NetId net : module_.nets(g))
                    {
                        named_[g] = named_[g] || input_.named.nets.contains(net);
                        anchored_[g] = anchored_[g] || named_[g] || input_.physical.contains(net);
                    }
                }
                why_.resize(repeaters);
                candidate_.resize(repeaters);
                removed_.assign(repeaters, 0);
                first_reader_.assign(groups + 1, 0);
                for (Index r = 0; r < repeaters; ++r)
                {
                    why_[r] = fixed(repeater(r));
                    candidate_[r] = !why_[r] && repeater(r).input() != none && repeater(r).output() != none;
                    if (candidate(r))
                        ++first_reader_[repeater(r).input() + 1];
                }
                std::partial_sum(first_reader_.begin(), first_reader_.end(), first_reader_.begin());
                readers_.resize(first_reader_.back());
                std::vector<Index> next(first_reader_.begin(), first_reader_.end() - 1);
                for (Index r = 0; r < repeaters; ++r)
                    if (candidate(r))
                        readers_[next[repeater(r).input()]++] = r;
            }

            // Whether what it drives may get another home. One without an output only goes itself.
            bool candidate(Index r) const { return candidate_[r]; }

            void set_home(Index g, Index home)
            {
                home_[g] = home;
                order_.push_back(g);
                if (g != home)
                {
                    loads_[home] += group(g).loads;
                    anchors_[home] += anchored_[g];
                }
            }

            void remove(Index r)
            {
                removed_[r] = 1;
                ++removed_count_;
                if (repeater(r).input() != none && home_[repeater(r).input()] != none)
                    --loads_[home_[repeater(r).input()]];
            }

            // Whether the nets of two homes can be one: of two that must both stay, one has to be joined to the other.
            bool fits(Index home, Index g) const { return input_.join_ports || anchors_[home] == 0 || !anchored_[g]; }

            void spread()
            {
                const std::size_t groups = module_.groups.size();
                home_.assign(groups, none);
                driver_.assign(groups, none);
                loads_.resize(groups);
                anchors_.resize(groups);
                for (Index g = 0; g < groups; ++g)
                {
                    loads_[g] = group(g).loads;
                    anchors_[g] = anchored_[g];
                }
                paired_.assign(module_.repeaters.size(), 0);
                for (Index root = 0; root < groups; ++root)
                {
                    if (group(root).repeated() && candidate(group(root).repeater))
                        continue;
                    first_of_step_.push_back(Index(order_.size()));
                    set_home(root, root);
                    for (std::size_t at = first_of_step_.back(); at < order_.size(); ++at)
                        for (Index i = first_reader_[order_[at]]; i < first_reader_[order_[at] + 1]; ++i)
                            visit(readers_[i]);
                }
                for (Index r = 0; r < module_.repeaters.size(); ++r)
                {
                    if (!why_[r] && repeater(r).output() == none && !repeater(r).inverts())
                        loose_.push_back(r);
                    else if (candidate(r) && home_[repeater(r).input()] == none)
                        why_[r] = Kept::loop;
                }
                for (const Index r : loose_)
                    remove(r);
            }

            void visit(Index r)
            {
                const Index g = repeater(r).output(), from = home_[repeater(r).input()];
                Index home = from, pair = none;
                if (repeater(r).inverts())
                {
                    pair = driver_[from];
                    home = pair == none ? none : home_[repeater(pair).input()];
                }
                if (home != none && fits(home, g))
                {
                    set_home(g, home);
                    remove(r);
                    if (pair != none)
                        paired_[pair] = 1;
                    return;
                }
                if (home != none)
                    why_[r] = Kept::ports;
                set_home(g, g);
                if (repeater(r).inverts())
                {
                    driver_[g] = r;
                    inverters_.push_back(r);
                }
            }

            // Takes out inverters whose loads all went past them. The last first, as each reads another's output.
            void drop_paired()
            {
                for (const Index r : std::views::reverse(inverters_))
                {
                    const Index g = repeater(r).output();
                    if (paired_[r] && loads_[g] == 0 && anchors_[g] == 0)
                        remove(r);
                }
            }

            // An inverter only counts as kept beside another, as one alone is no pair.
            void count_kept()
            {
                std::vector<char> driven(module_.groups.size(), 0), read(module_.groups.size(), 0);
                const auto at = [&](Index g) { return home_[g] == none ? g : home_[g]; };
                const auto stays = [&](Index r) { return !removed_[r] && repeater(r).inverts() && repeater(r).input() != none && repeater(r).output() != none; };
                for (Index r = 0; r < module_.repeaters.size(); ++r)
                    if (stays(r))
                    {
                        driven[at(repeater(r).output())] = 1;
                        read[at(repeater(r).input())] = 1;
                    }
                for (Index r = 0; r < module_.repeaters.size(); ++r)
                    if (!removed_[r] && why_[r] && (!repeater(r).inverts() || (stays(r) && (driven[at(repeater(r).input())] || read[at(repeater(r).output())]))))
                        ++out_.kept[std::size_t(*why_[r])];
            }

            void move_pins(le::NetId from, le::NetId to)
            {
                for (const le::PinId pin : root_.get_net_pins(from))
                    if (!gone_.contains(root_.get_pin(pin)->instance))
                        out_.move.emplace_back(pin, to);
            }

            void end_step()
            {
                const ModulePlan::Step end{out_.remove.size(), out_.move.size(), out_.join.size(), out_.drop.size(), out_.changed.size()};
                if (end.remove > (out_.steps.empty() ? 0 : out_.steps.back().remove))
                    out_.steps.push_back(end);
            }

            void write()
            {
                for (Index r = 0; r < module_.repeaters.size(); ++r)
                    if (removed_[r])
                        gone_.insert(repeater(r).instance);
                // The groups of each home, which are together in a step but not in `order_`.
                const std::size_t groups = module_.groups.size();
                std::vector<Index> next_member(groups, none), last_member(groups);
                std::iota(last_member.begin(), last_member.end(), Index(0));
                std::vector<char> lost(groups, 0);
                // What drives nothing goes with the net it reads, which can go too.
                std::ranges::stable_sort(loose_, {}, [&](Index r) { return repeater(r).input(); });
                for (const Index g : order_)
                    if (home_[g] != g)
                    {
                        next_member[last_member[home_[g]]] = g;
                        last_member[home_[g]] = g;
                    }
                for (Index r = 0; r < module_.repeaters.size(); ++r)
                    if (removed_[r] && repeater(r).input() != none)
                        lost[home_[repeater(r).input()] == none ? repeater(r).input() : home_[repeater(r).input()]] = 1;
                for (std::size_t step = 0; step < first_of_step_.size(); ++step)
                {
                    const std::size_t end = step + 1 < first_of_step_.size() ? first_of_step_[step + 1] : order_.size();
                    for (std::size_t at = first_of_step_[step]; at < end; ++at)
                    {
                        const Index g = order_[at];
                        if (const Index r = group(g).repeater; group(g).repeated() && removed_[r])
                            out_.remove.push_back(r);
                        for (const Index r : std::ranges::equal_range(loose_, g, {}, [&](Index r) { return repeater(r).input(); }))
                            out_.remove.push_back(r);
                        if (home_[g] == g)
                            write_home(g, next_member, lost[g]);
                    }
                    end_step();
                }
                for (const Index r : loose_)
                    if (const Index g = repeater(r).input(); g == none || home_[g] == none)
                    {
                        out_.remove.push_back(r);
                        if (g != none)
                            std::ranges::copy(module_.nets(g), std::back_inserter(out_.changed));
                        end_step();
                    }
            }

            void write_home(Index home, const std::vector<Index> &next_member, bool lost)
            {
                if (next_member[home] == none && !lost)
                    return;
                const Index driver = group(home).repeater;
                const bool gone = group(home).repeated() && removed_[driver]; // an inverter that was paired
                // The net that stays is one that has to, else the home's own.
                Index stays = home;
                if (!anchored_[home])
                    for (Index g = next_member[home]; g != none && stays == home; g = next_member[g])
                        if (anchored_[g])
                            stays = g;
                const le::NetId net = group(stays).net;
                for (Index g = home; g != none; g = next_member[g])
                {
                    for (const le::NetId one : module_.nets(g))
                        out_.changed.push_back(one);
                    if (g == stays && !gone)
                        continue;
                    if (anchored_[g])
                    {
                        out_.join.emplace_back(group(g).net, net);
                        continue;
                    }
                    for (const le::NetId one : module_.nets(g))
                    {
                        if (!gone)
                            move_pins(one, net);
                        out_.drop.push_back(one);
                    }
                }
            }

            const le::Root &root_;
            const Module &module_;
            const PlanInput &input_;
            ModulePlan out_;

            // By group.
            std::vector<char> named_, anchored_;
            std::vector<Index> first_reader_, readers_; // the candidates that read each
            std::vector<Index> home_;
            std::vector<Index> driver_; // of a home: the inverter that drives it, if that may be paired
            std::vector<Index> loads_;  // of a home: what reads any of its groups and stays
            std::vector<Index> anchors_; // of a home: how many of its groups have to stay
            std::vector<Index> order_;  // groups as they got a home
            std::vector<Index> first_of_step_;

            // By repeater.
            std::vector<std::optional<Kept>> why_;
            std::vector<char> candidate_; // as it was at first: `why_` can still get a reason
            std::vector<char> removed_, paired_;
            std::vector<Index> inverters_; // those that stayed at first, in order
            std::vector<Index> loose_;     // buffers that drive nothing
            std::size_t removed_count_ = 0;
            IdSet<le::InstanceId> gone_;
        };
    }

    ModulePlan plan(const le::Root &root, const Module &module, const PlanInput &input) { return Planner(root, module, input).run(); }
}
