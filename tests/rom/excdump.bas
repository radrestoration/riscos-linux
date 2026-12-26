REM Debugger's exception dump: a data abort with Debugger$DumpOptions set writes a raw and an annotated dump (ExcAnnotateAll, its C part)
OSCLI "ChangeDynamicArea -RamFSSize 1M"
OSCLI "RMReInit RamFS"
OSCLI "Set Debugger$DumpOptions -file raw,annotated"
OSCLI "Set Debugger$RawFile RAM::RamDisc0.$.Raw"
OSCLI "Set Debugger$AnnotatedFile RAM::RamDisc0.$.Ann"
ON ERROR GOTO 100
?&F0000000=1
PRINT "FAIL: no abort":END
100 ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
PRINT "abort: ";REPORT$
SYS "OS_File",17,"RAM::RamDisc0.$.Raw" TO t%,,,,rl%
SYS "OS_File",17,"RAM::RamDisc0.$.Ann" TO u%,,,,al%
PRINT "raw ";t%;" ";rl%;" annotated ";u%;" ";al%
IF t%<>1 OR u%<>1 OR rl%=0 OR al%=0 THEN PRINT "FAIL: no dump":END
f%=OPENIN("RAM::RamDisc0.$.Ann"):n%=0:eb%=0:r0%=0
REPEAT:l$=GET$#f%:IF n%<4 THEN PRINT l$
IF LEFT$(l$,12)="Error block:" THEN eb%=1
IF LEFT$(l$,5)="R0 = " THEN r0%=1
n%+=1:UNTIL EOF#f%:CLOSE#f%
IF eb%=0 OR r0%=0 THEN PRINT "FAIL: the annotated dump lacks the error block or the registers":END
PRINT "PASS"
