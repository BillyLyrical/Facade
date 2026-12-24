/* script.c — trinket Tcl bridge: globals, eval, trinket_signal, bootstrap procs
 *
 * Every widget event is a thin Tcl proc that extracts its value and calls
 * the one C command `trinket_signal`. Keeps widget code free of per-widget
 * C callbacks (the veneer g_object_set_data pattern, minus GObject).
 */

#include "trinket.h"
#include <facade/log.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ── globals (main.c owns the values, we own the storage) ── */

Tcl_Interp *g_interp = NULL;
facade_face_conn_t *g_face = NULL;
uint32_t g_session_id = 0;
int g_suppress_sig = 0;

int trinket_eval(const char *script) {
	if (!g_interp || !script) return -1;
	if (Tcl_EvalEx(g_interp, script, -1, TCL_EVAL_GLOBAL) != TCL_OK) {
		log_error("trinket: eval failed: %s\n  script: %.200s",
		          Tcl_GetStringResult(g_interp), script);
		return -1;
	}
	return 0;
}

int trinket_evalf(const char *fmt, ...) {
	char buf[2048];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	return trinket_eval(buf);
}

/* ── C commands ── */

/* trinket_signal {sid} {sig} {value} — forward a widget event to the app.
 * argc==3 (no value) maps to a NULL payload: buttons send nothing.
 * g_suppress_sig drops the echo from programmatic widget writes. */
static int cmd_signal(ClientData ud, Tcl_Interp *interp, int argc,
                      Tcl_Obj *const argv[]) {
	(void)ud; (void)interp;
	if (argc < 3) return TCL_ERROR;
	if (g_suppress_sig) return TCL_OK;
	int sid;
	if (Tcl_GetIntFromObj(NULL, argv[1], &sid) != TCL_OK) return TCL_ERROR;
	const char *sig = Tcl_GetString(argv[2]);
	const char *value = (argc >= 4) ? Tcl_GetString(argv[3]) : NULL;
	if (!g_face) return TCL_OK;
	int rc = facade_face_send_signal_string(g_face, g_session_id,
	                                        (uint16_t)sid, sig, value);
	log_info("trinket: signal '%s' sid=%d value='%s' rc=%d",
	         sig, sid, value ? value : "", rc);
	return TCL_OK;
}

/* trinket_wm_delete {sid} — user clicked the window X: hide-first, CMD_CLOSE. */
static int cmd_wm_delete(ClientData ud, Tcl_Interp *interp, int argc,
                         Tcl_Obj *const argv[]) {
	(void)ud; (void)interp;
	if (argc < 2) return TCL_ERROR;
	int sid;
	if (Tcl_GetIntFromObj(NULL, argv[1], &sid) != TCL_OK) return TCL_ERROR;
	/* main.c — hide the toplevel + facade_face_close (V4 hide-first). */
	extern void trinket_user_close(uint16_t sid);
	trinket_user_close((uint16_t)sid);
	return TCL_OK;
}

/* ── bootstrap script ── */

