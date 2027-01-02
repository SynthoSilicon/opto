// What opto_simplify takes out, what it keeps, and the nets that are left.

#include "netlist.hpp"

#include <array>
#include <iterator>

namespace opto::test
{
    TEST(Simplify, RemovesABuffer)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x, y;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(y));
            NAND2_X1 g2 (.A(y), .B(b), .Z(z));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u);
        EXPECT_EQ(report.inverters, 0u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2"}));
        EXPECT_EQ(n.at("g2", "A"), "x");
        EXPECT_EQ(n.nets(), (Names{"a", "b", "x", "z"}));
        ASSERT_EQ(report.rows.size(), 2u);
        EXPECT_EQ(report.rows[0].cells, 3u);
        EXPECT_EQ(report.rows[1].cells, 2u);
        EXPECT_EQ(report.rows[1].changes, 1u);
        EXPECT_GT(report.rows[0].area, report.rows[1].area);
        EXPECT_FALSE(report.rows[1].timing);
    }

    TEST(Simplify, RemovesATreeOfBuffers)
    {
        Netlist n(R"(module top(input a, input b, output z1, output z2, output z3);
            wire x, y1, y2, y3, w;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(y1));
            BUF_X2 u2 (.A(y1), .Z(y2));
            CKBUF_X1 u3 (.A(y1), .Z(y3));
            INV_X1 i1 (.A(y2), .Z(z1));
            INV_X1 i2 (.A(y3), .Z(z2));
            INV_X1 i3 (.A(x), .Z(z3));
        endmodule)");
        EXPECT_EQ(n.simplified().buffers, 3u);
        EXPECT_EQ(n.cells(), (Names{"g1", "i1", "i2", "i3"}));
        EXPECT_EQ(n.at("i1", "A"), "x");
        EXPECT_EQ(n.at("i2", "A"), "x");
    }

    TEST(Simplify, RemovesAPairOfInverters)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x, y, w;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            INV_X1 i1 (.A(x), .Z(y));
            INV_X1 i2 (.A(y), .Z(w));
            NAND2_X1 g2 (.A(w), .B(b), .Z(z));
        endmodule)");
        EXPECT_EQ(n.simplified().inverters, 2u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2"}));
        EXPECT_EQ(n.at("g2", "A"), "x");
        EXPECT_EQ(n.nets(), (Names{"a", "b", "x", "z"}));
    }

    // Of i1 to i5 in a row, with a buffer between, only one inversion is left.
    TEST(Simplify, LeavesOneOfAnOddChain)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x, n1, n2, n3, n4, n5, n6;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            INV_X1 i1 (.A(x), .Z(n1));
            INV_X1 i2 (.A(n1), .Z(n2));
            BUF_X1 u1 (.A(n2), .Z(n3));
            INV_X1 i3 (.A(n3), .Z(n4));
            INV_X1 i4 (.A(n4), .Z(n5));
            INV_X1 i5 (.A(n5), .Z(n6));
            NAND2_X1 g2 (.A(n6), .B(b), .Z(z));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u);
        EXPECT_EQ(report.inverters, 4u);
        EXPECT_EQ(n.cells().size(), 3u);
        EXPECT_EQ(Netlist::all_kept(report), 0u); // one alone is no pair
    }

    // i1 still drives g3, so it stays when i2 goes.
    TEST(Simplify, KeepsAnInverterThatIsStillRead)
    {
        Netlist n(R"(module top(input a, input b, output z, output w);
            wire x, y, v;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            INV_X1 i1 (.A(x), .Z(y));
            INV_X1 i2 (.A(y), .Z(v));
            NAND2_X1 g2 (.A(v), .B(b), .Z(z));
            NAND2_X1 g3 (.A(y), .B(b), .Z(w));
        endmodule)");
        EXPECT_EQ(n.simplified().inverters, 1u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2", "g3", "i1"}));
        EXPECT_EQ(n.at("g2", "A"), "x");
        EXPECT_EQ(n.at("g3", "A"), "y");
    }

    TEST(Simplify, KeepsTheNetOfAPort)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x, y;
            BUF_X1 u1 (.A(a), .Z(x));
            NAND2_X1 g1 (.A(x), .B(b), .Z(y));
            BUF_X1 u2 (.A(y), .Z(z));
        endmodule)");
        EXPECT_EQ(n.simplified().buffers, 2u);
        EXPECT_EQ(n.at("g1", "A"), "a");
        EXPECT_EQ(n.at("g1", "Z"), "z");
        EXPECT_EQ(n.nets(), (Names{"a", "b", "z"}));
    }

    const char *const two_outputs = R"(module top(input a, input b, output z1, output z2, output z3);
            wire x;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(z1));
            BUF_X1 u2 (.A(x), .Z(z2));
            BUF_X1 u3 (.A(a), .Z(z3));
        endmodule)";

    TEST(Simplify, KeepsACellBetweenPorts)
    {
        Netlist n(two_outputs);
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u);
        EXPECT_EQ(Netlist::kept(report, Kept::ports), 2u);
        EXPECT_EQ(n.cells(), (Names{"g1", "u2", "u3"}));
        EXPECT_EQ(n.at("g1", "Z"), "z1");
        EXPECT_EQ(n.at("u2", "A"), "z1");
    }

    TEST(Simplify, JoinsPortsWhenAsked)
    {
        Netlist n(two_outputs);
        SimplifyOptions options = Netlist::untimed();
        options.join_ports = true;
        const SimplifyReport report = n.simplified(options);
        EXPECT_EQ(report.buffers, 3u);
        EXPECT_EQ(Netlist::all_kept(report), 0u);
        EXPECT_EQ(n.cells(), (Names{"g1"}));
        const le::NetId z1 = n.net("z1"), z2 = n.net("z2"), z3 = n.net("z3"), a = n.net("a");
        const le::ext::ReadView view = n.ctx.read();
        EXPECT_EQ(view.root().get_net(z2)->joined_to, z1);
        EXPECT_EQ(view.root().get_net(z3)->joined_to, a);
    }

    // u1 stays, and what it drives is a start of its own: u3 and u4 go, u2 stays for its port.
    TEST(Simplify, GoesOnBehindACellThatStays)
    {
        Netlist n(R"(module top(input a, input b, output z1, output z2, output w);
            wire x, y;
            BUF_X1 u1 (.A(a), .Z(z1));
            BUF_X1 u2 (.A(z1), .Z(z2));
            BUF_X1 u3 (.A(z1), .Z(x));
            BUF_X1 u4 (.A(x), .Z(y));
            NAND2_X1 g1 (.A(y), .B(b), .Z(w));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 2u);
        EXPECT_EQ(Netlist::kept(report, Kept::ports), 2u);
        EXPECT_EQ(n.at("g1", "A"), "z1");
    }

    // An inverter that drives a port can't pair away, nor can what would join that port to another.
    TEST(Simplify, KeepsInvertersBetweenPorts)
    {
        Netlist n(R"(module top(input a, output z);
            wire x;
            INV_X1 i1 (.A(a), .Z(x));
            INV_X1 i2 (.A(x), .Z(z));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.inverters, 0u);
        EXPECT_EQ(Netlist::kept(report, Kept::ports), 1u);
        EXPECT_EQ(n.cells(), (Names{"i1", "i2"}));
    }

    TEST(Simplify, ReadsAConstant)
    {
        Netlist n(R"(module top(input b, output z, output w);
            wire zero, x;
            assign zero = 1'b0;
            BUF_X1 u1 (.A(zero), .Z(x));
            NAND2_X1 g1 (.A(x), .B(b), .Z(z));
            BUF_X1 u2 (.A(zero), .Z(w));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u);
        EXPECT_EQ(Netlist::kept(report, Kept::ports), 1u);
        EXPECT_EQ(n.at("g1", "A"), "zero");
    }

    TEST(Simplify, KeepsWhatHasNoInputNet)
    {
        Netlist n(R"(module top(input b, output z, output w);
            wire x, y;
            BUF_X1 u1 (.A(1'b1), .Z(x));
            BUF_X1 u2 (.Z(y));
            NAND2_X1 g1 (.A(x), .B(b), .Z(z));
            NAND2_X1 g2 (.A(y), .B(b), .Z(w));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 0u);
        EXPECT_EQ(Netlist::kept(report, Kept::unconnected), 2u);
    }

    // u2 and u3 drive nothing. They read a net that goes, so they go in the same step as it.
    TEST(Simplify, RemovesBuffersThatDriveNothing)
    {
        const std::string text = R"(module top(input a, input b, output z);
            wire x, y, unread;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(y));
            BUF_X1 u2 (.A(y), .Z());
            BUF_X1 u3 (.A(y), .Z(unread));
            BUF_X1 u4 ();
            NAND2_X1 g2 (.A(y), .B(b), .Z(z));
        endmodule)";
        for (const std::size_t every : {std::size_t(1), std::size_t(1000)})
        {
            Netlist n(text);
            SimplifyOptions options = Netlist::untimed();
            options.progress.every = every;
            EXPECT_EQ(n.simplified(options).buffers, 4u);
            EXPECT_EQ(n.cells(), (Names{"g1", "g2"}));
            EXPECT_EQ(n.nets(), (Names{"a", "b", "x", "z"}));
        }
    }

    TEST(Simplify, KeepsCellsBesideTristateDrivers)
    {
        Netlist n(R"(module top(input a, input b, input e, output z, output w);
            wire bus, x, y;
            TBUF_X1 t1 (.A(a), .EN(e), .Z(bus));
            BUF_X1 u1 (.A(bus), .Z(x));
            NAND2_X1 g1 (.A(x), .B(b), .Z(z));
            BUF_X1 u2 (.A(a), .Z(y));
            BUF_X1 u3 (.A(b), .Z(y));
            NAND2_X1 g2 (.A(y), .B(b), .Z(w));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 0u);
        EXPECT_EQ(Netlist::kept(report, Kept::drivers), 3u);
        EXPECT_EQ(n.cells().size(), 6u);
    }

    TEST(Simplify, KeepsCellsBesideAnInoutPort)
    {
        Netlist n(R"(module top(inout p, input b, output z);
            wire x;
            BUF_X1 u1 (.A(p), .Z(x));
            NAND2_X1 g1 (.A(x), .B(b), .Z(z));
        endmodule)");
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::unknown), 1u);
    }

    TEST(Simplify, KeepsLoops)
    {
        Netlist n(R"(module top(input b, output z, output w);
            wire r1, r2, s1, s2, t;
            INV_X1 i1 (.A(r1), .Z(r2));
            BUF_X1 u1 (.A(r2), .Z(r1));
            BUF_X1 u2 (.A(r1), .Z(t));
            BUF_X1 u5 (.A(r1), .Z());
            NAND2_X1 g1 (.A(t), .B(b), .Z(z));
            BUF_X1 u3 (.A(s1), .Z(s2));
            BUF_X1 u4 (.A(s2), .Z(s1));
            NAND2_X1 g2 (.A(s1), .B(b), .Z(w));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u); // u5
        EXPECT_EQ(Netlist::kept(report, Kept::loop), 4u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2", "i1", "u1", "u2", "u3", "u4"}));
    }

    TEST(Simplify, KeepsCellsThatDoMore)
    {
        Netlist n(R"(module top(input a, input b, output z, output w);
            wire x, y;
            LSLH_X1 l1 (.A(a), .Z(x));
            NAND2_X1 g1 (.A(x), .B(b), .Z(z));
            AOBUF_X1 k1 (.A(a), .Z(y));
            NAND2_X1 g2 (.A(y), .B(b), .Z(w));
        endmodule)");
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 0u);
        EXPECT_EQ(Netlist::kept(report, Kept::special), 2u);
    }

    TEST(Simplify, KeepsDontTouchCells)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x;
            BUF_X1 u1 (.A(a), .Z(x));
            NAND2_X1 g1 (.A(x), .B(b), .Z(z));
        endmodule)");
        {
            le::ext::WriteView view = n.ctx.write("dont_touch");
            std::vector<le::LibertyCellId> buffers;
            view.root().for_each_liberty_cell_id([&](le::LibertyCellId id) {
                if (view.root().get_liberty_cell(id)->name == "BUF_X1")
                    buffers.push_back(id);
            });
            ASSERT_EQ(buffers.size(), 1u);
            ASSERT_TRUE(view.update_liberty_cell(buffers.front(), {.dont_touch = true}));
        }
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::special), 1u);
        EXPECT_EQ(n.cells(), (Names{"g1", "u1"}));
    }

    const char *const blocks = R"(
        module leaf(input i, input j, output o);
            wire x, y;
            BUF_X1 u1 (.A(i), .Z(x));
            BUF_X1 u2 (.A(x), .Z(y));
            NAND2_X1 g1 (.A(y), .B(j), .Z(o));
        endmodule
        module middle(input i, input j, output o);
            wire x;
            leaf l1 (.i(i), .j(j), .o(x));
            leaf l2 (.i(x), .j(j), .o(o));
        endmodule
        module top(input a, input b, output z);
            wire x, y;
            middle m1 (.i(a), .j(b), .o(x));
            BUF_X1 u1 (.A(x), .Z(y));
            middle m2 (.i(y), .j(b), .o(z));
        endmodule)";

    double buffer_area(const Netlist &n)
    {
        const le::ext::ReadView view = n.ctx.read();
        double area = 0;
        view.root().for_each_liberty_cell_id([&](le::LibertyCellId id) {
            if (view.root().get_liberty_cell(id)->name == "BUF_X1")
                area = view.root().get_liberty_cell(id)->area;
        });
        return area;
    }

    TEST(Simplify, CountsEachPlaceOfABlock)
    {
        Netlist n(blocks);
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 9u);
        EXPECT_EQ(report.rows.front().cells, 13u);
        EXPECT_EQ(report.rows.back().cells, 4u);
