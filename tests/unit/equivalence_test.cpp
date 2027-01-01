// The check itself: it has to see each kind of change, and no buffers.

#include "equivalence.hpp"
#include "netlist.hpp"

#include <functional>

namespace opto::test
{
    namespace
    {
        const char *const text = R"(module top(input a, input b, output z, output w);
            wire x, y, v, zero;
            assign zero = 1'b0;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(y));
            INV_X1 i1 (.A(y), .Z(v));
            NAND2_X1 g2 (.A(v), .B(b), .Z(z));
            NAND2_X1 g3 (.A(y), .B(zero), .Z(w));
        endmodule)";

        Signature signature(const Netlist &n)
        {
            const le::ext::ReadView view = n.ctx.read();
            auto liberty_ctx = n.ctx.other("liberty");
            Cells cells(view.root(), liberty::libraries(*liberty_ctx, view.root()));
            std::vector<Index> numbers;
            Observed observed;
            const auto module = Module::read(view.root(), cells, n.top, numbers, &observed);
            EXPECT_TRUE(module) << module.error();
            return observed.signature(*module);
        }

        // Whether the signature is another one after an edit.
        bool sees(const std::function<void(Netlist &, le::ext::WriteView &)> &edit)
        {
            Netlist n(text);
            const Signature before = signature(n);
            {
                le::ext::WriteView view = n.ctx.write("edit");
                edit(n, view);
            }
            return signature(n) != before;
        }

        le::PinId pin(const Netlist &n, const le::Root &root, const std::string &cell, const std::string &name)
        {
            return root.get_pin_by_name(root.get_instance_by_name(n.top, cell), name);
        }
        le::NetId net(const Netlist &n, const le::Root &root, const std::string &name) { return root.get_net_by_name(n.top, name); }

        // Moves a pin to another net.
        bool sees_move(const std::string &cell, const std::string &name, const std::string &to)
        {
            return sees([&](Netlist &n, le::ext::WriteView &view) { ASSERT_TRUE(view.update_pin(pin(n, view.root(), cell, name), {.net = net(n, view.root(), to)})); });
        }
    }

    TEST(Equivalence, SeesAnotherDriver) { EXPECT_TRUE(sees_move("g2", "B", "a")); }
    TEST(Equivalence, SeesAnInversion) { EXPECT_TRUE(sees_move("g2", "A", "y")); }
    TEST(Equivalence, SeesSwappedInputs)
    {
        EXPECT_TRUE(sees([](Netlist &n, le::ext::WriteView &view) {
            ASSERT_TRUE(view.update_pin(pin(n, view.root(), "g1", "A"), {.net = net(n, view.root(), "b")}));
            ASSERT_TRUE(view.update_pin(pin(n, view.root(), "g1", "B"), {.net = net(n, view.root(), "a")}));
        }));
    }
    TEST(Equivalence, SeesAnotherConstant)
    {
        EXPECT_TRUE(sees([](Netlist &n, le::ext::WriteView &view) { ASSERT_TRUE(view.update_net(net(n, view.root(), "zero"), {.constant = le::LogicValue::ONE})); }));
    }
    TEST(Equivalence, SeesALostDriver)
    {
        EXPECT_TRUE(sees([](Netlist &n, le::ext::WriteView &view) { ASSERT_TRUE(view.update_pin(pin(n, view.root(), "g1", "Z"), {.net = le::NetId{}})); }));
    }
    TEST(Equivalence, SeesASecondDriver) { EXPECT_TRUE(sees_move("g3", "Z", "z")); }
    TEST(Equivalence, SeesACellThatIsGone)
    {
        EXPECT_TRUE(sees([](Netlist &n, le::ext::WriteView &view) { ASSERT_TRUE(view.delete_instance(view.root().get_instance_by_name(n.top, "g3"))); }));
    }
    TEST(Equivalence, LooksThroughBuffers) { EXPECT_FALSE(sees_move("g3", "A", "x")); }
}
