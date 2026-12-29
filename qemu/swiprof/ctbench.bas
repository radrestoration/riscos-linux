REM swiprof: time a few common ColourTrans calls (the ROM module, or the
REM C one loaded in its place with bin/rol-run -m). Prints microseconds
REM per call; "SWI" is the cost of a trivial SWI from this loop.
n$="ReturnColourNumber,ReturnGCOL,SetGCOL,SetFontColours,SelectTable,GenerateTable,"
N%=VAL(FNarg)
IF N%<=0 THEN N%=20000
DIM tab% 1024,pal% 64
FOR i%=0 TO 15:g%=i%*17:pal%!(i%*4)=(g%<<24) OR (g%<<16) OR (g%<<8):NEXT
DIM s%(6)
s%(0)=&42
FOR i%=1 TO 6:SYS "OS_SWINumberFromString",,"ColourTrans_"+MID$(n$,FNo(i%),FNl(i%)) TO s%(i%):NEXT
PROCt("SWI (OS_ReadMonotonicTime)",0)
PROCt("ReturnColourNumber",1)
PROCt("ReturnGCOL",2)
PROCt("SetGCOL",3)
PROCt("SetFontColours",4)
PROCt("SelectTable (4bpp -> screen)",5)
PROCt("GenerateTable (4bpp -> screen)",6)
END

DEF PROCt(n$,w%)
LOCAL i%,t0%,t1%,c%,m%
c%=N%:IF w%>=4 THEN c%=N% DIV 4
SYS "OS_ReadMonotonicTime" TO t0%
FOR i%=1 TO c%
  CASE w% OF
  WHEN 0:SYS s%(0)
  WHEN 1:SYS s%(1),(i% AND &FFFFFF)<<8
  WHEN 2:SYS s%(2),(i% AND &FFFFFF)<<8
  WHEN 3:SYS s%(3),(i% AND &FFFFFF)<<8,,,0,0
  WHEN 4:SYS s%(4),0,&FFFFFF00,(i% AND &FFFF)<<8,14
  WHEN 5:SYS s%(5),12,pal%,-1,-1,tab%,0
  WHEN 6:SYS s%(6),12,pal%,-1,-1,tab%,0
  ENDCASE
NEXT
SYS "OS_ReadMonotonicTime" TO t1%
PRINT n$;TAB(34);(t1%-t0%)*10000/c%;" us/call (";c%;" calls)"
ENDPROC

DEF FNo(k%)
LOCAL p%,j%
p%=1:FOR j%=2 TO k%:p%=INSTR(n$,",",p%)+1:NEXT
=p%
DEF FNl(k%)=INSTR(n$,",",FNo(k%))-FNo(k%)

DEF FNarg
LOCAL a$,p%
SYS "OS_GetEnv" TO a$
p%=INSTR(a$," -quit ")
IF p% THEN a$=MID$(a$,p%+7):p%=INSTR(a$," "):IF p% THEN =MID$(a$,p%+1)
=""
