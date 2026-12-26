REM ScreenModes: load a monitor description file (the MDF parser, the timing tables) and save it back (SaveModeFile)
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
OSCLI "ChangeDynamicArea -RamFSSize 1M"
OSCLI "RMReInit RamFS"
f%=OPENOUT("RAM::RamDisc0.$.MDF")
PROCw("file_format: 1"):PROCw("monitor_title: Test Monitor")
PROCw("startmode"):PROCw("x_res: 640"):PROCw("y_res: 480"):PROCw("h_timings: 96,48,0,640,0,16")
PROCw("v_timings: 2,33,0,480,0,10"):PROCw("pixel_rate: 25175"):PROCw("sync_pol: 0"):PROCw("external_clock: 0")
PROCw("mode_name: TestVGA"):PROCw("endmode")
PROCw("startmode"):PROCw("x_res: 800"):PROCw("y_res: 600"):PROCw("h_timings: 128,88,0,800,0,40")
PROCw("v_timings: 4,23,0,600,0,1"):PROCw("pixel_rate: 40000"):PROCw("sync_pol: 3"):PROCw("external_clock: 0")
PROCw("mode_name: TestSVGA"):PROCw("endmode")
CLOSE#f%
OSCLI "LoadModeFile RAM::RamDisc0.$.MDF"
OSCLI "SaveModeFile RAM::RamDisc0.$.Saved"
f%=OPENIN("RAM::RamDisc0.$.Saved")
n%=0:REPEAT
 l$=GET$#f%
 IF INSTR(l$,"monitor_title:") OR INSTR(l$,"x_res:") OR INSTR(l$,"_timings:") OR INSTR(l$,"pixel_rate:") OR INSTR(l$,"mode_name:") THEN PRINT l$
 IF INSTR(l$,"mode_name:TestVGA") OR INSTR(l$,"mode_name:TestSVGA") OR INSTR(l$,"h_timings:128,88,0,800,0,40") OR INSTR(l$,"v_timings:2,33,0,480,0,10") THEN n%+=1
UNTIL EOF#f%
CLOSE#f%
IF n%<>4 THEN PRINT "FAIL: the saved file lacks the loaded modes (";n%;" of 4)":END
PRINT "PASS"
END
DEF PROCw(s$):BPUT#f%,s$:ENDPROC
