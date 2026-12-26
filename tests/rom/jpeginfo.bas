REM SpriteExtend's JPEG decoder: JPEG_FileInfo on a colour and a greyscale JPEG, then JPEG_Info on one in memory
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
d$=FNdir
PROCinfo(d$+".colour/jpg",64,48,0)
PROCinfo(d$+".grey/jpg",40,30,1)
f%=OPENIN(d$+".colour/jpg"):n%=EXT#f%:DIM b% n%
FOR i%=0 TO n%-1:b%?i%=BGET#f%:NEXT:CLOSE#f%
SYS "JPEG_Info",1,b%,n% TO r0%,,w%,h%
PRINT "memory ";w%;"x";h%;" flags ";~r0%
IF w%<>64 OR h%<>48 THEN PRINT "FAIL: JPEG_Info size":END
PRINT "PASS"
END
DEF PROCinfo(f$,ww%,hh%,grey%)
LOCAL r0%,w%,h%,xd%,yd%,ws%
SYS "JPEG_FileInfo",1,f$ TO r0%,,w%,h%,xd%,yd%,ws%
PRINT f$;" ";w%;"x";h%;" flags ";~r0%;" density ";xd%;",";yd%;" workspace ";ws%
IF w%<>ww% OR h%<>hh% THEN PRINT "FAIL: size of ";f$:END
IF (r0% AND 1)<>grey% THEN PRINT "FAIL: greyscale flag of ";f$:END
ENDPROC
DEF FNdir
LOCAL p$:p$=FNvar("Test$Dir"):IF p$="" THEN PRINT "FAIL: Test$Dir not set":END
=p$
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
