REM ZeroPain: a read of the zero page from user mode and from SVC mode each leave an entry in the fault log in Boot$Dir.
REM Every entry is checked: the 3 user mode entries in full and each SVC mode one by its DFAR and mode line (the code and registers of those are the
REM Kernel's, at other addresses in another ROM); times, the program's name and ROM addresses (20xxxxxx) are masked. The check value is RISC OS 5.31-49's.
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
OSCLI "ChangeDynamicArea -RamFSSize 2M":OSCLI "RMReInit RamFS"
OSCLI "Set Boot$Dir RAM::RamDisc0.$.Boot"
OSCLI "CDir RAM::RamDisc0.$.Boot"
a%=?0:a%=?1:a%=?&10
SYS "XOS_Write0",0:PRINT
t%=TIME:REPEAT UNTIL TIME>t%+300
f%=OPENIN("RAM::RamDisc0.$.ZeroPain")
IF f%=0 THEN PRINT "FAIL: no fault log":END
DIM e$(400)
h%=0:n%=0:ne%=0:us%=0:sv%=0:l$=""
REPEAT
c%=BGET#f%
IF c%<>10 AND c%<>13 THEN IF LEN(l$)<200 THEN l$+=CHR$(c%)
IF c%=10 OR c%=13 OR EOF#f% THEN IF l$<>"" THEN PROCline
IF c%=10 OR c%=13 OR EOF#f% THEN l$=""
UNTIL EOF#f%
CLOSE#f%
PROCflush
IF ne%<>52 OR us%<>3 OR sv%<>49 THEN PRINT "FAIL: ";ne%;" entries, ";us%;" user, ";sv%;" SVC (wanted 52, 3, 49)":END
IF h%<>&51E509 THEN PRINT "FAIL: log check value &";~h%:END
PRINT "PASS"
END
DEF PROCline
IF LEFT$(l$,5)="Time:" THEN PROCflush:ENDPROC
IF LEFT$(l$,17)="Last app to start" THEN ENDPROC
e$(n%)=l$:n%+=1
ENDPROC
DEF PROCflush
LOCAL i%,u%
IF n%=0 THEN ENDPROC
ne%+=1:u%=FALSE
FOR i%=0 TO n%-1:IF INSTR(e$(i%),"Mode USR32") THEN u%=TRUE
NEXT
IF u% THEN us%+=1 ELSE sv%+=1
FOR i%=0 TO n%-1
IF u% OR LEFT$(e$(i%),4)="DFAR" THEN PROChash(FNmask(e$(i%)))
NEXT
n%=0
ENDPROC
DEF FNmask(s$)
LOCAL i%,o$,j%,ok%
REM a branch word holds an offset to a ROM address: not compared
IF MID$(s$,9,3)=" : " AND MID$(s$,20,3)=" : " AND MID$(s$,23,1)="B" THEN s$=LEFT$(s$,11)+"WORD"+MID$(s$,20)
o$="":i%=1
WHILE i%<=LEN(s$)
ok%=FALSE
IF MID$(s$,i%,2)="20" AND i%+7<=LEN(s$) THEN
ok%=TRUE
FOR j%=2 TO 7:IF INSTR("0123456789abcdefABCDEF",MID$(s$,i%+j%,1))=0 THEN ok%=FALSE
NEXT
IF i%>1 THEN IF INSTR("0123456789abcdefABCDEF",MID$(s$,i%-1,1))>0 THEN ok%=FALSE
IF i%+8<=LEN(s$) THEN IF INSTR("0123456789abcdefABCDEF",MID$(s$,i%+8,1))>0 THEN ok%=FALSE
ENDIF
IF ok% THEN o$+="ADDR":i%+=8 ELSE o$+=MID$(s$,i%,1):i%+=1
ENDWHILE
=o$
DEF PROChash(s$)
LOCAL i%
FOR i%=1 TO LEN(s$):h%=(h%*31+ASC(MID$(s$,i%,1))) AND &FFFFFF:NEXT
h%=(h%*31+10) AND &FFFFFF
ENDPROC