static const char *TRINKET_TCL =
/* Entry: keystroke / enter / focusout (send_mode) — hint text never sent. */
"proc trinket_entry_changed {path sid sig} {\n"
"    trinket_signal $sid $sig [$path get]\n"
"}\n"
"proc trinket_entry_enter {path sid sig} {\n"
"    trinket_signal $sid $sig [$path get]\n"
"}\n"
"proc trinket_entry_focus {path sid sig} {\n"
"    set v [$path get]\n"
"    if {[info exists ::trinket_ph($path)] && $v eq $::trinket_ph($path)} {\n"
"        set v \"\"\n"
"    }\n"
"    trinket_signal $sid $sig $v\n"
"}\n"
/* Checkbutton: read its -variable by name. */
"proc trinket_check {path sid sig} {\n"
"    set vn [$path cget -variable]\n"
"    upvar #0 $vn v\n"
"    trinket_signal $sid $sig [expr {[info exists v] && $v ? \"true\" : \"false\"}]\n"
"}\n"
/* Scale/spinbox/combobox: value from the widget itself. */
"proc trinket_scale {path sid sig} {\n"
"    trinket_signal $sid $sig [format %g [$path get]]\n"
"}\n"
"proc trinket_spin {path sid sig} {\n"
"    trinket_signal $sid $sig [format %g [$path get]]\n"
"}\n"
"proc trinket_combo {path sid sig} {\n"
"    trinket_signal $sid $sig [$path current]\n"
"}\n"
/* FilePicker: blocking native chooser, then signal the path. */
"proc trinket_filepick {sid sig mode filter} {\n"
"    if {$filter ne \"\"} {\n"
"        set types [list [list \"Files\" \"*$filter\"] [list \"All files\" *]]\n"
"    } else {\n"
"        set types [list [list \"All files\" *]]\n"
"    }\n"
"    if {$mode == 2} {\n"
"        set path [tk_chooseDirectory]\n"
"    } elseif {$mode == 1} {\n"
"        set path [tk_getSaveFile -filetypes $types]\n"
"    } else {\n"
"        set path [tk_getOpenFile -filetypes $types]\n"
"    }\n"
"    if {$path ne \"\"} { trinket_signal $sid $sig $path }\n"
"}\n"
/* PROMPT_REOPEN modal: returns "ok" or "force". */
"proc trinket_prompt_reopen {text remaining} {\n"
"    set w .trinket_reopen\n"
"    catch {destroy $w}\n"
"    toplevel $w\n"
"    wm title $w \"Keep window open?\"\n"
"    wm attributes $w -topmost 1\n"
"    pack [ttk::label $w.msg -text $text -wraplength 360 -justify left] -padx 12 -pady 12 -fill x\n"
"    if {$remaining == 0} {\n"
"        pack [ttk::label $w.rem -text \"This is the last window.\"] -padx 12 -fill x\n"
"    } else {\n"
"        pack [ttk::label $w.rem -text \"$remaining other window(s) remain.\"] -padx 12 -fill x\n"
"    }\n"
"    set f [ttk::frame $w.f]\n"
"    pack $f -padx 12 -pady 12 -fill x\n"
"    ttk::button $w.f.force -text {Force Close}\n"
"    ttk::button $w.f.ok -text OK\n"
"    $w.f.ok configure -command [list set ::trinket_reopen_result ok]\n"
"    $w.f.force configure -command [list set ::trinket_reopen_result force]\n"
"    pack $w.f.force -side right\n"
"    pack $w.f.ok -side right -padx {0 6}\n"
"    wm protocol $w WM_DELETE_WINDOW [list set ::trinket_reopen_result force]\n"
"    grab $w\n"
"    tkwait variable ::trinket_reopen_result\n"
"    set r $::trinket_reopen_result\n"
"    unset -nocomplain ::trinket_reopen_result\n"
"    destroy $w\n"
"    return $r\n"
"}\n"
/* ScrolledViewport: canvas + scrollbars + inner frame; returns inner frame. */
"proc trinket_scrolled {path} {\n"
"    frame $path\n"
"    canvas $path.c -highlightthickness 0\n"
"    ttk::scrollbar $path.vy -orient vertical -command [list $path.c yview]\n"
"    ttk::scrollbar $path.hx -orient horizontal -command [list $path.c xview]\n"
"    $path.c configure -yscrollcommand [list $path.vy set] \\\n"
"                     -xscrollcommand [list $path.hx set]\n"
"    grid $path.c -row 0 -column 0 -sticky nsew\n"
"    grid $path.vy -row 0 -column 1 -sticky ns\n"
"    grid $path.hx -row 1 -column 0 -sticky ew\n"
"    grid rowconfigure $path 0 -weight 1\n"
"    grid columnconfigure $path 0 -weight 1\n"
"    frame $path.inner\n"
"    $path.c create window 0 0 -anchor nw -window $path.inner -tags inner\n"
"    proc trinket_scrollregion {c} {\n"
"        $c configure -scrollregion [$c bbox all]\n"
"    }\n"
"    bind $path.c <Configure> [list trinket_scrollregion $path.c]\n"
"    bind $path.inner <Configure> [list trinket_scrollregion $path.c]\n"
"    return $path.inner\n"
"}\n"
/* Entry placeholder: gray hint text, cleared on first focus.
 * ttk::entry has NO tag command (Tk 8.6) — the hint is the only text
 * until focus, so it is never the submitted value (trinket_entry_focus
 * also compares against ::trinket_ph). */
