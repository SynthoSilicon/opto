// Cells that constraints and the power intent name.

#include "netlist.hpp"
#include "reference_fields.hpp"

#include <regex>

namespace opto::test
{
    namespace
    {
        const char *const two_buffers = R"(module top(input a, input b, output z);
            wire x, y, w;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(y));
            BUF_X1 u2 (.A(y), .Z(w));
            NAND2_X1 g2 (.A(w), .B(b), .Z(z));
        endmodule)";

        template <class Id>
        std::vector<le::OccurrenceOf<Id>> here(Id id)
        {
            return {{id, {}}};
        }

        // A mode, and an exception with one point.
        void except(Netlist &n, le::StaExceptionPointData point)
        {
            le::ext::WriteView view = n.ctx.write("constraint");
            const auto mode = view.create_sta_mode({.name = "func"});
            ASSERT_TRUE(mode) << mode.error();
            const auto exception = view.create_sta_exception({.mode = *mode});
            ASSERT_TRUE(exception) << exception.error();
            point.exception = *exception;
            const auto made = view.create_sta_exception_point(std::move(point));
            ASSERT_TRUE(made) << made.error();
        }
    }

    TEST(Constraints, KeepACellWhosePinTheyName)
    {
        Netlist n(two_buffers);
        except(n, {.role = le::StaPointRole::THROUGH, .pins = here(n.pin("u1", "A"))});
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(Netlist::kept(report, Kept::named), 1u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2", "u1"}));
    }

    TEST(Constraints, KeepACellTheyName)
    {
        Netlist n(two_buffers);
        except(n, {.role = le::StaPointRole::THROUGH, .cells = here(n.cell("u2"))});
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::named), 1u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2", "u2"}));
    }

    // A path through y goes through u1, and no longer would if y's loads were on x.
    TEST(Constraints, KeepTheDriverOfANetTheyName)
    {
        Netlist n(two_buffers);
        except(n, {.role = le::StaPointRole::THROUGH, .nets = here(n.net("y"))});
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::named), 1u);
        EXPECT_EQ(n.cells(), (Names{"g1", "g2", "u1"}));
        EXPECT_EQ(n.at("g2", "A"), "y");
    }

    // x is where the signal comes from: all that went through it still does.
    TEST(Constraints, KeepANetTheyNameThatOthersJoin)
    {
        Netlist n(R"(module top(input a, input b, output z);
            wire x;
            NAND2_X1 g1 (.A(a), .B(b), .Z(x));
            BUF_X1 u1 (.A(x), .Z(z));
        endmodule)");
        except(n, {.role = le::StaPointRole::THROUGH, .nets = here(n.net("x"))});
        // Only one of x and the port's net could stay.
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::ports), 1u);
        EXPECT_TRUE(n.nets().contains("x"));
    }

    TEST(Constraints, CountThoseThatGoWithACell)
    {
        Netlist n(two_buffers);
        const le::InstanceId u1 = n.cell("u1");
        const le::NetId y = n.net("y");
        {
            le::ext::WriteView view = n.ctx.write("derates");
            const auto mode = view.create_sta_mode({.name = "func"});
            ASSERT_TRUE(mode);
            // Two fields of one object, and one that stays.
            ASSERT_TRUE(view.create_sta_derate({.mode = *mode, .cells = here(u1), .nets = here(y), .value = 1.1}));
            ASSERT_TRUE(view.create_sta_drv_limit({.mode = *mode, .cells = here(u1), .value = 1e-12}));
        }
        {
            const le::InstanceId g1 = n.cell("g1");
            le::ext::WriteView view = n.ctx.write("derates");
            le::StaModeId mode;
            view.root().for_each_sta_mode_id([&](le::StaModeId id) { mode = id; });
            ASSERT_TRUE(view.create_sta_derate({.mode = mode, .cells = here(g1), .value = 1.1}));
        }
        const SimplifyReport report = n.simplified();
        EXPECT_EQ(report.buffers, 2u);
        EXPECT_EQ(report.constraints, 2u);
    }

    // A derate that named a cell that is gone stays, and a saved design with it still opens.
    TEST(Constraints, AreSavedWithoutTheCellsThatWent)
    {
        Netlist n(two_buffers);
        const le::InstanceId u1 = n.cell("u1"), g1 = n.cell("g1");
        {
            le::ext::WriteView view = n.ctx.write("derates");
            const auto mode = view.create_sta_mode({.name = "func"});
            ASSERT_TRUE(mode);
            ASSERT_TRUE(view.create_sta_derate({.mode = *mode, .cells = {{u1, {}}, {g1, {}}}, .value = 1.1}));
        }
        EXPECT_EQ(n.simplified().constraints, 1u);
        const std::string file = scratch("derates.led");
        {
            le::ext::WriteView view = n.ctx.write();
            const auto saved = view.write_db(file);
            ASSERT_TRUE(saved) << saved.error();
        }
        le::Session other;
        le::ext::ExtensionContext ctx(other.handle(), "opto");
        le::ext::WriteView view = ctx.write();
        const auto read = view.read_db(file);
        std::filesystem::remove(file);
        ASSERT_TRUE(read) << read.error();
        std::size_t derates = 0;
        view.root().for_each_sta_derate_id([&](le::StaDerateId id) {
            ++derates;
            std::vector<std::string> alive;
            for (const auto &cell : view.root().get_sta_derate(id)->cells)
                if (const le::InstanceData *instance = view.root().get_instance(cell.id))
                    alive.push_back(instance->name);
            EXPECT_EQ(alive, std::vector<std::string>{"g1"});
        });
        EXPECT_EQ(derates, 1u);
    }

    TEST(PowerIntent, KeepsACellItNames)
    {
        Netlist n(two_buffers);
        {
            const le::InstanceId u1 = n.cell("u1");
            le::ext::WriteView view = n.ctx.write("power intent");
            const auto intent = view.create_upf_power_intent({});
            ASSERT_TRUE(intent) << intent.error();
            const auto domain = view.create_upf_power_domain({.intent = *intent, .name = "pd", .cells = here(u1)});
            ASSERT_TRUE(domain) << domain.error();
        }
        EXPECT_EQ(Netlist::kept(n.simplified(), Kept::named), 1u);
    }

    // Each field of the schema that names a pin, a net or a cell is in one of the lists, so that
    // a new one is thought about.
    TEST(Constraints, AreAllKnown)
    {
        std::set<std::string> known;
#define OPTO_NAME(Class, name, field) EXPECT_TRUE(known.insert(#Class "." #field).second) << #Class "." #field;
        OPTO_KEEPING_FIELDS(OPTO_NAME)
        OPTO_GOING_FIELDS(OPTO_NAME)
        OPTO_RESULT_FIELDS(OPTO_NAME)
#undef OPTO_NAME
        // What opto_simplify itself edits or deletes.
        const std::set<std::string> netlist{"Port", "Net", "Pin", "Placement", "PhysicalPort", "Route", "GlobalRoute", "NetParasitics"};

        std::ifstream in(OPTO_EDIT_TYPES);
        ASSERT_TRUE(in);
        std::set<std::string> schema;
        std::string of;
        const std::regex start(R"(\s*struct (\w+)\b.*)"), field(R"(.*\b(PinId|NetId|InstanceId)\b.* (\w+);)");
        std::smatch match;
        for (std::string line; std::getline(in, line);)
            if (std::regex_match(line, match, start))
                of = match[1].str().ends_with("Changes") ? match[1].str().substr(0, match[1].length() - 7) : "";
            else if (std::regex_match(line, match, field) && !of.empty() && !netlist.contains(of))
                schema.insert(of + "." + match[2].str());
        EXPECT_GT(schema.size(), 50u);
        EXPECT_EQ(known, schema);
    }
}
