// Random netlists: simulated before and after, with the cells' functions from
// Liberty, every output and every register's input has to have the same value.

#include "netlist.hpp"

#include <cstdint>
#include <functional>
#include <random>

namespace opto::test
{
    namespace
    {
        // Values of 64 random patterns at once. Follows blocks by their ports.
        class Simulator
        {
        public:
            Simulator(const le::Root &root, const liberty::CompiledLibrary &library, std::uint64_t seed) : root_(root), library_(library), seed_(seed) {}

            // The value of every register input and output port below `top`, by path.
            std::map<std::string, std::uint64_t> observe(le::SchematicId top)
            {
                std::map<std::string, std::uint64_t> out;
                walk(top, "", nullptr, {}, out);
                return out;
            }

        private:
            struct Place
            {
                le::SchematicId schematic;
                std::string path;
                const Place *above = nullptr;
                le::InstanceId as;
                std::map<le::InstanceId, Place> below;
                std::map<le::NetId, std::uint64_t> known;
            };

            std::uint64_t pattern(const std::string &name) const { return std::mt19937_64(std::hash<std::string>{}(name) ^ seed_)(); }

            le::NetId main(le::NetId net) const
            {
                while (root_.get_net(root_.get_net(net)->joined_to))
                    net = root_.get_net(net)->joined_to;
                return net;
            }

            const liberty::CompiledCell *cell(le::InstanceId id) const { return library_.cell(root_.get_design(root_.get_instance(id)->reference_design)->name); }

            Place &block(Place &place, le::InstanceId id)
            {
                auto [it, fresh] = place.below.try_emplace(id);
                if (fresh)
                    it->second = Place{.schematic = root_.get_design_schematic(root_.get_instance(id)->reference_design),
                                       .path = place.path + root_.get_instance(id)->name + "/",
                                       .above = &place,
                                       .as = id};
                return it->second;
            }

            std::uint64_t value(Place &place, le::NetId net)
            {
                net = main(net);
                if (const auto known = place.known.find(net); known != place.known.end())
                    return known->second;
                const std::uint64_t found = find(place, net);
                place.known[net] = found;
                return found;
            }

            std::uint64_t pin_value(Place &place, le::InstanceId id, const std::string &name)
            {
                const le::PinId pin = root_.get_pin_by_name(id, name);
                return value(place, root_.get_pin(pin)->net);
            }

            std::uint64_t find(Place &place, le::NetId net)
            {
                // All nets that are joined to it.
                for (const le::NetId one : root_.get_schematic_nets(place.schematic))
                {
                    if (main(one) != net)
                        continue;
                    for (const le::PinId pin : root_.get_net_pins(one))
                    {
                        const le::InstanceId id = root_.get_pin(pin)->instance;
                        const std::string &name = root_.get_pin(pin)->name;
                        if (const liberty::CompiledCell *c = cell(id))
                        {
                            const auto driver = std::ranges::find_if(c->pins, [&](const auto &p) { return p.name == name && p.direction == le::LibertyPinDirection::OUTPUT; });
                            if (driver == c->pins.end())
                                continue;
                            if (c->register_class != le::LibertyRegisterClass::NONE)
                                return pattern(place.path + root_.get_instance(id)->name + "/" + name);
                            std::vector<std::uint64_t> inputs;
                            for (const std::string &input : driver->function->variables())
                                inputs.push_back(pin_value(place, id, input));
                            std::uint64_t result = 0;
                            for (int bit = 0; bit < 64; ++bit)
                            {
                                std::uint64_t values = 0;
                                for (std::size_t i = 0; i < inputs.size(); ++i)
                                    values |= (inputs[i] >> bit & 1) << i;
                                result |= std::uint64_t{driver->function->evaluate(values)} << bit;
                            }
                            return result;
                        }
                        Place &below = block(place, id);
                        const le::PortId port = root_.get_port_by_name(below.schematic, name);
                        if (root_.get_port(port)->direction == le::SignalDirection::OUTPUT)
                            return value(below, le::port_net(root_, port));
                    }
                }
                for (const le::PortId port : root_.get_schematic_ports(place.schematic))
                    if (root_.get_port(port)->direction == le::SignalDirection::INPUT && main(le::port_net(root_, port)) == net)
                    {
                        if (!place.above)
                            return pattern(root_.get_port(port)->name);
                        return pin_value(*const_cast<Place *>(place.above), place.as, root_.get_port(port)->name);
                    }
                return pattern("undriven");
            }

            void visit(Place &place, std::map<std::string, std::uint64_t> &out)
            {
                for (const le::InstanceId id : root_.get_schematic_instances(place.schematic))
                {
                    const liberty::CompiledCell *c = cell(id);
                    if (!c)
                        visit(block(place, id), out);
                    else if (c->register_class != le::LibertyRegisterClass::NONE)
                        for (const le::PinId pin : root_.get_instance_pins(id))
                            if (root_.get_pin(pin)->name != "Q")
                                out[place.path + root_.get_instance(id)->name + "/" + root_.get_pin(pin)->name] = value(place, root_.get_pin(pin)->net);
                }
                for (const le::PortId port : root_.get_schematic_ports(place.schematic))
                    if (root_.get_port(port)->direction == le::SignalDirection::OUTPUT)
                        out[place.path + root_.get_port(port)->name] = value(place, le::port_net(root_, port));
            }

