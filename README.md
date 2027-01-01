# opto

[![CI](https://github.com/SynthoSilicon/opto/actions/workflows/ci.yml/badge.svg)](https://github.com/SynthoSilicon/opto/actions/workflows/ci.yml)

Optimization commands for [Layout Engine](https://github.com/SynthoSilicon/layout_engine):
small steps to build an optimization flow from. Each keeps the design logically
equivalent, and checks that it did; prints the number of cells, their area and
the design's slacks as it goes; and is one undo step.

```tcl
liberty_read cells.lib
read_verilog -netlist -library top cells.v top.v
link
current_schematic [get_schematics -of design:top]
sta_bind -top design:top
sta_read_sdc top.sdc

opto_simplify           ;# takes out every buffer and pair of inverters
```

## Commands

| Command | Does |
|---|---|
| [`opto_simplify`](docs/SIMPLIFY.md) | Removes every buffer and every pair of inverters |

`help <command>` in `le_shell` lists their options.

## Building and testing

With [`le`](https://github.com/SynthoSilicon/layout_engine/tree/main/tools/le)
installed:

```
git clone --recurse-submodules https://github.com/SynthoSilicon/opto
cd opto
le doctor          # what this machine lacks
le install         # builds Layout Engine with opto, sta, liberty and upf into .le/
le test opto       # builds what changed and runs opto's tests
le shell           # le_shell with them loaded
```

[sta](https://github.com/SynthoSilicon/sta), which times the design, is a git
submodule. `AGENTS.md` has the conventions for working on opto, and
`tools/bench.py` measures the commands.

## Using it in another project

```
le add opto --github SynthoSilicon/opto --rev <commit> --allow-unsigned
```

The project also needs sta, liberty and upf, as `le_project.toml` here has
them. In C++, `opto/simplify.hpp` has the command as a function.

## License

Apache-2.0: see [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE).
