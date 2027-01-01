#include "physical.hpp"

#include <map>

namespace opto
{
    namespace
    {
        // What is described as seen from one Schematic.
        struct Seen
        {
            std::vector<le::LayoutId> layouts; // that have routes
            std::vector<le::GlobalRouteId> global_routes;
            std::vector<le::NetParasiticsId> parasitics;
        };

        le::SchematicId start(const le::Root &root, const le::OccurrenceOf<le::NetId> &net)
        {
            if (!net.occurrence.empty())
            {
                const le::InstanceData *first = root.get_instance(net.occurrence.path.front());
                return first ? first->schematic : le::SchematicId{};
            }
            const le::NetData *data = root.get_net(net.id);
            return data ? data->schematic : le::SchematicId{};
        }
    }

    std::expected<std::vector<PhysicalObjects>, std::string> physical_objects(const le::ext::WriteView &view, const NetBatches &changes, std::size_t batches,
                                                                              const std::vector<le::DesignId> &cells)
    {
        std::vector<PhysicalObjects> out(batches);
        const le::Root &root = view.root();
        std::map<le::SchematicId, Seen> from;
        root.for_each_layout_id([&](le::LayoutId id) {
            const le::SchematicId schematic = root.get_design_schematic(root.get_layout(id)->design);
            if (root.get_schematic(schematic) && !root.get_layout_routes(id).empty())
                from[schematic].layouts.push_back(id);
        });
        root.for_each_global_route_id([&](le::GlobalRouteId id) { from[start(root, root.get_global_route(id)->net)].global_routes.push_back(id); });
        root.for_each_net_parasitics_id([&](le::NetParasiticsId id) { from[start(root, root.get_net_parasitics(id)->net)].parasitics.push_back(id); });

        for (const auto &[schematic, seen] : from)
        {
            if (!root.get_schematic(schematic))
                continue; // its net is gone already
            const auto flat = view.connectivity(root.get_schematic(schematic)->design, {.leaf_designs = cells});
            if (!flat)
                return std::unexpected(flat.error());
            using At = le::FlatConnectivity::Index;
            std::vector<std::uint32_t> batch_of((*flat)->nets().size(), NetBatches::unchanged);
            NetBatches whole; // by any part of a changed net
            for (At net = 0; net < batch_of.size(); ++net)
            {
                if ((*flat)->nets()[net].removed)
                    continue;
                for (const auto &segment : (*flat)->segments(net))
                    batch_of[net] = std::min(batch_of[net], changes.of(segment.net));
                if (batch_of[net] != NetBatches::unchanged && !seen.layouts.empty())
                    for (const auto &segment : (*flat)->segments(net))
                        whole.set(segment.net, batch_of[net]);
            }
            for (const le::LayoutId layout : seen.layouts)
                for (const le::RouteId id : root.get_layout_routes(layout))
                    if (const std::uint32_t batch = whole.of(root.get_route(id)->net); root.get_net(root.get_route(id)->net) && batch != NetBatches::unchanged)
                        out[batch].routes.push_back(id);
            const auto add = [&](const auto &ids, auto net_of, auto member)
            {
                for (const auto id : ids)
                    if (const At net = (*flat)->net(net_of(id)); net != le::FlatConnectivity::none && batch_of[net] != NetBatches::unchanged)
                        (out[batch_of[net]].*member).push_back(id);
            };
            add(seen.global_routes, [&](le::GlobalRouteId id) { return root.get_global_route(id)->net; }, &PhysicalObjects::global_routes);
            add(seen.parasitics, [&](le::NetParasiticsId id) { return root.get_net_parasitics(id)->net; }, &PhysicalObjects::parasitics);
        }
        return out;
    }
}
