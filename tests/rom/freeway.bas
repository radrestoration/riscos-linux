REM Freeway in ROM form: restart it several times (it fails to start if the host's UDP ports 32770/32771 are held), then make the system use the RMA
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
FOR i%=1 TO 4
SYS "XOS_CLI","RMReInit Freeway" TO e%;f%
IF f% AND 1 THEN PRINT "init ";i%;" error ";$(e%+4)
NEXT
SYS "XOS_CLI","Help Freeway" TO e%;f%
IF f% AND 1 THEN PRINT "help error ";$(e%+4)
FOR i%=1 TO 20:SYS "OS_Module",6,0,0,3000 TO ,,p%:SYS "OS_Module",7,0,p%:NEXT
SYS "XOS_CLI","RMReInit Freeway" TO e%;f%
PRINT "PASS"
