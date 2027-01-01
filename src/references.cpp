#include "references.hpp"

#include "reference_fields.hpp"

#include <algorithm>
#include <set>
#include <string_view>
#include <type_traits>
#include <utility>

namespace opto
{
    namespace
    {
        // Calls `fn` with each id of a field, whether it has one or many.
        template <class Field, class Fn>
        void each(const Field &field, Fn &&fn)
        {
            if constexpr (requires { field.occurrence; })
                fn(field.id);
            else if constexpr (requires { field.begin(); })
                for (const auto &one : field)
                    each(one, fn);
            else if constexpr (requires { field.has_value(); })
            {
                if (field)
                    each(*field, fn);
            }
            else
                fn(field);
        }

        le::InstanceId cell_of(const le::Root &root, le::PinId id)
        {
            const le::PinData *pin = root.get_pin(id);
            return pin ? pin->instance : le::InstanceId{};
        }
    }

    Named named_by_constraints(const le::Root &root)
    {
        Named named;
        const auto add = [&](auto id)
        {
            if constexpr (std::is_same_v<decltype(id), le::PinId>)
                named.cells.insert(cell_of(root, id));
            else if constexpr (std::is_same_v<decltype(id), le::InstanceId>)
            {
                if (root.get_instance(id))
                    named.cells.insert(id);
            }
            else if (root.get_net(id))
                named.nets.insert(id);
        };
#define OPTO_ADD(Class, name, field) root.for_each_##name##_id([&](le::Class##Id id) { each(root.get_##name(id)->field, add); });
        OPTO_KEEPING_FIELDS(OPTO_ADD)
#undef OPTO_ADD
        return named;
    }

    std::size_t going_constraints(const le::Root &root, const IdSet<le::InstanceId> &cells, const IdSet<le::NetId> &nets)
    {
        bool hit = false;
        const auto look = [&](auto id)
        {
            if constexpr (std::is_same_v<decltype(id), le::PinId>)
                hit = hit || cells.contains(cell_of(root, id));
            else if constexpr (std::is_same_v<decltype(id), le::InstanceId>)
                hit = hit || (root.get_instance(id) && cells.contains(id));
            else
                hit = hit || (root.get_net(id) && nets.contains(id));
        };
        // By class and index, as several fields of one constraint can name what goes.
        std::set<std::pair<std::string_view, std::uint32_t>> going;
#define OPTO_LOOK(Class, name, field)              \
    root.for_each_##name##_id([&](le::Class##Id id) \
                              {                    \
        hit = false;                               \
        each(root.get_##name(id)->field, look);    \
        if (hit)                                   \
            going.emplace(#Class, id.index); });
        OPTO_GOING_FIELDS(OPTO_LOOK)
#undef OPTO_LOOK
        return going.size();
    }
}
