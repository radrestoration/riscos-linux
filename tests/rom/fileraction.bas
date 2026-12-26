REM Filer_Action (an application made a module by modulewrap): acts as the Filer does, sending it a selection and an operation (copy, move, delete) on the RAM disc.
REM Exits with status 0 if the discs are as they should be, else the number of the first thing that is not.
DIM q% 512
OSCLI "ChangeDynamicArea -RamFSSize 4M":OSCLI "RMReInit RamFS"
SYS "Wimp_Initialise",310,&4B534154,"FATest",0 TO ,me%
ON ERROR rc%=99:PROCquit
R$="RAM::RamDisc0.$."
FOR k%=1 TO 2
d$=STR$(k%):OSCLI "CDir "+R$+"s"+d$:OSCLI "CDir "+R$+"s"+d$+".dir":OSCLI "CDir "+R$+"d"+d$
PROCfile(R$+"s"+d$+".one",4000):PROCfile(R$+"s"+d$+".two",7):PROCfile(R$+"s"+d$+".dir.three",21)
NEXT
rc%=0
REM copy s1 to d1: the files and the directory with its file arrive and are still at the source
PROCop(0,R$+"s1","one two dir",R$+"d1",4)
PROCis(1,R$+"d1.one",1,4000):PROCis(2,R$+"d1.two",1,7):PROCis(3,R$+"d1.dir",2,0):PROCis(4,R$+"d1.dir.three",1,21)
PROCis(5,R$+"s1.one",1,4000):PROCis(6,R$+"s1.dir.three",1,21)
REM move s2 to d2: they arrive and are gone from the source
PROCop(1,R$+"s2","one two dir",R$+"d2",4)
PROCis(7,R$+"d2.one",1,4000):PROCis(8,R$+"d2.dir.three",1,21)
PROCis(9,R$+"s2.one",0,0):PROCis(10,R$+"s2.dir",0,0)
REM delete what is in d1
PROCop(2,R$+"d1","one two dir","",4)
PROCis(11,R$+"d1.one",0,0):PROCis(12,R$+"d1.dir",0,0)
PROCquit
END
DEF PROCquit
QUIT rc%
ENDPROC
DEF PROCis(n%,f$,k%,l%)
LOCAL t%,len%
SYS "OS_File",17,f$ TO t%,,,,len%
IF rc%=0 AND (t%<>k% OR (k%=1 AND len%<>l%)) THEN rc%=n%
ENDPROC
DEF PROCfile(f$,n%):LOCAL f%,i%:f%=OPENOUT(f$):FOR i%=1 TO n%:BPUT#f%,65+(i% MOD 26):NEXT:CLOSE#f%:ENDPROC
DEF PROCop(a%,dir$,names$,dest$,o%)
SYS "Wimp_StartTask","*Filer_Action" TO h%
PROCmsg(&403,dir$,h%)
PROCmsg(&404,names$,h%)
q%!16=&405:q%!20=a%:q%!24=o%:$(q%+28)=dest$:q%?(28+LEN(dest$))=0
q%!0=(28+LEN(dest$)+1+3) AND NOT 3:q%!12=0
SYS "Wimp_SendMessage",17,q%,h%
t%=TIME:REPEAT:SYS "Wimp_Poll",0,q%+256:UNTIL TIME>t%+1000
ENDPROC
DEF PROCmsg(m%,s$,h%)
q%!16=m%:$(q%+20)=s$:q%?(20+LEN(s$))=0:q%!0=(20+LEN(s$)+1+3) AND NOT 3:q%!12=0
SYS "Wimp_SendMessage",17,q%,h%
ENDPROC
