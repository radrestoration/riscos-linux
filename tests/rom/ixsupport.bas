REM IXSupport (the filing system IXFS): create a directory and a file on the host, read back, rename, set type and attributes, copy, a missing file, delete
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
d$=FNvar("Test$Tmp")+".ixsupport"
OSCLI "CDir "+d$
OSCLI "CDir "+d$+".sub"
f%=OPENOUT(d$+".sub.File")
FOR i%=1 TO 5000:BPUT#f%,i% AND 255:NEXT
CLOSE#f%
OSCLI "Rename "+d$+".sub.File "+d$+".sub.Other"
IF FNkind(d$+".sub.File")<>0 THEN PRINT "FAIL: old name still there":END
IF FNkind(d$+".sub.Other")<>1 THEN PRINT "FAIL: renamed file missing":END
f%=OPENIN(d$+".sub.Other")
IF EXT#f%<>5000 THEN PRINT "FAIL: ext ";EXT#f%:END
PTR#f%=4000:a%=BGET#f%:b%=BGET#f%
IF a%<>161 OR b%<>162 THEN PRINT "FAIL: bytes at 4000 ";a%;" ";b%:END
PTR#f%=0:a%=BGET#f%
IF a%<>1 OR PTR#f%<>1 THEN PRINT "FAIL: first byte/PTR ";a%;" ";PTR#f%:END
CLOSE#f%
OSCLI "SetType "+d$+".sub.Other Text"
IF FNtype(d$+".sub.Other")<>&FFF THEN PRINT "FAIL: type ";~FNtype(d$+".sub.Other"):END
IF (FNattr(d$+".sub.Other") AND 3)<>3 THEN PRINT "FAIL: attributes ";~FNattr(d$+".sub.Other"):END
OSCLI "Access "+d$+".sub.Other L"
IF (FNattr(d$+".sub.Other") AND 8)=0 THEN PRINT "FAIL: not locked":END
OSCLI "Access "+d$+".sub.Other WR"
OSCLI "Copy "+d$+".sub.Other "+d$+".sub.Copy ~C"
IF FNkind(d$+".sub.Copy")<>1 THEN PRINT "FAIL: copy missing":END
ON ERROR LOCAL e$=REPORT$
e$="":SYS "OS_File",5,d$+".sub.Missing" TO t%
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
IF t%<>0 THEN PRINT "FAIL: missing file found":END
OSCLI "Delete "+d$+".sub.Other"
OSCLI "Delete "+d$+".sub.Copy"
IF FNkind(d$+".sub.Other")<>0 OR FNkind(d$+".sub.Copy")<>0 THEN PRINT "FAIL: delete":END
OSCLI "Delete "+d$+".sub"
OSCLI "Delete "+d$
PRINT "PASS"
END
DEF FNkind(f$)
LOCAL t%:SYS "OS_File",5,f$ TO t%
=t%
DEF FNtype(f$)
LOCAL t%,l%,e%:SYS "OS_File",5,f$ TO t%,,l%
=(l% >>> 8) AND &FFF
DEF FNattr(f$)
LOCAL t%,a%:SYS "OS_File",5,f$ TO t%,,,,,a%
=a%
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
