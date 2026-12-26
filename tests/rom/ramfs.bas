REM RamFS (FileCore on the RAM disc): make it 2MB, write a directory and a file, read it back, rename, delete, lock
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
OSCLI "ChangeDynamicArea -RamFSSize 2M"
OSCLI "RMReInit RamFS"
OSCLI "CDir RAM::RamDisc0.$.Dir"
f%=OPENOUT("RAM::RamDisc0.$.Dir.File")
FOR i%=1 TO 3000:BPUT#f%,i% AND 255:NEXT
PRINT#f%,"end of file":CLOSE#f%
OSCLI "Rename RAM::RamDisc0.$.Dir.File RAM::RamDisc0.$.Dir.Other"
SYS "OS_File",17,"RAM::RamDisc0.$.Dir.Other" TO t%,,,,len%
IF t%<>1 THEN PRINT "FAIL: renamed file not found":END
f%=OPENIN("RAM::RamDisc0.$.Dir.Other")
a%=BGET#f%:b%=BGET#f%:e%=EXT#f%
PTR#f%=2999:c%=BGET#f%
INPUT#f%,s$
CLOSE#f%
PRINT "length ";len%;" ext ";e%;" bytes ";a%;" ";b%;" ";c%;" string ";s$
IF len%<>3013 OR e%<>3013 OR a%<>1 OR b%<>2 OR c%<>184 OR s$<>"end of file" THEN PRINT "FAIL: contents":END
OSCLI "Delete RAM::RamDisc0.$.Dir.Other"
SYS "OS_File",17,"RAM::RamDisc0.$.Dir.Other" TO t%
IF t%<>0 THEN PRINT "FAIL: not deleted":END
OSCLI "Access RAM::RamDisc0.$.Dir L"
SYS "OS_File",17,"RAM::RamDisc0.$.Dir" TO t%,,,,,attr%
IF t%<>2 OR (attr% AND 8)=0 THEN PRINT "FAIL: directory not locked (";t%;" ";~attr%;")":END
PRINT "PASS"
