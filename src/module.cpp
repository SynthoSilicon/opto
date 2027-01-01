#include "module.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <numeric>

namespace opto
{
    namespace
    {
        // Ids of pins and ports in one space.
        std::uint64_t key(le::PinId pin) { return (std::uint64_t{pin.index} << 1) | 1; }
        std::uint64_t key(le::PortId port) { return std::uint64_t{port.index} << 1; }

        // Whether a connection that isn't to a net is to a constant, such as 1'b0.
        bool is_number(std::string_view text)
        {
            const std::size_t quote = text.find('\'');
            const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
            if (!std::ranges::all_of(text.substr(0, quote), digit))
                return false;
            return quote == std::string_view::npos ? !text.empty()
                                                   : std::ranges::all_of(text.substr(quote + 1), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '?'; });
        }

        bool has_routing(const le::NetData &net) { return net.non_default_rule.valid() || !net.shield_nets.empty(); }

        void add(Group &group, PinRole role, std::uint64_t id)
        {
            switch (role)
            {
            case PinRole::load:
                ++group.loads;
                return;
            case PinRole::tristate:
                group.tristate = true;
                [[fallthrough]];
            case PinRole::driver:
                ++group.drivers;
                break;
            case PinRole::both:
                group.both = true;
                break;
            case PinRole::unknown:
                group.unknown = true;
                break;
            case PinRole::supply:
                group.supply = true;
                break;
            }
            group.driven_by += mix(id);
        }
    }

    bool same_routing(const le::Root &root, le::NetId a, le::NetId b)
    {
        static const le::NetData plain{};
        const le::NetData *of_a = root.get_net(a), *of_b = root.get_net(b);
        of_a = of_a ? of_a : &plain;
        of_b = of_b ? of_b : &plain;
        return of_a->non_default_rule == of_b->non_default_rule && std::ranges::equal(of_a->shield_nets, of_b->shield_nets);
    }

    Index Module::group(le::NetId net) const
    {
        return net.index < numbers_->size() ? (*numbers_)[net.index] : none;
    }

    std::expected<Module, std::string> Module::read(const le::Root &root, Cells &cells, le::SchematicId schematic, std::vector<Index> &numbers, PinVisitor *visitor)
    {
        Module out;
        out.schematic = schematic;
        out.numbers_ = &numbers;
        const le::SchematicData &data = *root.get_schematic(schematic);
        const auto fail = [&](const std::string &text)
        { return std::unexpected(std::format("module {}: {}", root.get_design(data.design)->name, text)); };
        if (data.left_out)
            return fail("the netlist has more than connections, which was left out when it was read: " + *data.left_out);

        // Groups, numbered by their first net. `numbers` first has each net's position here.
        const auto &nets = root.get_schematic_nets(schematic);
        std::vector<Index> parent(nets.size());
        std::iota(parent.begin(), parent.end(), Index(0));
        const auto find = [&](Index i)
        {
            while (parent[i] != i)
                i = parent[i] = parent[parent[i]];
            return i;
        };
        for (Index i = 0; i < nets.size(); ++i)
        {
            if (nets[i].index >= numbers.size())
                numbers.resize(std::max<std::size_t>(nets[i].index + 1, numbers.size() * 2), none);
            numbers[nets[i].index] = i;
        }
        for (Index i = 0; i < nets.size(); ++i)
            if (const le::NetId other = root.get_net(nets[i])->joined_to; root.get_net(other))
            {
                const Index a = find(i), b = find(numbers[other.index]);
                parent[std::max(a, b)] = std::min(a, b);
            }
        std::vector<Index> group_of(nets.size());
        for (Index i = 0; i < nets.size(); ++i)
        {
            const Index first = find(i);
            if (first == i)
            {
                group_of[i] = Index(out.groups.size());
                out.groups.emplace_back();
            }
            else
                group_of[i] = group_of[first];
        }
        out.first_.assign(out.groups.size() + 1, 0);
        for (const Index g : group_of)
            ++out.first_[g + 1];
        std::partial_sum(out.first_.begin(), out.first_.end(), out.first_.begin());
        out.grouped_.resize(nets.size());
        std::vector<Index> next(out.first_.begin(), out.first_.end() - 1);
        for (Index i = 0; i < nets.size(); ++i)
        {
            const le::NetData &net = *root.get_net(nets[i]);
            Group &group = out.groups[group_of[i]];
            const bool first = next[group_of[i]] == out.first_[group_of[i]];
            out.grouped_[next[group_of[i]]++] = nets[i];
            numbers[nets[i].index] = group_of[i];
            if (!root.get_net(net.joined_to))
                group.net = nets[i];
            if (!first)
                group.mixed_routing = group.mixed_routing || !same_routing(root, nets[i], group.routed);
            if (has_routing(net) && !group.routed.valid())
                group.routed = nets[i];
            group.supply = group.supply || net.use == le::SignalUse::POWER || net.use == le::SignalUse::GROUND;
            if (net.constant)
                group.constant = net.constant;
        }

        for (const le::PortId id : root.get_schematic_ports(schematic))
        {
            const le::PortData &port = *root.get_port(id);
            const le::NetId net = le::port_net(root, id);
            const Index g = root.get_net(net) ? numbers[net.index] : none;
            if (g == none)
                continue;
            Group &group = out.groups[g];
            group.port = true;
            group.supply = group.supply || port.use == le::SignalUse::POWER || port.use == le::SignalUse::GROUND;
            PinRole role = PinRole::unknown;
            if (port.direction == le::SignalDirection::INPUT)
                role = PinRole::driver;
            else if (port.direction == le::SignalDirection::OUTPUT || port.direction == le::SignalDirection::OUTPUT_TRISTATE)
                role = PinRole::load;
            else if (port.direction == le::SignalDirection::INOUT)
                role = PinRole::both;
            if (role != PinRole::load) // a port that reads is in `port`, not a pin in `loads`
                add(group, role, key(id));
            if (visitor)
                visitor->port(id, role, g);
        }

        const auto &instances = root.get_schematic_instances(schematic);
        out.instances = instances.size();
        for (const le::InstanceId id : instances)
        {
            const le::InstanceData &instance = *root.get_instance(id);
            if (instance.rtl_text)
                return fail(std::format("{} stands for source that wasn't read as a netlist", instance.name));
            const auto found = cells.of(instance);
            if (!found)
                return std::unexpected(found.error());
            const Cell &cell = **found;
            if (cell.block.valid())
                out.blocks.push_back(cell.block);
            else
            {
                ++out.cells;
                out.area += cell.area;
            }
            if (cell.repeater())
                out.repeaters.push_back({.instance = id, .cell = &cell});
            for (const le::PinId pin_id : root.get_instance_pins(id))
            {
                const le::PinData &pin = *root.get_pin(pin_id);
                const bool connected = root.get_net(pin.net) != nullptr;
                if (!connected && pin.raw_expression && !is_number(*pin.raw_expression))
                    return fail(std::format("pin {} of {} is connected to '{}', which wasn't read as nets", pin.name, instance.name, *pin.raw_expression));
                const Index g = connected ? numbers[pin.net.index] : none;
                const PinRole role = cells.role(cell, instance, pin);
                if (g != none)
                    add(out.groups[g], role, key(pin_id));
                if (cell.repeater() && (role == PinRole::load || role == PinRole::driver))
                {
                    const std::size_t side = role == PinRole::load ? 0 : 1;
                    out.repeaters.back().pins[side] = pin_id;
                    out.repeaters.back().groups[side] = g;
                    if (side == 1 && g != none)
                        out.groups[g].repeater = Index(out.repeaters.size() - 1);
                }
                else if (visitor && g != none && role != PinRole::supply)
                    visitor->pin(pin_id, role, g);
            }
        }
        return out;
    }
}
