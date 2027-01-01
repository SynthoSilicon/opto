#pragma once
// Every field of the timing constraints and the power intent that refers to pins,
// nets or cells, as X(class, its name in functions, field). Each is in one of three
// lists, by what taking out a buffer that it names means. A test compares them with
// the schema.

// These say where something happens, as a clock's source or the point of an
// exception: without the cell they would mean something else, so it stays.
#define OPTO_KEEPING_FIELDS(X) \
    X(UpfPowerDomain, upf_power_domain, cells) \
    X(UpfPowerDomain, upf_power_domain, pins) \
    X(UpfPowerDomain, upf_power_domain, excluded_cells) \
    X(UpfPowerDomain, upf_power_domain, excluded_pins) \
    X(UpfIsolation, upf_isolation, cells) \
    X(UpfIsolation, upf_isolation, pins) \
    X(UpfIsolation, upf_isolation, excluded_cells) \
    X(UpfIsolation, upf_isolation, excluded_pins) \
    X(UpfIsolation, upf_isolation, instances) \
    X(UpfLevelShifter, upf_level_shifter, cells) \
    X(UpfLevelShifter, upf_level_shifter, pins) \
    X(UpfLevelShifter, upf_level_shifter, excluded_cells) \
    X(UpfLevelShifter, upf_level_shifter, excluded_pins) \
    X(UpfLevelShifter, upf_level_shifter, instances) \
    X(UpfRetention, upf_retention, cells) \
    X(UpfRetention, upf_retention, pins) \
    X(UpfRetention, upf_retention, excluded_cells) \
    X(UpfRetention, upf_retention, excluded_pins) \
    X(UpfRetention, upf_retention, instances) \
    X(UpfControlSignal, upf_control_signal, net) \
    X(UpfControlSignal, upf_control_signal, pin) \
    X(UpfSupplyConnection, upf_supply_connection, pin_cells) \
    X(UpfSupplyConnection, upf_supply_connection, cells) \
    X(UpfSupplyConnection, upf_supply_connection, excluded_cells) \
    X(UpfPowerSwitch, upf_power_switch, instances) \
    X(UpfCellMapping, upf_cell_mapping, cells) \
    X(UpfCellMapping, upf_cell_mapping, pins) \
    X(UpfPortAttribute, upf_port_attribute, cells) \
    X(UpfPortAttribute, upf_port_attribute, pins) \
    X(UpfPortAttribute, upf_port_attribute, excluded_cells) \
    X(UpfPortAttribute, upf_port_attribute, excluded_pins) \
    X(UpfDesignAttribute, upf_design_attribute, cells) \
    X(UpfDesignAttribute, upf_design_attribute, pins) \
    X(UpfLogicNet, upf_logic_net, nets) \
    X(UpfLogicNet, upf_logic_net, pins) \
    X(StaClock, sta_clock, source_pins) \
    X(StaClock, sta_clock, master_pin) \
    X(StaClockLatency, sta_clock_latency, pins) \
    X(StaClockUncertainty, sta_clock_uncertainty, pins) \
    X(StaPropagatedClock, sta_propagated_clock, pins) \
    X(StaClockSense, sta_clock_sense, pins) \
    X(StaIdealNetwork, sta_ideal_network, pins) \
    X(StaIdealNetwork, sta_ideal_network, nets) \
    X(StaIdealLatency, sta_ideal_latency, pins) \
    X(StaIdealTransition, sta_ideal_transition, pins) \
    X(StaClockGatingCheck, sta_clock_gating_check, pins) \
    X(StaClockGatingCheck, sta_clock_gating_check, cells) \
    X(StaIoDelay, sta_io_delay, pins) \
    X(StaIoDelay, sta_io_delay, reference_pin) \
    X(StaCaseAnalysis, sta_case_analysis, pins) \
    X(StaDisableTiming, sta_disable_timing, pins) \
    X(StaDisableTiming, sta_disable_timing, cells) \
    X(StaDataCheck, sta_data_check, from_pins) \
    X(StaDataCheck, sta_data_check, to_pins) \
    X(StaExceptionPoint, sta_exception_point, pins) \
    X(StaExceptionPoint, sta_exception_point, cells) \
    X(StaExceptionPoint, sta_exception_point, nets)

// These describe the cell or the net itself, as a derate: they go with it.
#define OPTO_GOING_FIELDS(X) \
    X(StaMinPulseWidth, sta_min_pulse_width, pins) \
    X(StaMinPulseWidth, sta_min_pulse_width, cells) \
    X(StaMaxTimeBorrow, sta_max_time_borrow, pins) \
    X(StaMaxTimeBorrow, sta_max_time_borrow, cells) \
    X(StaPortLoad, sta_port_load, nets) \
    X(StaResistance, sta_resistance, nets) \
    X(StaDrvLimit, sta_drv_limit, pins) \
    X(StaDrvLimit, sta_drv_limit, cells) \
    X(StaDerate, sta_derate, pins) \
    X(StaDerate, sta_derate, cells) \
    X(StaDerate, sta_derate, nets) \
    X(StaOperatingConditions, sta_operating_conditions, cells) \
    X(StaWireLoadSetting, sta_wire_load_setting, cells) \
    X(StaVoltageArea, sta_voltage_area, cells) \
    X(StaVoltageException, sta_voltage_exception, instances) \
    X(StaCrosstalkIgnore, sta_crosstalk_ignore, nets) \
    X(StaCrosstalkIgnore, sta_crosstalk_ignore, neighbours) \
    X(StaDelayOverride, sta_delay_override, from) \
    X(StaDelayOverride, sta_delay_override, to) \
    X(StaTransitionOverride, sta_transition_override, pin) \
    X(StaCheckOverride, sta_check_override, from) \
    X(StaCheckOverride, sta_check_override, to)

// These are results of an earlier analysis, which any edit leaves behind.
#define OPTO_RESULT_FIELDS(X) \
    X(StaPath, sta_path, start_pin) \
    X(StaPath, sta_path, end_pin) \
    X(StaClockCheck, sta_clock_check, start_pin) \
    X(StaClockCheck, sta_clock_check, end_pin) \
    X(StaPathStep, sta_path_step, pin) \
    X(StaPathStep, sta_path_step, net) \
    X(StaDelayNeighbour, sta_delay_neighbour, net) \
    X(StaGlitch, sta_glitch, net) \
    X(StaGlitch, sta_glitch, receiver_pin) \
    X(StaNeighbour, sta_neighbour, net) \
    X(StaViolation, sta_violation, pin) \
    X(StaViolation, sta_violation, net)
