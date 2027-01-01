#pragma once
// What the timing constraints and the power intent name.

#include <le/extension.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace opto
{
    /// @brief A set of ids of one class. Looking in it costs an array access.
    template <class Id>
    class IdSet
    {
    public:
        void insert(Id id)
        {
            if (!id.valid())
                return;
            if (id.index >= has_.size())
                has_.resize(std::max<std::size_t>(std::size_t{id.index} + 1, has_.size() * 2), 0);
            count_ += !has_[id.index];
            has_[id.index] = 1;
        }
        bool contains(Id id) const { return id.valid() && id.index < has_.size() && has_[id.index]; }
        std::size_t size() const { return count_; }

    private:
        std::vector<std::uint8_t> has_;
        std::size_t count_ = 0;
    };

    /// @brief What would mean something else if it went.
    struct Named
    {
        IdSet<le::InstanceId> cells; ///< themselves or a pin of theirs
        IdSet<le::NetId> nets;
    };
    Named named_by_constraints(const le::Root &root);

    /// @brief How many constraints name one of `cells`, a pin of one or one of `nets`, and go with them.
    std::size_t going_constraints(const le::Root &root, const IdSet<le::InstanceId> &cells, const IdSet<le::NetId> &nets);
}
