REM SpriteExtend's JPEG plotter: JPEG_PlotFileScaled of a colour and a greyscale JPEG in MODE 28, left on the screen for the test to check
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
d$=FNdir
MODE 28:VDU 23,1,0;0;0;0;
SYS "JPEG_PlotFileScaled",d$+".colour/jpg",100,100,0,0,0
SYS "JPEG_PlotFileScaled",d$+".grey/jpg",400,100,0,0,0
REPEAT:UNTIL FALSE
DEF FNdir
LOCAL p$:p$=FNvar("Test$Dir"):IF p$="" THEN PRINT "FAIL: Test$Dir not set":END
=p$
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
