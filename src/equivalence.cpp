#include "equivalence.hpp"

#include <utility>

namespace opto
{
    namespace
    {
        // Where a group's value comes from, past the buffers and inverters.
        struct Source
        {
            std::uint64_t id = 0;
            bool inverted = false;
            bool known = false;
        };

        constexpr std::uint64_t loop_id = 1;
        constexpr std::uint64_t constant_id = 2; // and on: one for each value

        std::vector<Source> trace(const Module &module)
        {
            std::vector<Source> sources(module.groups.size());
            std::vector<Index> way; // the groups passed
            std::vector<char> on_way(module.groups.size(), 0);
            for (Index start = 0; start < sources.size(); ++start)
            {
                Index at = start;
                Source source;
                while (true)
                {
                    if (sources[at].known)
                    {
                        source = sources[at];
                        break;
                    }
                    if (on_way[at]) // round a loop
                    {
                        source = {.id = loop_id, .known = true};
                        break;
                    }
                    const Group &group = module.groups[at];
                    const Index next = group.repeated() ? module.repeaters[group.repeater].input() : none;
                    on_way[at] = 1;
                    way.push_back(at);
                    if (next != none)
                    {
                        at = next;
                        continue;
                    }
                    // A buffer or inverter without an input is a source like any other cell.
                    source = {.id = mix(group.driven_by) + (group.constant ? constant_id + std::uint64_t(*group.constant) : 0), .known = true};
                    sources[at] = source;
                    on_way[at] = 0;
                    way.pop_back();
                    break;
                }
                for (; !way.empty(); way.pop_back())
                {
                    const Index g = way.back();
                    on_way[g] = 0;
                    if (source.id != loop_id)
                        source.inverted = source.inverted != module.repeaters[module.groups[g].repeater].inverts();
                    sources[g] = source;
                }
            }
            return sources;
        }
    }

    Signature Observed::signature(const Module &module) const
    {
        const std::vector<Source> sources = trace(module);
        Signature out;
        const auto add = [&](std::uint64_t what, Index group)
        {
            const Source &source = sources[group];
            const std::uint64_t value = mix(source.id) + (source.inverted ? 1 : 0);
            out.low += mix(mix(what) ^ value);
            out.high += mix(mix(what + 0x517cc1b727220a95) + 3 * value);
        };
        for (const Seen &seen : seen_)
            add(seen.what, seen.group);
        // One that shares its net with other drivers can't be looked through: what it reads counts.
        for (const Repeater &repeater : module.repeaters)
            if (repeater.input() != none && repeater.output() != none && !module.groups[repeater.output()].repeated())
                add((std::uint64_t{repeater.pins[0].index} << 4) | 15, repeater.input());
        return out;
    }
}
