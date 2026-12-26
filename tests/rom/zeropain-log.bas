REM ZeroPain: a read of the zero page from user mode and from SVC mode each leave an entry in the fault log in Boot$Dir
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
OSCLI "ChangeDynamicArea -RamFSSize 2M":OSCLI "RMReInit RamFS"
OSCLI "Set Boot$Dir RAM::RamDisc0.$.Boot"
OSCLI "CDir RAM::RamDisc0.$.Boot"
a%=?0:a%=?1:a%=?&10
SYS "XOS_Write0",0:PRINT
t%=TIME:REPEAT UNTIL TIME>t%+300
f%=OPENIN("RAM::RamDisc0.$.ZeroPain")
IF f%=0 THEN PRINT "FAIL: no fault log":END
n$="Time:|DFAR = 00000000|R0  = |R4  = |Mode USR32|Mode SVC32"
DIM g% 5:FOR i%=0 TO 5:g%?i%=0:NEXT
l$=""
REPEAT
c%=BGET#f%
IF c%<>10 AND c%<>13 THEN IF LEN(l$)<200 THEN l$+=CHR$(c%)
IF c%=10 OR c%=13 OR EOF#f% THEN PROCline:l$=""
UNTIL EOF#f%
CLOSE#f%
FOR i%=0 TO 5:IF g%?i%=0 THEN PRINT "FAIL: log has no '";FNpart(i%);"'":END
NEXT
PRINT "PASS"
END
DEF PROCline
LOCAL i%
FOR i%=0 TO 5:IF INSTR(l$,FNpart(i%)) THEN g%?i%=1
NEXT
ENDPROC
DEF FNpart(i%)
LOCAL a%,s$
s$=n$:FOR a%=1 TO i%:s$=MID$(s$,INSTR(s$,"|")+1):NEXT
IF INSTR(s$,"|") THEN s$=LEFT$(s$,INSTR(s$,"|")-1)
=s$