EXPECT_NEAR(report.rows.front().area - report.rows.back().area, 9 * buffer_area(n), 1e-9);
        EXPECT_EQ(n.cells("leaf"), (Names{"g1"}));
        EXPECT_EQ(n.cells(), (Names{"m1", "m2"}));
        EXPECT_EQ(n.at("m2", "i"), "x");
    }

    TEST(Simplify, KeepsWhatItIsAskedTo)
    {
        Netlist n(blocks);
        SimplifyOptions options = Netlist::untimed();
        options.keep = {n.cell("u1"), n.cell("m2")};
        const SimplifyReport report = n.simplified(options);
        EXPECT_EQ(report.buffers, 0u); // a block below m2 is also below m1
        EXPECT_EQ(Netlist::kept(report, Kept::asked), 3u);

        options.keep = {n.cell("u2", "leaf")};
        EXPECT_EQ(n.simplified(options).buffers, 5u);
        EXPECT_EQ(n.cells("leaf"), (Names{"g1", "u2"}));
        EXPECT_EQ(n.at("u2", "A", "leaf"), "i");
    }

    TEST(Simplify, KeepsMarkedCells)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x, x1, x2, x3, i1, i2;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(x1));
            BUF_X1 u2 (.A(x1), .Z(x2));
            BUF_X1 u3 (.A(x2), .Z(x3));
            INV_X1 v1 (.A(x3), .Z(i1));
            INV_X1 v2 (.A(i1), .Z(i2));
            NAND2_X1 g2 (.A(i2), .B(b), .Z(z));
        endmodule)");
        n.mark("u2", {.dont_touch = true});
        n.mark("v1", {.size_only = true});
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 2u);
        EXPECT_EQ(report.inverters, 0u);
        EXPECT_EQ(Netlist::kept(report, Kept::marked), 2u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2", "u2", "v1", "v2"}));
        EXPECT_EQ(n.at("u2", "A"), "x");
        EXPECT_EQ(n.at("v1", "A"), "x2");

        n.mark("u2", {.dont_touch = false});
        EXPECT_EQ(n.simplified().buffers, 1u);
        n.mark("v1", {.size_only = false});
        EXPECT_EQ(n.simplified().inverters, 2u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2"}));
    }

    // Blocks are one netlist in every place, so a mark on one place covers the others.
    TEST(Simplify, KeepsWhatIsInsideAMarkedBlock)
    {
        Netlist n(blocks);
        n.mark("m2", {.dont_touch = true});
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 1u); // u1, which is in top
        EXPECT_EQ(Netlist::kept(report, Kept::marked), 2u);
        EXPECT_EQ(n.cells("leaf"), (Names{"g1", "u1", "u2"}));
        {
            le::ext::WriteView view = n.ctx.write("current");
            ASSERT_TRUE(view.set_current_schematic(Netlist::schematic(view.root(), "middle")));
        }
        EXPECT_EQ(n.simplified().buffers, 0u); // the mark is above the current schematic

        n.mark("m2", {.dont_touch = false, .size_only = true});
        EXPECT_EQ(n.simplified().buffers, 4u); // size_only says nothing of what is inside
    }

    // What is above the current schematic stays as it is.
    TEST(Simplify, StartsAtTheCurrentSchematic)
    {
        Netlist n(blocks);
        {
            le::ext::WriteView view = n.ctx.write("current");
            ASSERT_TRUE(view.set_current_schematic(Netlist::schematic(view.root(), "middle")));
        }
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 4u);
        EXPECT_EQ(n.cells(), (Names{"m1", "m2", "u1"}));
    }

    TEST(Simplify, KeepsABlockFromBecomingEmpty)
    {
        Netlist n(R"(
            module pass(input i, output o);
                BUF_X1 u1 (.A(i), .Z(o));
            endmodule
            module top(input a, input b, output z);
                wire x;
                pass p (.i(a), .o(x));
                NAND2_X1 g1 (.A(x), .B(b), .Z(z));
            endmodule)");
        SimplifyOptions options = Netlist::untimed();
        options.join_ports = true;
        const SimplifyReport report = n.simplified(options);
        EXPECT_EQ(report.buffers, 0u);
        EXPECT_EQ(Netlist::kept(report, Kept::block), 1u);
        EXPECT_EQ(n.cells("pass"), (Names{"u1"}));
    }

    TEST(Simplify, GoesThroughBusesAndJoinedNets)
    {
        Netlist n(R"(module top(input [1:0] a, input b, output [1:0] z);
            wire [1:0] x, y;
            wire other;
            BUF_X1 u0 (.A(a[0]), .Z(x[0]));
            BUF_X1 u1 (.A(a[1]), .Z(x[1]));
            assign other = x[1];
            NAND2_X1 g0 (.A(x[0]), .B(b), .Z(y[0]));
            NAND2_X1 g1 (.A(other), .B(b), .Z(y[1]));
            BUF_X1 u2 (.A(y[0]), .Z(z[0]));
            BUF_X1 u3 (.A(y[1]), .Z(z[1]));
        endmodule)");
        EXPECT_EQ(n.simplified().buffers, 4u);
        EXPECT_EQ(n.at("g0", "A"), "a[0]");
        EXPECT_EQ(n.at("g1", "A"), "a[1]");
        EXPECT_EQ(n.at("g1", "Z"), "z[1]");
    }

    TEST(Simplify, MakesRowsInBetween)
    {
        std::string text = "module top(input a, input b, output z);\n";
        for (int i = 0; i < 10; ++i)
            text += std::format("wire x{0}, y{0}; BUF_X1 u{0} (.A(x{0}), .Z(y{0})); NAND2_X1 g{0} (.A({1}), .B(b), .Z(x{0}));\n", i, i == 0 ? "a" : std::format("y{}", i - 1));
        text += "NAND2_X1 last (.A(y9), .B(b), .Z(z));\nendmodule";
        Netlist n(text);
        SimplifyOptions options = Netlist::untimed();
        options.progress.every = 4;
        std::vector<std::size_t> heard;
        const auto report = simplify(n.ctx, options, [&](const Progress &row) {
            heard.push_back(row.changes);
            EXPECT_EQ(n.cells().size(), row.cells); // as it is then, and no view is open
        });
        ASSERT_TRUE(report) << report.error();
        EXPECT_EQ(heard, (std::vector<std::size_t>{0, 4, 8, 10}));
    }

    TEST(Simplify, HasNothingToDoTheSecondTime)
    {
        Netlist n(blocks);
        n.simplified();
        const std::string before = n.dump();
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers + report.inverters, 0u);
        EXPECT_EQ(report.rows.size(), 1u);
        EXPECT_EQ(n.dump(), before);
    }

    TEST(Simplify, IsOneUndoStep)
    {
        Netlist n(blocks);
        const std::string before = n.dump();
        SimplifyOptions options = Netlist::untimed();
        options.progress.every = 1;
        n.simplified(options);
        const std::string after = n.dump();
        EXPECT_NE(before, after);
        {
            le::ext::WriteView view = n.ctx.write();
            ASSERT_TRUE(view.undo().value_or(false));
        }
        EXPECT_EQ(n.dump(), before);
        {
            le::ext::WriteView view = n.ctx.write();
            ASSERT_TRUE(view.redo().value_or(false));
        }
        EXPECT_EQ(n.dump(), after);
    }

    // What listeners, such as sta's, hear of the edits.
    struct Heard
    {
        bool listening = false;
        bool everything = false;
        std::size_t changes = 0;
    } heard;
    void hear(le::ext::ExtensionContext &, const le::ext::MutationEvent &event)
    {
        if (!heard.listening)
            return;
        heard.everything = heard.everything || event.everything;
        heard.changes += event.changes.size();
    }

    // One net's buffers go together, and are more changes than the change log holds: each is heard of all the same.
    TEST(Simplify, TellsListenersOfEachChange)
    {
        constexpr int buffers = 20000;
        std::string text = "module top(input a, input b, output z);\nwire x; NAND2_X1 g (.A(a), .B(b), .Z(x));\n";
        for (int i = 0; i < buffers; ++i)
            text += std::format("wire y{0}, o{0}; BUF_X1 u{0} (.A(x), .Z(y{0})); NAND2_X1 g{0} (.A(y{0}), .B(b), .Z(o{0}));\n", i);
        Netlist n(text + "NAND2_X1 last (.A(x), .B(b), .Z(z));\nendmodule\n");
        const std::string before = n.dump();
        const auto libraries = n.ctx.read().liberty_libraries();
        le::ext::registry().add_mutation_listener(&hear);
        heard = {.listening = true};
        const SimplifyReport report = n.simplified();
        (void)n.ctx.read(); // what is still to be told is told now
        heard.listening = false;
        EXPECT_EQ(report.buffers, std::size_t(buffers));
        EXPECT_FALSE(heard.everything);
        EXPECT_GT(heard.changes, le::ChangeLog::kCapacity);
        EXPECT_EQ(n.ctx.read().liberty_libraries(), libraries); // not compiled again
        EXPECT_EQ(n.at("g7", "A"), "x");
        n.ctx.write().undo();
        EXPECT_EQ(n.dump(), before);
    }

    TEST(Simplify, IsTheSameSavedAndRead)
    {
        Netlist n(blocks);
        n.simplified();
        const std::string file = scratch("saved.led");
        {
            le::ext::WriteView view = n.ctx.write();
            const auto saved = view.write_db(file);
            ASSERT_TRUE(saved) << saved.error();
        }
        le::Session other;
        const le::ext::ExtensionContext saved(other.handle(), "opto");
        {
            le::ext::WriteView view = le::ext::ExtensionContext(saved).write();
            const auto read = view.read_db(file);
            ASSERT_TRUE(read) << read.error();
        }
        std::filesystem::remove(file);
        EXPECT_EQ(dump(saved), n.dump());
    }

    TEST(Simplify, IsTheSameWrittenAsVerilog)
    {
        Netlist n(R"(
            module leaf(input [1:0] i, output [1:0] o);
                wire [3:0] w;
                BUF_X1 u0 (.A(i[0]), .Z(w[0]));
                BUF_X1 u1 (.A(i[1]), .Z(w[1]));
                NAND2_X1 g0 (.A(w[0]), .B(w[1]), .Z(w[2]));
                BUF_X1 u2 (.A(w[2]), .Z(w[3]));
                INV_X1 g1 (.A(w[3]), .Z(o[1]));
                BUF_X1 u3 (.A(w[3]), .Z(o[0]));
            endmodule
            module top(input [1:0] a, output [1:0] z, output y);
                wire [1:0] x;
                leaf l (.i(a), .o(x));
                BUF_X1 u0 (.A(x[0]), .Z(z[0]));
                BUF_X1 u1 (.A(x[1]), .Z(z[1]));
                BUF_X1 u2 (.A(x[1]), .Z(y));
            endmodule)");
        SimplifyOptions options = Netlist::untimed();
        options.join_ports = true;
        EXPECT_EQ(n.simplified(options).buffers, 7u);
        const std::string file = scratch("written.v");
        {
            le::ext::WriteView view = n.ctx.write();
            const auto written = view.write_verilog(file, n.top);
            ASSERT_TRUE(written) << written.error();
        }
        std::ifstream in(file);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        in.close();
        std::filesystem::remove(file);
        const Netlist again(text);
        EXPECT_EQ(again.cells("leaf"), n.cells("leaf"));
        EXPECT_EQ(again.cells(), n.cells());
        for (const auto &[cell, pin, module] : std::vector<std::array<std::string, 3>>{{"g0", "A", "leaf"}, {"g0", "B", "leaf"}, {"g0", "Z", "leaf"}, {"g1", "A", "leaf"}, {"g1", "Z", "leaf"}, {"l", "o[0]", "top"}, {"l", "o[1]", "top"}})
            EXPECT_EQ(again.at(cell, pin, module), n.at(cell, pin, module)) << cell << " " << pin << "\n" << text;
    }

    // Each of these is refused, and nothing changes.
    void expect_refused(Netlist &n, const SimplifyOptions &options, const std::string &why)
    {
        const std::string before = n.dump();
        const auto report = n.run(options);
        ASSERT_FALSE(report);
        EXPECT_TRUE(report.error().contains(why)) << report.error();
        EXPECT_EQ(n.dump(), before);
    }

    TEST(SimplifyErrors, NoLibrary)
    {
        Netlist n(blocks, "", false);
        expect_refused(n, Netlist::untimed(), "no Liberty library is loaded");
    }

    TEST(SimplifyErrors, LogicThatWasLeftOut)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x;
            assign x = a & b;
            BUF_X1 u1 (.A(x), .Z(z));
        endmodule)");
        expect_refused(n, Netlist::untimed(), "module top");
    }

    TEST(SimplifyErrors, NoCurrentSchematic)
    {
        le::ext::register_all();
        le::Session session;
        le::ext::ExtensionContext ctx(session.handle(), "opto");
        const auto report = simplify(ctx, Netlist::untimed());
        ASSERT_FALSE(report);
        EXPECT_EQ(report.error(), "there is no current schematic");
    }

    TEST(SimplifyErrors, ACellToKeepThatIsGone)
    {
        Netlist n(blocks);
        SimplifyOptions options = Netlist::untimed();
        options.keep = {n.cell("u1")};
        n.simplified();
        expect_refused(n, options, "doesn't exist");
    }

    // A listener that edits the netlist between two rows.
    TEST(SimplifyErrors, SomethingElseEdits)
    {
        Netlist n(blocks);
        const std::string before = n.dump();
        const le::NetId x = n.net("x");
        const auto report = simplify(n.ctx, Netlist::untimed(), [&](const Progress &) {
            le::ext::WriteView view = n.ctx.write("meddle");
            ASSERT_TRUE(view.update_net(x, {.name = "renamed"}));
        });
        ASSERT_FALSE(report);
        EXPECT_TRUE(report.error().contains("something else changed the netlist")) << report.error();
        EXPECT_EQ(n.dump(), before);
    }
}
