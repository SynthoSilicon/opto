#!/usr/bin/env python3
"""Measures opto's commands on large designs, and how their time grows with the design.

    OPTO_BENCH_DATA=<layout_engine>/test_data/ISPD22__final_benchmarks \\
        tools/bench.py <le_shell> [--cells 125000,1000000] [--design blocks] [--work dir] [--out file.json]

Designs:
  blocks  ISPD22's AES_1 (16,509 Nangate45 cells after place and route, with its clock tree and
          buffers), as often as it takes, flat, with RC of a routed net's size: what sta's own
          benchmark uses
  chain   one chain of inverters and buffers
  star    one net that buffers bring to every load
  trees   trees of buffers, four to each, to 1,000 loads each

Each design and size is a process of its own, which runs tools/bench.tcl. Seconds of each step
are printed, and with --out written as JSON.
"""

import argparse
import importlib.util
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
SDC = "create_clock -name clk -period 2.0 [get_ports clk]\nset_input_delay 0.2 -clock clk [get_ports d]\n"


def sta_bench():
    """sta's benchmark, which makes the design from ISPD22's block."""
    path = HERE.parent / "third_party/sta/sta/tools/bench.py"
    spec = importlib.util.spec_from_file_location("sta_bench", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def synthetic(kind, work, wanted):
    """Writes one of the made-up designs; returns how many cells it has."""
    lines, cells = [], 0

    def cell(text, *wires):
        nonlocal cells
        cells += 1
        lines.extend(f"wire {wire};" for wire in wires)
        lines.append(text)

    def register(number, net):
        cell(f"DFF_X1 r{number} (.D({net}), .CK(clk), .Q(q{number}), .QN());", f"q{number}")

    cell("DFF_X1 first (.D(d), .CK(clk), .Q(s), .QN());", "s")
    if kind == "chain":
        net = "s"
        for i in range(wanted - 2):
            kind_of = "BUF_X1 u{0} (.A({1}), .Z(n{0}));" if i % 3 == 0 else "INV_X1 u{0} (.A({1}), .ZN(n{0}));"
            cell(kind_of.format(i, net), f"n{i}")
            net = f"n{i}"
        register(0, net)
    elif kind == "star":
        for i in range(wanted // 2):
            cell(f"BUF_X1 u{i} (.A(s), .Z(n{i}));", f"n{i}")
            register(i, f"n{i}")
    else:
        for tree in range(max(1, wanted // 1333)):
            cell(f"DFF_X1 t{tree} (.D(d), .CK(clk), .Q(t{tree}_0), .QN());", f"t{tree}_0")
            for i in range(333):
                cell(f"BUF_X1 b{tree}_{i} (.A(t{tree}_{i}), .Z(t{tree}_x{i}));", f"t{tree}_x{i}")
                for child in range(4 * i + 1, 4 * i + 5):
                    if child < 333:
                        lines.append(f"wire t{tree}_{child}; assign t{tree}_{child} = t{tree}_x{i};")
                    else:
                        register(f"{tree}_{child}", f"t{tree}_x{i}")
    (work / "bench.v").write_text("module bench (clk, d);\ninput clk, d;\n" + "\n".join(lines) + "\nendmodule\n")
    (work / "bench.sdc").write_text(SDC)
    return cells


def run(shell, data, work):
    env = dict(os.environ, OPTO_BENCH_DATA=str(data), OPTO_BENCH_WORK=str(work))
    done = subprocess.run([str(shell), str(HERE / "bench.tcl")], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (work / "log.txt").write_text(done.stdout)
    if done.returncode:
        sys.exit("bench.py: the run failed:\n" + "\n".join(done.stdout.splitlines()[-20:]))
    return {name: float(value) for name, value in re.findall(r"^BENCH (\w+) ([\d.e+-]+)$", done.stdout, re.M)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("shell", type=pathlib.Path, help="a Release build's le_shell with opto")
    parser.add_argument("--cells", default="125000,1000000", help="sizes, a process each")
    parser.add_argument("--design", default="blocks,chain,star,trees")
    parser.add_argument("--work", type=pathlib.Path, default=pathlib.Path("build/bench"), help="emptied first")
    parser.add_argument("--out", type=pathlib.Path)
    args = parser.parse_args()
    data = os.environ.get("OPTO_BENCH_DATA")
    if not data:
        sys.exit("bench.py: set OPTO_BENCH_DATA to Layout Engine's test_data/ISPD22__final_benchmarks")
    results = []
    for design in args.design.split(","):
        for wanted in map(int, args.cells.split(",")):
            work = args.work.resolve() / f"{design}_{wanted}"
            shutil.rmtree(work, ignore_errors=True)
            work.mkdir(parents=True)
            cells = sta_bench().generate(pathlib.Path(data), work, wanted) if design == "blocks" else synthetic(design, work, wanted)
            seconds = run(args.shell.resolve(), pathlib.Path(data).resolve(), work)
            results.append({"design": design, "cells": cells, **seconds})
            print(f"\n{design}, {cells} cells")
            for name, value in seconds.items():
                print(f"  {name:24} {value:12.4g}")
            sys.stdout.flush()
            for large in ("bench.v", "bench.spef"):
                (work / large).unlink(missing_ok=True)
    if args.out:
        args.out.write_text(json.dumps(results, indent=2) + "\n")


if __name__ == "__main__":
    main()
