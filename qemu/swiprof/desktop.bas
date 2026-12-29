REM swiprof: a desktop session to profile (qemu/swiprof/README.md).
REM Runs as a Wimp task under bin/rol-run -d. Each phase zeroes the
REM profile, does its work, redraws the whole screen R% times and writes a
REM snapshot (OUT.<phase>): 1 idle, 2 Filer windows, 3 !Draw with
REM DrawTutor's Map and Sign, 4 !Paint with LakeView, 5 !Edit with
REM GPL-2.0, 6 everything open, redrawn again, 7 a large window of its
REM own showing Map and Sign with DrawFile_Render (as !Draw shows a
REM document filling its window). Then the module list ("modules").
REM SYS "OS_ReadMonotonicTime","PROF",n: 1 zero, 3 snapshot r2.
ON ERROR e%=OPENOUT("error"):BPUT#e%,REPORT$+" at line "+STR$ERL:CLOSE#e%:END
DIM blk% 256,ml% 4,mx% 24,wb% 100
ml%!0=0
SYS "Wimp_Initialise",310,&4B534154,"swiprof",ml% TO ,me%
P%=&464F5250:R%=10
d$="<Boot$Dir>.^"
t$=d$+".Documents.UserGuide.DrawTutor."
PROCwait(300)
PROCphase(1,"")
PROCphase(2,"Filer_OpenDir "+d$+"|Filer_OpenDir "+d$+".Apps|Filer_OpenDir "+d$+".Documents.UserGuide.DrawTutor")
PROCphase(3,"Filer_Run "+t$+"Map|Filer_Run "+t$+"Sign")
PROCphase(4,"Filer_Run "+t$+"LakeView")
PROCphase(5,"Filer_Run "+d$+".Documents.Licences.GPL-2_0")
PROCphase(6,"")
PROCload(t$+"Map",map%,mapn%):PROCload(t$+"Sign",sign%,signn%)
PROCphase(7,"")
PROCmodules
SYS "Wimp_CloseDown",me%,&4B534154
END

DEF PROCphase(n%,c$)
LOCAL i%,j%
SYS "OS_ReadMonotonicTime",P%,1
WHILE c$<>""
  j%=INSTR(c$,"|"):IF j%=0 THEN j%=LEN(c$)+1
  OSCLI LEFT$(c$,j%-1):c$=MID$(c$,j%+1)
ENDWHILE
REM let the programs start and draw
IF n%=7 THEN PROCopen
IF n%>1 AND n%<6 THEN PROCwait(800) ELSE PROCwait(200)
FOR i%=1 TO R%
  SYS "Wimp_ForceRedraw",-1,-8192,-8192,8192,8192
  PROCwait(100)
NEXT
SYS "OS_ReadMonotonicTime",P%,3,n%
REM a screenshot of each phase (rol-run's *TBShot: FILE-n.png)
SYS "XOS_CLI","TBShot"
ENDPROC

DEF PROCwait(cs%)
LOCAL t%,e%,r%
SYS "OS_ReadMonotonicTime" TO t%
e%=t%+cs%
REPEAT
  SYS "Wimp_PollIdle",0,blk%,e% TO r%
  IF r%=1 THEN PROCredraw
  IF r%=2 THEN SYS "Wimp_OpenWindow",,blk%
  IF r%=17 OR r%=18 THEN IF blk%!16=0 THEN END
  SYS "OS_ReadMonotonicTime" TO t%
UNTIL t%-e%>=0
ENDPROC

DEF PROCmodules
LOCAL o%,m%,k%,b%,f%,t$
o%=OPENOUT("modules")
m%=0:k%=0
REPEAT
  SYS "XOS_Module",12,m%,k% TO ,m%,k%,b%,w%;f%
  IF (f% AND 1)=0 THEN
    SYS "XOS_GenerateError",b%+b%!&10 TO t$
    BPUT#o%,STR$~b%+CHR$9+STR$~(b%!-4)+CHR$9+t$
    REM its workspace (an RMA block: SpriteExtend compiles code into it)
    IF w%>=&24000000 AND w%<&30000000 THEN BPUT#o%,STR$~w%+CHR$9+STR$~(w%!-4)+CHR$9+t$+" workspace"
  ENDIF
UNTIL f% AND 1
CLOSE#o%
ENDPROC

DEF PROCload(f$,RETURN a%,RETURN n%)
LOCAL o%,t%
SYS "OS_File",17,f$ TO o%,,,,n%
DIM a% n%
SYS "OS_File",16,f$,a%,0
ENDPROC

DEF PROCopen
wb%!0=40:wb%!4=40:wb%!8=2000:wb%!12=1440
wb%!16=0:wb%!20=0:wb%!24=-1:wb%!28=&87000002
wb%!32=&01020707:wb%!36=&000C0103
wb%!40=0:wb%!44=-1400:wb%!48=1960:wb%!52=0
wb%!56=&3D:wb%!60=0:wb%!64=1:wb%!68=0
$(wb%+72)="swiprof":wb%!84=0
SYS "Wimp_CreateWindow",,wb% TO w%
blk%!0=w%:SYS "Wimp_GetWindowState",,blk%
blk%!28=-1:SYS "Wimp_OpenWindow",,blk%
ENDPROC

DEF PROCredraw
LOCAL more%,ox%,oy%
SYS "Wimp_RedrawWindow",,blk% TO more%
ox%=blk%!4-blk%!20:oy%=blk%!16-blk%!24
WHILE more%
  mx%!0=&10000:mx%!4=0:mx%!8=0:mx%!12=&10000
  mx%!16=ox%*256:mx%!20=(oy%-1400)*256
  SYS "XDrawFile_Render",0,map%,mapn%,mx%,0
  mx%!16=(ox%+1000)*256
  SYS "XDrawFile_Render",0,sign%,signn%,mx%,0
  SYS "Wimp_GetRectangle",,blk% TO more%
ENDWHILE
ENDPROC
