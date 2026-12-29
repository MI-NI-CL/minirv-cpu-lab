set trace_log [open {sum-view.txt} w]
if {[catch {
set traces {TOP.clk TOP.pc[31:0] TOP.instruction[31:0] TOP.minirv_core.operand1[31:0] TOP.minirv_core.operand2[31:0] TOP.minirv_core.sum[31:0] TOP.a0[31:0]}
puts $trace_log [gtkwave::addSignalsFromList $traces]
gtkwave::/Edit/Set_Trace_Max_Hier 1
foreach j {3 4 5 6} {gtkwave::setTraceHighlightFromIndex $j 1}
gtkwave::/Edit/Data_Format/Decimal
gtkwave::/Edit/UnHighlight_All
gtkwave::setZoomRangeTimes 224 246
gtkwave::setMarker 233
puts $trace_log "marker [gtkwave::getMarker]"
} msg]} {puts $trace_log "error $msg"}
close $trace_log
