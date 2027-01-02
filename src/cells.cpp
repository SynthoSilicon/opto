#include "cells.hpp"

#include <algorithm>
#include <format>
#include <optional>

namespace opto
{
    namespace
    {
        // A cell as one library has it.
        Cell of_library(const le::Root &root, const le::liberty::CompiledCell &cell)
        {
            Cell out{.area = cell.area, .library = &cell};
            if (cell.register_class != le::LibertyRegisterClass::NONE || cell.is_clock_gate)
                return out;
            int input = -1, output = -1;
            for (std::size_t i = 0; i < cell.pins.size(); ++i)
            {
                int &one = cell.pins[i].direction == le::LibertyPinDirection::INPUT ? input : output;
                if ((&one == &output && cell.pins[i].direction != le::LibertyPinDirection::OUTPUT) || one >= 0)
                    return out;
                one = int(i);
            }
            if (input < 0 || output < 0)
                return out;
            const le::liberty::CompiledPin &z = cell.pins[std::size_t(output)];
            if (!z.function || z.three_state || z.function->variables() != std::vector<std::string>{cell.pins[std::size_t(input)].name})
                return out;
            const bool low = z.function->evaluate(0), high = z.function->evaluate(1);
            if (low == high)
                return out;
            out.kind = high ? Cell::Kind::buffer : Cell::Kind::inverter;
            out.input = input;
            out.output = output;
            const le::LibertyCellData *data = root.get_liberty_cell(cell.id);
            out.special = !data || data->dont_touch || data->is_pad || data->is_macro || cell.is_level_shifter || cell.is_isolation_cell || cell.is_clock_isolation_cell ||
                          cell.always_on || cell.is_retention_cell || cell.switch_cell_type != le::LibertySwitchCellType::NONE;
            return out;
        }

        PinRole role_of(le::SignalDirection direction)
        {
            switch (direction)
            {
            case le::SignalDirection::INPUT:
                return PinRole::load;
            case le::SignalDirection::OUTPUT:
                return PinRole::driver;
            case le::SignalDirection::OUTPUT_TRISTATE:
                return PinRole::tristate;
            case le::SignalDirection::INOUT:
            case le::SignalDirection::FEEDTHRU:
                return PinRole::both;
            case le::SignalDirection::NONE:
                break;
            }
            return PinRole::unknown;
        }

        bool supply(std::optional<le::SignalUse> use) { return use == le::SignalUse::POWER || use == le::SignalUse::GROUND; }
    }

    std::expected<Cell, std::string> Cells::classify(const std::string &name, le::DesignId design) const
    {
        std::optional<Cell> found;
        for (const auto &library : libraries_->libraries())
            if (const le::liberty::CompiledCell *cell = library->cell(name))
            {
                const Cell other = of_library(root_, *cell);
                if (!found)
                    found = other;
                else if (found->kind != other.kind)
                    return std::unexpected(std::format("the loaded libraries don't agree on what cell {} does", name));
                else
                    found->special = found->special || other.special;
            }
        if (found)
            return *found;
        Cell out;
        if (const le::SchematicId schematic = root_.get_design_schematic(design); root_.get_schematic(schematic) && !root_.get_schematic_instances(schematic).empty())
            out.block = schematic;
        return out;
    }

    std::expected<const Cell *, std::string> Cells::of(const le::InstanceData &instance)
    {
        // A resize changes the reference, not always the name it was read with.
        if (const le::DesignData *design = root_.get_design(instance.reference_design))
        {
            if (const auto known = by_design_.find(instance.reference_design); known != by_design_.end())
                return &known->second;
            auto cell = classify(design->name, instance.reference_design);
            if (!cell)
                return std::unexpected(std::move(cell.error()));
            return &by_design_.emplace(instance.reference_design, *cell).first->second;
        }
        const std::string &name = instance.reference_name ? *instance.reference_name : std::string();
        if (const auto known = by_name_.find(name); known != by_name_.end())
            return &known->second;
        auto cell = classify(name, {});
        if (!cell)
            return std::unexpected(std::move(cell.error()));
        return &by_name_.emplace(name, *cell).first->second;
    }

    bool Cells::in_library(std::string_view name) const
    {
        return std::ranges::any_of(libraries_->libraries(), [&](const auto &library) { return library->cell(name) != nullptr; });
    }

    PinRole Cells::role(const Cell &cell, const le::InstanceData &instance, const le::PinData &pin) const
    {
        if (cell.library)
        {
            // Cells have few pins: looking along them beats hashing the name.
            for (const le::liberty::CompiledPin &p : cell.library->pins)
                if (p.name == pin.name)
                    switch (p.direction)
                    {
                    case le::LibertyPinDirection::INPUT:
                        return PinRole::load;
                    case le::LibertyPinDirection::OUTPUT:
                        return p.three_state ? PinRole::tristate : PinRole::driver;
                    case le::LibertyPinDirection::INOUT:
                        return PinRole::both;
                    case le::LibertyPinDirection::INTERNAL:
                        return PinRole::unknown;
                    }
            for (const le::liberty::CompiledPgPin &p : cell.library->pg_pins)
                if (p.name == pin.name)
                    return PinRole::supply;
        }
        const le::DesignId design = instance.reference_design;
        const le::AbstractId abstract = root_.get_design_abstract(design);
        const le::TerminalData *terminal = abstract.valid() ? root_.get_terminal(root_.get_terminal_by_name(abstract, pin.name)) : nullptr;
        if (terminal && supply(terminal->use))
            return PinRole::supply;
        if (cell.library)
            return PinRole::unknown; // the library doesn't have the pin
        const le::SchematicId schematic = root_.get_design_schematic(design);
        const le::PortData *port = schematic.valid() ? root_.get_port(root_.get_port_by_name(schematic, pin.name)) : nullptr;
        if (port && supply(port->use))
            return PinRole::supply;
        // As le::FlatConnectivity has it: the pin's own direction first.
        if (pin.direction)
            return role_of(*pin.direction);
        if (terminal)
            return role_of(terminal->direction);
        return port ? role_of(port->direction) : PinRole::unknown;
    }
}
