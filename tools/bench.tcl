# The measurements of tools/bench.py, which writes the design and sets the environment. Each
# is printed as "BENCH <name> <value>", most of them seconds.

proc report {name value} { puts "BENCH $name [format %.6g $value]" }
proc measure {name script} { report ${name}_s [expr {[lindex [time {uplevel 1 $script}] 0] / 1e6}] }

set work $env(OPTO_BENCH_WORK)
create_technology -database_units_microns 1000
read_liberty [file join $env(OPTO_BENCH_DATA) __Nangate NangateOpenCellLibrary_typical_ccs.lib]

# Verilog stubs of the library's cells, so the netlist reads.
set stubs [file join $work stubs.v]
set f [open $stubs w]
foreach cell [get_liberty_cells -of [get_liberty_libraries]] {
    set ports {}
    set body ""
    foreach pin [get_liberty_pins -of $cell] {
        set name [get_properties $pin .name]
        lappend ports $name
        append body "  [expr {[get_properties $pin .direction] eq "OUTPUT" ? "output" : "input"}] $name;\n"
    }
    puts $f "module [get_properties $cell .name] ([join $ports {, }]);\n${body}endmodule"
}
close $f
measure read_verilog {
    read_verilog -netlist -library work $stubs [file join $work bench.v]
    link
}
set top design:work/bench
current_schematic [get_schematics -of $top]

# Without timing, from the netlist alone.
measure simplify { set removed [opto_simplify -no_timing] }
report removed $removed
measure nothing_to_do { opto_simplify -no_timing }
measure undo { undo }

# With timing, and as in a flow: constraints, RC and a first analysis are there.
sta_bind -top $top
sta_read_sdc [file join $work bench.sdc]
set spef [file join $work bench.spef]
if {[file exists $spef]} {
    measure read_spef { read_spef $spef }
}
measure first_timing { sta_run }
measure simplify_timed { opto_simplify }
measure undo_timed { undo }
measure timing_after_undo { sta_run }

# Each row between is a timing update of its own: a tenth of the cells to remove at a time.
set every [expr {max($removed / 10, 1)}]
measure simplify_ten_rows { opto_simplify -timing_every $every }
