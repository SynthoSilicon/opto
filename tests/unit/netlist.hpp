#pragma once
// A session with the liberty extension's synthetic library and one design read
// from Verilog text, and what the tests ask of it.

#include "opto/simplify.hpp"

#include <liberty/session.hpp>
#include <liberty/store.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

namespace opto::test
{
    inline const std::filesystem::path liberty_data = LIBERTY_TEST_DATA_DIR;

    // A path that no other test, or run of it, uses.
    inline std::string scratch(const std::string &name)
    {
        return (std::filesystem::temp_directory_path() / std::format("opto_{}_{}", getpid(), name)).string();
    }

    // Everything about the netlist, as text: each cell with its pins' nets, and each net.
    inline std::string dump(const le::ext::ExtensionContext &ctx)
    {
        const le::ext::ReadView view = ctx.read();
        const le::Root &root = view.root();
        std::set<std::string> lines;
        root.for_each_schematic_id([&](le::SchematicId s) {
            const std::string module = root.get_design(root.get_schematic(s)->design)->name;
            for (const le::InstanceId id : root.get_schematic_instances(s))
            {
                std::set<std::string> pins;
                for (const le::PinId p : root.get_instance_pins(id))
                {
                    const le::NetData *net = root.get_net(root.get_pin(p)->net);
                    pins.insert(std::format(" {}={}", root.get_pin(p)->name, net ? net->name : "-"));
                }
                std::string line = std::format("{}/{}", module, root.get_instance(id)->name);
                for (const std::string &one : pins)
                    line += one;
                lines.insert(line);
            }
            for (const le::NetId id : root.get_schematic_nets(s))
            {
                const le::NetData *joined = root.get_net(root.get_net(id)->joined_to);
                lines.insert(std::format("{} net {} {}", module, root.get_net(id)->name, joined ? joined->name : ""));
            }
        });
        std::string out;
        for (const std::string &line : lines)
            out += line + "\n";
        return out;
    }

    struct Netlist
    {
        le::Session session;
        le::ext::ExtensionContext ctx{nullptr, "opto"};
        le::SchematicId top;

        // `verilog` has module top, and modules above or below it.
        explicit Netlist(const std::string &verilog, const std::string &library = "sta_tt_0p9v_nldm.lib", bool with_library = true)
        {
            le::ext::register_all();
            ctx = le::ext::ExtensionContext(session.handle(), "opto");
            const std::string file = scratch("design.v");
            std::ofstream(file) << verilog;
            {
                le::ext::WriteView view = ctx.write("setup");
                if (with_library)
                {
                    const std::vector<std::string> paths{(liberty_data / library).string()};
                    auto loaded = liberty::load_libraries(view, liberty::build_files(paths), paths);
                    EXPECT_TRUE(loaded) << (loaded ? "" : loaded.error().front().text);
                }
                const std::vector<std::string> files{(liberty_data / "cells.v").string(), file};
                auto read = view.read_verilog(files, true, "work");
                EXPECT_TRUE(read) << read.error();
                (void)view.link_unresolved_instances();
                top = schematic(view.root(), "top");
                EXPECT_TRUE(view.set_current_schematic(top));
            }
            std::filesystem::remove(file);
        }

        static le::SchematicId schematic(const le::Root &root, const std::string &module)
        {
            return root.get_design_schematic(root.get_design_by_name(root.get_library_by_name("work"), module));
        }

        static SimplifyOptions untimed()
        {
            SimplifyOptions options;
            options.progress.timing = false;
            return options;
        }
        std::expected<SimplifyReport, std::string> run(const SimplifyOptions &options = untimed()) { return simplify(ctx, options); }

        // The report of a run that has to work.
        SimplifyReport simplified(const SimplifyOptions &options = untimed())
        {
            auto report = run(options);
            EXPECT_TRUE(report) << report.error();
            return report ? *report : SimplifyReport{};
        }

        le::InstanceId cell(const std::string &name, const std::string &module = "top") const
        {
            const le::ext::ReadView view = ctx.read();
            return view.root().get_instance_by_name(schematic(view.root(), module), name);
        }
        le::NetId net(const std::string &name, const std::string &module = "top") const
        {
            const le::ext::ReadView view = ctx.read();
            return view.root().get_net_by_name(schematic(view.root(), module), name);
        }
        le::PinId pin(const std::string &of, const std::string &name, const std::string &module = "top") const
        {
            const le::InstanceId instance = cell(of, module);
            return ctx.read().root().get_pin_by_name(instance, name);
        }

        void mark(const std::string &of, const le::InstanceChanges &marks, const std::string &module = "top")
        {
            const le::InstanceId instance = cell(of, module);
            le::ext::WriteView view = ctx.write("mark");
            EXPECT_TRUE(view.update_instance(instance, marks));
        }

        // The cells of a module, by name.
        std::set<std::string> cells(const std::string &module = "top") const
        {
            const le::ext::ReadView view = ctx.read();
            std::set<std::string> out;
            for (const le::InstanceId id : view.root().get_schematic_instances(schematic(view.root(), module)))
                out.insert(view.root().get_instance(id)->name);
            return out;
        }
        std::set<std::string> nets(const std::string &module = "top") const
        {
            const le::ext::ReadView view = ctx.read();
            std::set<std::string> out;
            for (const le::NetId id : view.root().get_schematic_nets(schematic(view.root(), module)))
                out.insert(view.root().get_net(id)->name);
            return out;
        }

        // The net a pin is on, "" for none.
        std::string at(const std::string &of, const std::string &name, const std::string &module = "top") const
        {
            const le::PinId id = pin(of, name, module);
            const le::ext::ReadView view = ctx.read();
            const le::PinData *data = view.root().get_pin(id);
            const le::NetData *net = data ? view.root().get_net(data->net) : nullptr;
            return net ? net->name : "";
        }

        std::string dump() const { return test::dump(ctx); }

        static std::size_t kept(const SimplifyReport &report, Kept why) { return report.kept[std::size_t(why)]; }
        static std::size_t all_kept(const SimplifyReport &report)
        {
            std::size_t sum = 0;
            for (const std::size_t n : report.kept)
                sum += n;
            return sum;
        }
    };

    using Names = std::set<std::string>;
}