            void walk(le::SchematicId top, const std::string &path, const Place *above, le::InstanceId as, std::map<std::string, std::uint64_t> &out)
            {
                Place place{.schematic = top, .path = path, .above = above, .as = as};
                visit(place, out);
            }

            const le::Root &root_;
            const liberty::CompiledLibrary &library_;
            std::uint64_t seed_;
        };

        // A module of cells that each read nets made before them, most of them buffers and inverters.
        std::string module(std::mt19937 &random, const std::string &name, const std::string &below, int cells)
        {
            const int inputs = 3, outputs = 4;
            std::string ports, body;
            std::vector<std::string> nets;
            for (int i = 0; i < inputs; ++i)
            {
                ports += std::format("input i{}, ", i);
                nets.push_back(std::format("i{}", i));
            }
            for (int i = 0; i < outputs; ++i)
                ports += std::format("output o{}{}", i, i + 1 < outputs ? ", " : "");
            const auto any = [&] { return nets[std::max(random() % nets.size(), random() % nets.size())]; };
            const auto make = [&](const std::string &n) { body += "wire " + n + ";\n"; };
            int outputs_left = outputs;
            for (int i = 0; i < cells; ++i)
            {
                // Ports may be driven from the middle too, and read again.
                const bool port = outputs_left > 0 && random() % 12 == 0;
                const std::string n = port ? std::format("o{}", --outputs_left) : std::format("n{}", i);
                if (!port)
                    make(n);
                switch (random() % 12)
                {
                case 0:
                case 1:
                case 2:
                case 3:
                    body += std::format("BUF_X1 u{} (.A({}), .Z({}));\n", i, any(), n);
                    break;
                case 4:
                case 5:
                case 6:
                case 7:
                    body += std::format("INV_X1 u{} (.A({}), .Z({}));\n", i, any(), n);
                    break;
                case 8:
                    body += std::format("NAND2_X1 u{} (.A({}), .B({}), .Z({}));\n", i, any(), any(), n);
                    break;
                case 9:
                    body += std::format("XOR2_X1 u{} (.A({}), .B({}), .Z({}));\n", i, any(), any(), n);
                    break;
                case 10:
                    body += std::format("DFF_X1 u{} (.D({}), .CK({}), .Q({}));\n", i, any(), any(), n);
                    break;
                case 11:
                    if (below.empty())
                        body += std::format("assign {} = {};\n", n, any());
                    else
                    {
                        body += std::format("wire n{0}a, n{0}b, n{0}c;\n{1} u{0} (.i0({2}), .i1({3}), .i2({4}), .o0({5}), .o1(n{0}a), .o2(n{0}b), .o3(n{0}c));\n", i, below, any(), any(), any(), n);
                        for (const char *suffix : {"a", "b", "c"})
                            nets.push_back(std::format("n{}{}", i, suffix));
                    }
                    break;
                }
                nets.push_back(n);
            }
            while (outputs_left > 0)
                body += std::format("BUF_X1 last{0} (.A({1}), .Z(o{0}));\n", --outputs_left, any());
            return std::format("module {}({});\n{}endmodule\n", name, ports, body);
        }
    }

    class RandomNetlists : public ::testing::TestWithParam<int>
    {
    };

    TEST_P(RandomNetlists, DoTheSameAfterwards)
    {
        std::mt19937 random(GetParam());
        const std::string text = module(random, "deep", "", 12) + module(random, "low", "deep", 30) + module(random, "top", "low", 60);
        for (const bool join : {false, true})
            for (const std::size_t every : {std::size_t(3), std::size_t(100000)})
            {
                Netlist n(text);
                const auto values = [&]
                {
                    const le::ext::ReadView view = n.ctx.read();
                    auto other = n.ctx.other("liberty");
                    const auto libraries = liberty::libraries(*other, view.root());
                    return Simulator(view.root(), *libraries->libraries().front(), 1).observe(n.top);
                };
                const auto before = values();
                const std::string as_read = n.dump();
                SimplifyOptions options = Netlist::untimed();
                options.join_ports = join;
                options.progress.every = every;
                const SimplifyReport report = n.simplified(options);
                EXPECT_GT(report.buffers + report.inverters, 0u);
                EXPECT_EQ(values(), before) << text;
                if (join)
                {
                    EXPECT_EQ(Netlist::kept(report, Kept::ports), 0u);
                }
                const SimplifyReport again = n.simplified(options);
                EXPECT_EQ(again.buffers + again.inverters, 0u) << text;
                {
                    le::ext::WriteView view = n.ctx.write();
                    ASSERT_TRUE(view.undo().value_or(false)); // the second run made no edit
                }
                EXPECT_EQ(n.dump(), as_read);
            }
    }

    INSTANTIATE_TEST_SUITE_P(Seeds, RandomNetlists, ::testing::Range(1, 41));
}
