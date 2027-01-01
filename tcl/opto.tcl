# opto's user-facing commands: each parses its flags, calls the SWIG function,
# raises its error and registers its help.

namespace eval opto {}

# Makes the calling command return its usage if `arguments` ask for help.
proc opto::_help {command arguments} {
    if {"-help" in $arguments} {
        return -level 2 [dict get $::command_help $command usage]
    }
}

# Reads `args` over `defaults`, a list of flags and values. A flag in `switches`
# takes no value and is 1 when given.
proc opto::_options {command arguments defaults {switches {}}} {
    set options $defaults
    foreach switch $switches {
        dict set options $switch 0
    }
    for {set i 0} {$i < [llength $arguments]} {incr i} {
        set flag [lindex $arguments $i]
        if {$flag in $switches} {
            dict set options $flag 1
        } elseif {![dict exists $defaults $flag]} {
            error "$command: unknown option $flag"
        } elseif {[incr i] >= [llength $arguments]} {
            error "$command: $flag needs a value"
        } else {
            dict set options $flag [lindex $arguments $i]
        }
    }
    return $options
}

# Cells, by token or name, as opto's C++ reads them.
proc opto::_cells {command cells} {
    set tokens {}
    foreach cell $cells {
        if {[string match instance:* $cell]} {
            lappend tokens $cell
            continue
        }
        set found [get_instances $cell]
        if {[llength $found] == 0} {
            error "$command: there is no cell $cell"
        }
        lappend tokens {*}$found
    }
    return [join $tokens "\n"]
}

# How many cells to change between rows, from -timing_every and -no_timing; 0 for none between.
proc opto::_every {command options} {
    set every [dict get $options -timing_every]
    if {$every eq ""} {
        return 0
    }
    if {[dict get $options -no_timing]} {
        error "$command: give -timing_every or -no_timing, not both"
    }
    if {![string is integer -strict $every] || $every < 1 || $every > 2147483647} {
        error "$command: -timing_every takes a whole number, 1 or more, got \"$every\""
    }
    return $every
}

# Raises the error a SWIG command recorded, or returns its result.
proc opto::_finish {command status} {
    if {$status != 0} {
        error "$command: [opto_last_error_cmd]"
    }
    return [opto_last_result_cmd]
}

proc opto_simplify {args} {
    opto::_help opto_simplify $args
    set options [opto::_options opto_simplify $args {-keep {} -timing_every {}} {-join_ports -no_timing}]
    set every [opto::_every opto_simplify $options]
    dict with options {}
    return [opto::_finish opto_simplify [opto_simplify_cmd [opto::_cells opto_simplify ${-keep}] ${-join_ports} [expr {!${-no_timing}}] $every]]
}
register_command_help opto_simplify \
    "opto_simplify \[-keep cells\] \[-join_ports\] \[-timing_every cells | -no_timing\] \[-help\] - Removes every buffer and every pair of inverters" \
    "Removes the buffers and the pairs of inverters of the current schematic and the blocks below it, clock trees included, as one undo step: a start for building new ones. Liberty says which cells these are. Afterwards every other pin has to have the same driver, inverted or not as before, or the command fails and nothing changes. Keeps cells that are marked dont_touch or size_only (see update_instance) or are inside a block marked dont_touch, that the library marks dont_touch, that a timing constraint or the power intent names, or whose nets can't be one, and says how many and why. Deletes the placements of what it removes, and the routes, global routes and parasitics of nets that change. Prints the number of cells, their area and the design's setup and hold slacks before and after, or also in between with -timing_every. Returns how many cells it removed, counting each place of a block." \
    {
        {-keep {type str required 0 description {Cells to leave as they are, by name or token. A block keeps every cell below it, in every place it has}}}
        {-join_ports {type flag required 0 description {Also remove a cell between two ports, or a port and a constant, and join their nets, as an assign in Verilog does (default: it stays)}}}
        {-timing_every {type int required 0 description {Also time the design and print a row each time about this many cells are gone. Each row costs a timing update (default: only before and after)}}}
        {-no_timing {type flag required 0 description {Don't time the design: the table has only the number of cells and the area}}}
        {-help {type flag required 0 description {Show this usage message and return immediately}}}
    }
