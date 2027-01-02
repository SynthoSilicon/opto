# opto_simplify

Takes out every buffer and every pair of inverters of the current schematic and
the blocks below it, clock trees included. What is left is the logic itself: a
start for building new buffer trees. It usually makes timing worse until then.

```
opto_simplify [-keep cells] [-join_ports] [-timing_every cells | -no_timing]
```

| Option | Does |
|---|---|
| `-keep` | Leaves these cells. A block keeps every cell below it, in every place the block has |
| `-join_ports` | Also takes out a cell between two ports, or a port and a constant, and joins their nets as Verilog's `assign` does |
| `-timing_every` | Also times the design, and prints a row, each time about this many cells are gone |
| `-no_timing` | Doesn't time the design |

It returns how many cells it removed. A block that is placed several times is
one netlist: its cells go from every place, and count once for each.

## The table

```
                                     | setup slack (ns)                 | hold slack (ns)
   Removed      Cells           Area |      Worst  Sum below 0  Failing |      Worst  Sum below 0  Failing  Time (s)
         0          8         17.000 |     0.0363       0.0000        0 |     0.0618       0.0000        0      0.00
         2          6         14.000 |     0.0424       0.0000        0 |     0.1050       0.0000        0      0.00
         6          2          9.000 |     0.1200       0.0000        0 |     0.0750       0.0000        0      0.00
opto: 4 buffers and 2 inverters removed
```

Slacks are sta's, each endpoint's worst over the active scenarios, in the
session's time unit. Without an active scenario there are none, and the command
says so. Cells behind one signal go together, so a row can come later than asked.

## What goes

Liberty says what a cell does: one input, one output, and a function that is
the input or its inverse. Starting at each net that something else drives, all
that buffers bring the signal to joins that net. What an inverter drives stays on
the inverter's output, but what a second one drives joins the net before
the first, which goes too once nothing reads its output. So one inverter
is left where the signal is needed inverted. Several inverters on the same net
all stay if each drives something. A buffer that drives nothing goes as well.

Of the nets that become one, the one that has to stay keeps its name: a port's, a
constant's, or one that a constraint or a layout's port names. Otherwise it is the
net of the cell that drives the signal.

## What stays

The command says how many stay, and why:

- the cell is marked `dont_touch` or `size_only`, as by
  `update_instance <cell> -dont_touch true`. A block marked `dont_touch` keeps every
  cell below it, in every place it has, also when the current schematic is inside it.
  The pins of a marked cell can still move to another net, as when the buffer before it goes
- its library says `dont_touch`, or that the cell does more: a level
  shifter, an isolation, always-on or retention cell, a pad
- a timing constraint or the power intent names the cell, its pins or its output net, as
  a clock's source or the point of an exception. Without the cell it would
  mean something else. Derates, limits and the like go with the cell, and are
  counted
- two ports, or a port and a constant, would be on one net (see `-join_ports`)
- a net beside it has several drivers, a tristate one, or a pin that is
  bidirectional or of unknown direction
- a net beside it is power or ground
- its input is on no net
- the nets beside it have different routing rules or shields
- a loop of buffers and inverters drives it
- its block would have no cells left, and so be read as a library cell

A netlist whose logic isn't all there, as one with an `assign` of an
expression, is an error.

## What else changes

The placements of removed cells go, and the routes, global routes and parasitics
of every net that changed, as they describe another net now. Nets without
parasitics are timed as sta does without: by their pins' loads alone.

## The check

Before and after, each pin of every other cell, and each output port, is traced back through
buffers and inverters to what drives it, and whether inverted.
Both have to be the same for each, compared as a sum of 128 bits over the module, or the command fails and
nothing changes. It doesn't use the plan of what to remove, only the same reading of the netlist
and of Liberty.

## Cost

For a design with P pins and N nets, time and memory are O(P + N), each block
counted once however often it is placed. Each row with `-timing_every` adds
O(N), and a timing update.

Measured with `tools/bench.py` on a 32-thread PC (one thread is used), without timing:

| Design | Cells | Removed | Seconds | Against the size before |
|---|--:|--:|--:|---|
| ISPD22 AES_1, repeated | 132,072 | 6,192 | 0.20 | |
| | 1,007,049 | 47,214 | 1.7 | 8.7 times the time for 7.6 times the cells |
| One chain | 128,000 | 127,998 | 0.42 | |
| | 1,000,000 | 999,997 | 4.4 | 10.6 for 7.8 |
| One net to every register | 128,001 | 64,000 | 0.29 | |
| | 1,000,001 | 500,000 | 3.0 | 10.1 for 7.8 |
| Trees of 333 buffers | 128,065 | 31,968 | 0.30 | |
| | 1,000,501 | 249,750 | 2.7 | 8.9 for 7.8 |

The time grows a little faster than the design, which the number of steps doesn't: a small design probably fits the processor's caches better.

Timing costs more. The first design with a million cells takes 24 to 28 s to time in
full. sta only times what a row's removals affect, so each row's time depends on them:

| Rows of the first design, 1,007,049 cells | Seconds each |
|---|--:|
| One with the clock tree in it: every register's clock changes | 25 |
| Another 4,700 cells | 4 |
| Another 2,000 cells | 2.2 |
| All 47,214 cells at once, as by default | 26 to 32 |

Ten rows, `-timing_every 4721`, take 56 s in all. `undo` is quick, but the next timing
after it is a full one.
