#pragma once
// What an instance's cell is, from the libraries: a buffer, an inverter or anything
// else, and what each of its pins does to its net.

#include <le/liberty.hpp>

#include <le/extension.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace opto
{
    struct Cell
    {
        enum class Kind : std::uint8_t
        {
            other,
            buffer,
            inverter,
        };
        Kind kind = Kind::other;
        /// @brief A buffer or inverter that has to stay: dont_touch, or one that does more.
        bool special = false;
        /// @brief Of a buffer or inverter: its pins, as indices into library->pins.
        int input = -1;
        int output = -1;
        double area = 0;
        /// @brief Null without one in any library.
        const le::liberty::CompiledCell *library = nullptr;
        /// @brief The Schematic below an instance that isn't a library cell.
        le::SchematicId block;

        bool repeater() const { return kind != Kind::other; }
    };

    /// @brief What a pin does to its net.
    enum class PinRole : std::uint8_t
    {
        load,
        driver,
        tristate, ///< a driver that can be off
        both,     ///< bidirectional
        unknown,
        supply,   ///< a power or ground pin, which isn't logic
    };

    class Cells
    {
    public:
        Cells(const le::Root &root, std::shared_ptr<const le::liberty::CompiledLibraries> libraries) : root_(root), libraries_(std::move(libraries)) {}

        /// @brief An instance's cell. An error if two libraries have it with different functions.
        std::expected<const Cell *, std::string> of(const le::InstanceData &instance);
        /// @brief Whether a library has a cell of this name.
        bool in_library(std::string_view name) const;
        PinRole role(const Cell &cell, const le::InstanceData &instance, const le::PinData &pin) const;

    private:
        std::expected<Cell, std::string> classify(const std::string &name, le::DesignId design) const;

        const le::Root &root_;
        std::shared_ptr<const le::liberty::CompiledLibraries> libraries_;
        std::unordered_map<le::DesignId, Cell> by_design_;
        std::unordered_map<std::string, Cell> by_name_; // instances without a Design
    };
}
