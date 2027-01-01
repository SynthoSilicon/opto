#pragma once
// Routes, global routes and parasitics of nets that are about to change. They describe
// the nets as they were, so they go.

#include <le/extension.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <string>
#include <vector>

namespace opto
{
    struct PhysicalObjects
    {
        std::vector<le::RouteId> routes;
        std::vector<le::GlobalRouteId> global_routes;
        std::vector<le::NetParasiticsId> parasitics;
    };

    /// @brief When each net changes: the number of a batch by the net's index, unchanged for none.
    class NetBatches
    {
    public:
        static constexpr std::uint32_t unchanged = std::numeric_limits<std::uint32_t>::max();
        void set(le::NetId net, std::uint32_t batch)
        {
            if (net.index >= batches_.size())
                batches_.resize(std::max<std::size_t>(std::size_t{net.index} + 1, batches_.size() * 2), unchanged);
            batches_[net.index] = std::min(batches_[net.index], batch);
        }
        std::uint32_t of(le::NetId net) const { return net.index < batches_.size() ? batches_[net.index] : unchanged; }

    private:
        std::vector<std::uint32_t> batches_;
    };

    /// @brief For each batch, what describes a net that changes in it, or one that such a net is a part of:
    /// a net goes on through the pins of blocks. `cells` are the Designs that are library cells though they have a netlist.
    std::expected<std::vector<PhysicalObjects>, std::string> physical_objects(const le::ext::WriteView &view, const NetBatches &changes, std::size_t batches,
                                                                              const std::vector<le::DesignId> &cells);
}