"proc trinket_placeholder {path text} {\n"
"    set ::trinket_ph($path) $text\n"
"    set ::trinket_ph_color($path) [$path cget -foreground]\n"
"    $path insert 0 $text\n"
"    $path configure -foreground gray\n"
"    bind $path <FocusIn> [list trinket_ph_in %W]\n"
"    bind $path <FocusOut> [list trinket_ph_out %W]\n"
"}\n"
"proc trinket_ph_in {w} {\n"
"    if {[info exists ::trinket_ph($w)] && [$w get] eq $::trinket_ph($w)} {\n"
"        $w delete 0 end\n"
"        $w configure -foreground $::trinket_ph_color($w)\n"
"    }\n"
"}\n"
"proc trinket_ph_out {w} {\n"
"    if {[info exists ::trinket_ph($w)] && [$w get] eq \"\"} {\n"
"        $w insert 0 $::trinket_ph($w)\n"
"        $w configure -foreground gray\n"
"    }\n"
"}\n"
/* Link: open with the desktop default handler. */
"proc trinket_open {url} {\n"
"    exec xdg-open $url &\n"
"}\n"
/* Expander header: var already toggled by Tk before -command runs.
 * sid=="" skips the signal (initial layout pass). */
"proc trinket_ex_set {header body label sid sig} {\n"
"    set vn [$header cget -variable]\n"
"    upvar #0 $vn x\n"
"    set exp [expr {[info exists x] && $x}]\n"
"    if {$exp} {\n"
"        $header configure -text \"▾ $label\"\n"
"        pack $body -fill both -expand 1 -padx 4 -pady 4\n"
"    } else {\n"
"        $header configure -text \"▸ $label\"\n"
"        pack forget $body\n"
"    }\n"
"    if {$sid ne \"\"} {\n"
"        trinket_signal $sid $sig [expr {$exp ? \"true\" : \"false\"}]\n"
"    }\n"
"}\n"
/* Slider: ttk::scale -command passes the new value; keep the value label
 * in sync. Signal suppression for programmatic sets is C-side. */
"proc trinket_scale_cmd {path lbl sid sig v} {\n"
"    catch {$lbl configure -text [format %g $v]}\n"
"    trinket_signal $sid $sig [format %g $v]\n"
"}\n"
/* Minimal tooltip: classic label bubble on hover. */
"proc trinket_tooltip {path text} {\n"
"    bind $path <Enter> [list trinket_tip_show %W $text]\n"
"    bind $path <Leave> [list trinket_tip_hide]\n"
"}\n"
"proc trinket_tip_show {w text} {\n"
"    set t .trinket_tip\n"
"    catch {destroy $t}\n"
"    toplevel $t -class Tooltip\n"
"    wm overrideredirect $t 1\n"
"    label $t.l -text $text -background \\\n"
"        #ffffe0 -relief solid -borderwidth 1 -padx 4 -pady 2\n"
"    pack $t.l\n"
"    set x [expr {[winfo pointerx $w] + 12}]\n"
"    set y [expr {[winfo pointery $w] + 16}]\n"
"    wm geometry $t +$x+$y\n"
"    raise $t\n"
"}\n"
"proc trinket_tip_hide {} { catch {destroy .trinket_tip} }\n"
/* Markdown edit toggle: ✎ swaps the rendered pane for a plain editor,
 * ✓ re-renders and fires onchange with the new source. */
"proc trinket_md_toggle {fr rnd ed btn sid sig} {\n"
"    if {![info exists ::trinket_md_editing($fr)]} { set ::trinket_md_editing($fr) 0 }\n"
"    if {$::trinket_md_editing($fr)} {\n"
"        set src [$ed get 1.0 end-1c]\n"
"        set ::trinket_md_src($fr) $src\n"
"        trinket_md_render $rnd $src\n"
"        pack forget $ed\n"
"        pack $rnd -fill both -expand 1\n"
"        $btn configure -text {✎}\n"
"        set ::trinket_md_editing($fr) 0\n"
"        if {$sid ne \"\"} { trinket_signal $sid $sig $src }\n"
"    } else {\n"
"        $ed delete 1.0 end\n"
"        $ed insert 1.0 $::trinket_md_src($fr)\n"
"        pack forget $rnd\n"
"        pack $ed -fill both -expand 1\n"
"        $btn configure -text {✓}\n"
"        set ::trinket_md_editing($fr) 1\n"
"    }\n"
"}\n";

void trinket_script_init(void) {
	Tcl_CreateObjCommand(g_interp, "trinket_signal", cmd_signal, NULL, NULL);
	Tcl_CreateObjCommand(g_interp, "trinket_wm_delete", cmd_wm_delete, NULL, NULL);

	if (Tcl_EvalEx(g_interp, TRINKET_TCL, -1, TCL_EVAL_GLOBAL) != TCL_OK) {
		log_error("trinket: Tcl bootstrap failed: %s",
		          Tcl_GetStringResult(g_interp));
	}
	trinket_md_init();
}
