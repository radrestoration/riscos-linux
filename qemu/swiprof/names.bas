REM swiprof: names for the SWIs in a profile, and the module list, from
REM inside RISC OS (qemu/swiprof/report.sh runs it).
REM In: swis (one hex SWI number a line). Out: swinames (number, name),
REM modules (base, size, title).
DIM n% 255
i%=OPENIN("swis")
o%=OPENOUT("swinames")
WHILE NOT EOF#i%
  l$=GET$#i%
  IF l$<>"" THEN
    s%=EVAL("&"+l$)
    SYS "XOS_SWINumberToString",s%,n%,255 TO ;f%
    IF f% AND 1 THEN m$="?" ELSE SYS "XOS_GenerateError",n% TO m$
    BPUT#o%,l$+CHR$9+m$
  ENDIF
ENDWHILE
CLOSE#i%:CLOSE#o%
o%=OPENOUT("modules")
m%=0:k%=0
REPEAT
  SYS "XOS_Module",12,m%,k% TO ,m%,k%,b%,w%;f%
  IF (f% AND 1)=0 THEN
    t%=b%!&10:sz%=b%!-4
    SYS "XOS_GenerateError",b%+t% TO t$
    BPUT#o%,STR$~b%+CHR$9+STR$~sz%+CHR$9+t$
    REM its workspace (an RMA block: SpriteExtend compiles code into it)
    IF w%>=&24000000 AND w%<&30000000 THEN BPUT#o%,STR$~w%+CHR$9+STR$~(w%!-4)+CHR$9+t$+" workspace"
  ENDIF
UNTIL f% AND 1
CLOSE#o%
