// opto's SWIG declarations, %include'd into the le_tcl module (TCL_SWIG).
// These take and return plain C types; the procs in tcl/opto.tcl wrap them.
// A function returning int returns 0 on success and 1 on failure, with the
// reason in opto_last_error_cmd(). Cells are tokens, one on each line.
%{
int opto_simplify_cmd(Tcl_Interp *interp, const char *keep, int join_ports, int timing, int every);
const char *opto_last_error_cmd();
const char *opto_last_result_cmd();
%}

// The interpreter that runs the command, to print through: not an argument in Tcl.
%typemap(in, numinputs=0) Tcl_Interp *interp { $1 = interp; }
int opto_simplify_cmd(Tcl_Interp *interp, const char *keep, int join_ports, int timing, int every);
%typemap(in, numinputs=0) Tcl_Interp *interp;
const char *opto_last_error_cmd();
const char *opto_last_result_cmd();
