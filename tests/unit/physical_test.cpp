// Placements, routes, global routes, parasitics, routing rules and layout ports.

#include "netlist.hpp"

namespace opto::test
{
    namespace
    {
        // The net from g1 in block m1 to g2 in block m2 has a part in each and one in top.
        const char *const through_blocks = R"(
            module source(input i, output o);
                wire x;
                NAND2_X1 g1 (.A(i), .B(i), .Z(x));
                BUF_X1 u1 (.A(x), .Z(o));
            endmodule
            module sink(input i, output o);
                wire y, w;
                NAND2_X1 g2 (.A(i), .B(i), .Z(y));
                INV_X1 g3 (.A(y), .Z(o));
            endmodule
            module top(input a, output z);
                wire n;
                source m1 (.i(a), .o(n));
                sink m2 (.i(n), .o(z));
            endmodule)";

        struct Placed : Netlist
        {
            le::LayoutId layout;
            le::RcCornerId corner;

            explicit Placed(const std::string &verilog) : Netlist(verilog)
            {
                le::ext::WriteView view = ctx.write("layout");
                const auto made = view.create_layout({.design = view.root().get_schematic(top)->design});
                EXPECT_TRUE(made) << made.error();
                layout = *made;
                const auto rc = view.create_rc_corner({.name = "typical"});
                EXPECT_TRUE(rc) << rc.error();
                corner = *rc;
            }

            // A route, a global route and parasitics of a net; `path` leads to it from top.
            void describe(le::NetId net, const std::string &name, std::vector<le::InstanceId> path = {})
            {
                le::ext::WriteView view = ctx.write("describe");
                const auto route = view.create_route({.layout = layout, .name = name, .net = net});
                EXPECT_TRUE(route) << route.error();
                const auto global = view.create_global_route({.layout = layout, .net = {net, {path}}, .source = "test"});
                EXPECT_TRUE(global) << global.error();
                const auto rc = view.create_net_parasitics({.rc_corner = corner, .net = {net, {path}}, .source = "test", .node_count = 1});
                EXPECT_TRUE(rc) << rc.error();
            }

            void expect_left(std::size_t count) const
            {
                const le::ext::ReadView view = ctx.read();
                EXPECT_EQ(view.root().get_route_size(), count);
                EXPECT_EQ(view.root().get_global_route_size(), count);
                EXPECT_EQ(view.root().get_net_parasitics_size(), count);
            }
        };

        const char *const flat = R"(module top(input a, input b, output z);
            wire x, y, w;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(y));
            NAND2_X1 g2 (.A(y), .B(b), .Z(w));
            NAND2_X1 g3 (.A(w), .B(b), .Z(z));
        endmodule)";
    }

    TEST(Physical, DeletesWhatDescribesChangedNets)
    {
        for (const std::size_t every : {std::size_t(1), std::size_t(1000)})
        {
            Placed n(flat);
            n.describe(n.net("x"), "x");
            n.describe(n.net("y"), "y");
            n.describe(n.net("w"), "w");
            const le::InstanceId u1 = n.cell("u1"), g1 = n.cell("g1");
            {
                le::ext::WriteView view = n.ctx.write("place");
                ASSERT_TRUE(view.create_placement({.layout = n.layout, .name = "u1", .reference_design = view.root().get_instance(u1)->reference_design, .instance = u1}));
                ASSERT_TRUE(view.create_placement({.layout = n.layout, .name = "g1", .reference_design = view.root().get_instance(g1)->reference_design, .instance = g1}));
            }
            SimplifyOptions options = Netlist::untimed();
            options.progress.every = every;
            const SimplifyReport report = n.simplified(options);
            EXPECT_EQ(report.placements, 1u);
            EXPECT_EQ(report.routes, 2u);
            EXPECT_EQ(report.global_routes, 2u);
            EXPECT_EQ(report.parasitics, 2u);
            n.expect_left(1);
            {
                le::ext::WriteView view = n.ctx.write();
                EXPECT_EQ(view.root().get_placement_size(), 1u);
                ASSERT_TRUE(view.undo().value_or(false));
                EXPECT_EQ(view.root().get_placement_size(), 2u);
            }
            n.expect_left(3);
        }
    }

    // The nets are described by their part in top, and change in a block.
    TEST(Physical, FollowsNetsThroughBlocks)
    {
        Placed n(through_blocks);
        n.describe(n.net("n"), "n");
        n.describe(n.net("y", "sink"), "m2/y", {n.cell("m2")});
        n.describe(n.net("x", "source"), "m1/x", {n.cell("m1")});
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u);
        EXPECT_EQ(report.routes, 2u);
        EXPECT_EQ(report.global_routes, 2u);
        EXPECT_EQ(report.parasitics, 2u);
        n.expect_left(1);
    }

    // A loose buffer's input net loses a load, though no net goes.
    TEST(Physical, CountsANetThatLosesALoad)
    {
        Placed n(R"(module top(input a, input b, output z);
            BUF_X1 u1 (.A(a), .Z());
            NAND2_X1 g1 (.A(a), .B(b), .Z(z));
        endmodule)");
        n.describe(n.net("a"), "a");
        n.describe(n.net("b"), "b");
        EXPECT_EQ(n.simplified().routes, 1u);
        n.expect_left(1);
    }

    TEST(Physical, KeepsTheNetOfALayoutsPort)
    {
        Placed n(flat);
        const le::NetId y = n.net("y");
        {
            le::ext::WriteView view = n.ctx.write("port");
            ASSERT_TRUE(view.create_physical_port({.layout = n.layout, .name = "probe", .net = y}));
        }
        EXPECT_EQ(n.simplified().buffers, 1u);
        EXPECT_EQ(n.at("g1", "Z"), "y");
        EXPECT_EQ(n.at("g2", "A"), "y");
    }

    TEST(Physical, KeepsCellsBetweenRoutingRules)
    {
        Placed n(flat);
        const le::NetId x = n.net("x"), y = n.net("y");
        {
            le::ext::WriteView view = n.ctx.write("shields");
            ASSERT_TRUE(view.update_net(y, {.shield_nets = {{"VSS"}}}));
        }
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::routing_rule), 1u);
        {
            le::ext::WriteView view = n.ctx.write("shields");
            ASSERT_TRUE(view.update_net(x, {.shield_nets = {{"VSS"}}}));
        }
        EXPECT_EQ(n.simplified().buffers, 1u);
    }

    TEST(Physical, KeepsCellsOnSupplyNets)
    {
        Placed n(flat);
        const le::NetId y = n.net("y");
        {
            le::ext::WriteView view = n.ctx.write("supply");
            ASSERT_TRUE(view.update_net(y, {.use = le::SignalUse::POWER}));
        }
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::supply), 1u);
    }
}
