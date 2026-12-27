REM DOSFS (image filing for FAT discs): on a FAT image Test$Dos (file type &FC8) read a file the host put there, create, write and read back a file,
REM rename it, make a directory, list it, a missing file, delete, and the directory
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
d$=FNvar("Test$Dos")
f%=OPENIN(d$+".HELLO/TXT")
IF f%=0 THEN PRINT "FAIL: host file missing":END
IF EXT#f%<>10 THEN PRINT "FAIL: host file ext ";EXT#f%:END
a$="":FOR i%=1 TO 9:a$=a$+CHR$(BGET#f%):NEXT
CLOSE#f%
IF a$<>"hello dos" THEN PRINT "FAIL: host file text ";a$:END
OSCLI "CDir "+d$+".SUB"
f%=OPENOUT(d$+".SUB.DATA/BIN")
FOR i%=1 TO 9000:BPUT#f%,(i%*7) AND 255:NEXT
CLOSE#f%
f%=OPENIN(d$+".SUB.DATA/BIN")
IF EXT#f%<>9000 THEN PRINT "FAIL: ext ";EXT#f%:END
FOR i%=1 TO 9000
  IF BGET#f%<>((i%*7) AND 255) THEN PRINT "FAIL: byte ";i%:CLOSE#f%:END
NEXT
CLOSE#f%
OSCLI "Rename "+d$+".SUB.DATA/BIN "+d$+".SUB.MORE/BIN"
IF FNkind(d$+".SUB.DATA/BIN")<>0 THEN PRINT "FAIL: old name still there":END
IF FNkind(d$+".SUB.MORE/BIN")<>1 THEN PRINT "FAIL: renamed file missing":END
IF FNkind(d$+".SUB")<>2 THEN PRINT "FAIL: directory missing":END
n%=0:o%=0:DIM b% 256
REPEAT
  SYS "OS_GBPB",9,d$+".SUB",b%,1,o%,256,0 TO ,,,c%,o%
  n%+=c%
UNTIL o%=-1
IF n%<>1 THEN PRINT "FAIL: directory has ";n%;" entries":END
ON ERROR LOCAL e$=REPORT$
e$="":SYS "OS_File",5,d$+".NOSUCH" TO t%
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
IF t%<>0 THEN PRINT "FAIL: missing file found":END
OSCLI "Delete "+d$+".SUB.MORE/BIN"
OSCLI "Delete "+d$+".SUB"
IF FNkind(d$+".SUB")<>0 THEN PRINT "FAIL: delete":END
PRINT "PASS"
END
DEF FNkind(f$)
LOCAL t%:SYS "OS_File",5,f$ TO t%
=t%
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
