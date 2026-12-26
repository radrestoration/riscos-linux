REM ZeroPain: reads of the zero page give its marker text instead of a fault; again after the module is restarted
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
m$="!!!!NULL.POINTER.DEREFERENCE!!!!"
PROCread("first")
OSCLI "RMReInit ZeroPain"
PROCread("again")
PRINT "PASS"
END
DEF PROCread(w$)
LOCAL s$,i%
s$="":FOR i%=0 TO 47:s$+=CHR$(?i%):NEXT
PRINT w$;" ";RIGHT$(s$,32)
FOR i%=1 TO 16:IF ASC(MID$(s$,i%,1))<>&FD THEN PRINT "FAIL: byte ";i%-1;" is &";~ASC(MID$(s$,i%,1)):END
NEXT
IF RIGHT$(s$,32)<>m$ THEN PRINT "FAIL: no marker (";w$;")":END
ENDPROC
