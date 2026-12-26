REM SpriteExtend's JPEG plotter: JPEG_PlotFileScaled of a colour and a greyscale JPEG in MODE 28; pixels read back with OS_ReadPoint
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
d$=FNdir
MODE 28:VDU 23,1,0;0;0;0;
SYS "JPEG_PlotFileScaled",d$+".colour/jpg",100,100,0,0,0
SYS "JPEG_PlotFileScaled",d$+".grey/jpg",400,100,0,0,0
s$=""
FOR k%=0 TO 1:FOR y%=1 TO 5:FOR x%=1 TO 5
SYS "OS_ReadPoint",100+k%*300+x%*128/6,100+y%*96/6 TO ,,,c%
s$+=STR$~(c%)+" "
NEXT:NEXT:NEXT
MODE 28
PRINT s$
END
DEF FNdir
LOCAL p$:p$=FNvar("Test$Dir"):IF p$="" THEN PRINT "FAIL: Test$Dir not set":END
=p$
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
