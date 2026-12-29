set trace_log [open {uart-view.txt} w]
if {[catch {
set traces {TOP.clk TOP.instruction[31:0] TOP.data_write TOP.commit TOP.data_addr[31:0] TOP.data_wdata[31:0] TOP.data_wmask[3:0] TOP.data_fault}
puts $trace_log [gtkwave::addSignalsFromList $traces]
gtkwave::/Edit/Set_Trace_Max_Hier 1
gtkwave::setTraceHighlightFromIndex 6 1
gtkwave::/Edit/Data_Format/Binary
gtkwave::/Edit/UnHighlight_All
gtkwave::setZoomRangeTimes 24 46
gtkwave::setMarker 35
puts $trace_log "marker [gtkwave::getMarker]"
} msg]} {puts $trace_log "error $msg"}
close $trace_log
