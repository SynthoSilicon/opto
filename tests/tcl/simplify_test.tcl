# opto_simplify in le_shell: its options, its table with sta's timing, undo and
# errors, on two registers with buffers and inverters between them.

proc expect {what actual expected} {
    if {$actual ne $expected} {
        error "$what: expected \"$expected\", got \"$actual\""
    }
}

proc expect_error {what pattern script} {
    if {![catch {uplevel 1 $script} message]} {
        error "$what: no error"
    }
    if {![string match $pattern $message]} {
        error "$what: expected an error matching \"$pattern\", got \"$message\""
    }
}

# What a command prints.
proc printed {script} {
    set ::printed ""
    rename puts real_puts
    proc puts {args} {
        append ::printed [lindex $args end]
        if {[lindex $args 0] ne "-nonewline"} {append ::printed "\n"}
    }
    set failed [catch {uplevel 1 $script} message]
    rename puts ""
    rename real_puts puts
    if {$failed} {error $message}
    return $::printed
}

# The table's rows, each a list of its numbers, without the seconds.
proc rows {text} {
    set rows {}
    foreach line [split $text "\n"] {
        if {[string is integer -strict [lindex $line 0]]} {
            lappend rows [lsearch -all -inline -not [lrange $line 0 end-1] |]
        }
    }
    return $rows
}

proc cells {} {
    set names {}
    foreach cell [get_instances] {lappend names [get_properties $cell .name]}
    return [lsort $names]
}

expect_error "no schematic" "opto_simplify: there is no current schematic" {opto_simplify}

read_liberty [file join $::env(LE_LIBERTY_TEST_DATA_DIR) sta_tt_0p9v_nldm.lib]
set file [file tempfile path opto.v]
puts $file {
module top(input clk, input d, output q);
  wire c1, c2, n1, n2, n3, n4, n5;
  CKBUF_X1 cb1 (.A(clk), .Z(c1));
  CKBUF_X1 cb2 (.A(c1), .Z(c2));
  DFF_X1 r1 (.D(d), .CK(c1), .Q(n1));
  BUF_X1 b1 (.A(n1), .Z(n2));
  INV_X1 i1 (.A(n2), .Z(n3));
  INV_X1 i2 (.A(n3), .Z(n4));
  BUF_X1 b2 (.A(n4), .Z(n5));
  DFF_X1 r2 (.D(n5), .CK(c2), .Q(q));
endmodule
}
close $file
read_verilog -netlist -library work [file join $::env(LE_LIBERTY_TEST_DATA_DIR) cells.v] $path
file delete $path
link
current_schematic [get_schematics -of design:top]

# No scenario: no timing, and none is made.
set text [printed {set removed [opto_simplify -keep {cb1 cb2 instance:b1 i1 i2 b2}]}]
expect "all kept" $removed 0
expect "no scenario" [get_sta_scenarios] {}
if {![string match "*6 kept: as asked*no timing in the table: there is no active scenario*" $text]} {error "got: $text"}

# Marked cells stay without being listed. There is no technology here, which marking doesn't need.
foreach {cell mark} {cb1 -dont_touch cb2 -size_only b1 -dont_touch i1 -size_only i2 -dont_touch b2 -size_only} {
    update_instance instance:$cell $mark true
}
set text [printed {set removed [opto_simplify -no_timing]}]
expect "marked cells kept" $removed 0
if {![string match "*6 kept: marked dont_touch or size_only*" $text]} {error "got: $text"}
foreach cell [get_instances] {update_instance $cell -dont_touch false -size_only false}

sta_bind -top design:top
sta_sdc_eval {
    create_clock -name c -period 0.3 [get_ports clk]
    set_propagated_clock [all_clocks]
    set_input_delay 0.1 -clock c [get_ports d]
    set_output_delay 0.1 -clock c [get_ports q]
}
get_sta_scenarios
sta_run
set before [cells]

