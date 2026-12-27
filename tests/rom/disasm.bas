REM Debugger_Disassemble on 600 instruction words (VFP and ASIMD go to the C disassembler, the rest to the assembler's),
REM compared with disasm/txt (made by this program with Test$Write set, on RISC OS 5.31-49).
REM Test$File, Test$Seed and Test$Words (default disasm, 12345, 600) pick another sample and its file
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
d$=FNvar("Test$Dir"):IF d$="" THEN PRINT "FAIL: Test$Dir not set":END
write%=FNvar("Test$Write")<>""
f$=FNvar("Test$File"):IF f$="" THEN f$="disasm"
seed%=VAL(FNvar("Test$Seed")):IF seed%=0 THEN seed%=12345
w%=VAL(FNvar("Test$Words")):IF w%=0 THEN w%=600
IF write% THEN g%=OPENOUT(d$+"."+f$+"/txt") ELSE g%=OPENIN(d$+"."+f$+"/txt")
bad%=0
FOR n%=0 TO w%-1
 seed%=seed% EOR (seed% << 13)
 seed%=seed% EOR (seed% >>> 17)
 seed%=seed% EOR (seed% << 5)
 r%=seed%
 CASE n% MOD 6 OF
  WHEN 0: i%=&EE000000 OR (r% AND &00FFFFFF)
  WHEN 1: i%=&F2000000 OR (r% AND &00FFFFFF)
  WHEN 2: i%=&F4000000 OR (r% AND &00FFFFFF)
  WHEN 3: i%=&ED000000 OR (r% AND &00FFFFFF)
  WHEN 4: i%=&F3000000 OR (r% AND &00FFFFFF)
  OTHERWISE: i%=r%
 ENDCASE
 SYS "Debugger_Disassemble",i%,&8000 TO ,s%
 l$=STR$~(i%)+" "+FNstr(s%)
 IF write% THEN BPUT#g%,l$ ELSE e$=GET$#g%:IF e$<>l$ THEN bad%+=1:IF bad%<=5 THEN PRINT "got:    ";l$:PRINT "wanted: ";e$
NEXT
CLOSE#g%
IF write% THEN PRINT "written":END
IF bad% THEN PRINT "FAIL: ";bad%;" of ";w%;" differ":END
PRINT "PASS"
END
DEF FNstr(p%):LOCAL s$:WHILE ?p%:s$+=CHR$?p%:p%+=1:ENDWHILE:=s$
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