set text [printed {set removed [opto_simplify -timing_every 2]}]
expect "removed" $removed 6
expect "cells left" [cells] {r1 r2}
set rows [rows $text]
# The four cells between the registers are one signal's, so they go together.
expect "changes in each row" [lmap row $rows {lindex $row 0}] {0 2 6}
expect "cells in each row" [lmap row $rows {lindex $row 1}] {8 6 2}
if {![string match "*4 buffers and 2 inverters removed*" $text]} {error "got: $text"}
foreach row $rows {expect "columns" [llength $row] 9}
if {[lindex $rows 0 3] >= [lindex $rows end 3]} {error "setup slack didn't improve: $rows"}

# The last row, timed from the edits alone, is what timing everything again gives.
sta_reset
sta_run
expect "timed from scratch" [lrange [lindex [rows [printed {opto_simplify}]] 0] 1 end] [lrange [lindex $rows end] 1 end]

# The run with nothing to do made no undo step.
undo
expect "undone" [cells] $before
redo
expect "redone" [cells] {r1 r2}
undo

set text [printed {set removed [opto_simplify -no_timing]}]
expect "removed without timing" $removed 6
expect "columns without timing" [lmap row [rows $text] {llength $row}] {3 3}
undo

# sta times top, so another design's run can't have its numbers.
current_schematic [get_schematics -of design:INV_X1]
expect_error "another design" "*sta times another design*" {opto_simplify}
current_schematic [get_schematics -of design:top]
expect "nothing changed" [cells] $before

expect_error "an unknown option" "opto_simplify: unknown option -all" {opto_simplify -all}
expect_error "no value" "opto_simplify: -keep needs a value" {opto_simplify -keep}
expect_error "an unknown cell" "opto_simplify: there is no cell nothing" {opto_simplify -keep nothing}
expect_error "another object" "*net:n1*" {opto_simplify -keep net:n1}
expect_error "no number" "opto_simplify: -timing_every takes a whole number, 1 or more, got \"0\"" {opto_simplify -timing_every 0}
expect_error "both" "opto_simplify: give -timing_every or -no_timing, not both" {opto_simplify -timing_every 5 -no_timing}
expect "errors change nothing" [cells] $before
if {![string match "opto_simplify \\\[-keep cells\\\]*" [opto_simplify -help]]} {error "no usage"}

# Blocks placed twice, whose cells go from both places: again as timed from scratch.
set file [file tempfile path opto.v]
puts $file {
module stage(input i, input ck, output o);
  wire n1, n2, n3, c1;
  CKBUF_X1 cb (.A(ck), .Z(c1));
  BUF_X1 b1 (.A(i), .Z(n1));
  DFF_X1 r (.D(n1), .CK(c1), .Q(n2));
  INV_X1 i1 (.A(n2), .Z(n3));
  INV_X1 i2 (.A(n3), .Z(o));
endmodule
module twice(input clk, input d, output q);
  wire a, b, c;
  CKBUF_X1 cb (.A(clk), .Z(c));
  stage s1 (.i(d), .ck(c), .o(a));
  BUF_X1 b1 (.A(a), .Z(b));
  stage s2 (.i(b), .ck(c), .o(q));
endmodule
}
close $file
read_verilog -netlist -library twice [file join $::env(LE_LIBERTY_TEST_DATA_DIR) cells.v] $path
file delete $path
link
current_schematic [get_schematics -of design:twice/twice]
sta_bind -top design:twice/twice
sta_sdc_eval {
    create_clock -name c2 -period 0.3 [get_ports clk]
    set_propagated_clock [all_clocks]
    set_input_delay 0.1 -clock c2 [get_ports d]
    set_output_delay 0.1 -clock c2 [get_ports q]
}
sta_run
set rows [rows [printed {set removed [opto_simplify -timing_every 1]}]]
expect "removed from both places" $removed 10
expect "cells of both places" [lindex $rows end 1] 2
sta_reset
sta_run
expect "blocks timed from scratch" [lrange [lindex [rows [printed {opto_simplify}]] 0] 1 end] [lrange [lindex $rows end] 1 end]
