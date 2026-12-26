REM The ROM applications: starts the one named in Test$App (edit draw paint help chars) as a Wimp task, with a file to open where it takes one,
REM and polls so that the window is drawn; the test looks at the screen. Edit and Draw open files made on the RAM disc.
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
DIM q% 256,b% 200
a$=FNvar("Test$App")
SYS "Wimp_Initialise",310,&4B534154,"AppTest",0 TO ,me%
R$="RAM::RamDisc0.$."
OSCLI "ChangeDynamicArea -RamFSSize 2M":OSCLI "RMReInit RamFS"
f%=OPENOUT(R$+"hello")
FOR i%=1 TO 12:FOR j%=1 TO LEN("line "+STR$(i%)+" of the Edit test file"):BPUT#f%,ASC(MID$("line "+STR$(i%)+" of the Edit test file",j%,1)):NEXT:BPUT#f%,10:NEXT
CLOSE#f%
SYS "OS_File",18,R$+"hello",&FFF
IF a$="draw" THEN PROCdraw
CASE a$ OF
WHEN "edit":SYS "Wimp_StartTask","Run Resources:$.Apps.!Edit.!Run "+R$+"hello"
WHEN "draw":SYS "Wimp_StartTask","Run Resources:$.Apps.!Draw.!Run "+R$+"tri"
WHEN "paint":SYS "Wimp_StartTask","Run Resources:$.Apps.!Paint.!Run Resources:$.Resources.Paint.Sprites"
WHEN "help":SYS "Wimp_StartTask","Run Resources:$.Apps.!Help.!Run":SYS "Wimp_StartTask","Run Resources:$.Apps.!Chars.!Run"
WHEN "chars":SYS "Wimp_StartTask","Run Resources:$.Apps.!Chars.!Run"
OTHERWISE:PRINT "FAIL: Test$App is ";a$:END
ENDCASE
t%=TIME:REPEAT:SYS "Wimp_Poll",0,q%:UNTIL FALSE
DEF PROCdraw
f%=OPENOUT(R$+"tri")
b%!0=&77617244:b%!4=201:b%!8=0:$(b%+12)="DrTest":b%!24=0:b%!28=0:b%!32=256*300:b%!36=256*300
FOR i%=0 TO 39:BPUT#f%,b%?i%:NEXT
b%!0=2:b%!4=84:b%!8=256*20:b%!12=256*20:b%!16=256*280:b%!20=256*280:b%!24=&FF000000:b%!28=&00FF0000:b%!32=256*4:b%!36=0
b%!40=2:b%!44=256*20:b%!48=256*20:b%!52=8:b%!56=256*280:b%!60=256*20:b%!64=8:b%!68=256*150:b%!72=256*280:b%!76=5:b%!80=0
FOR i%=0 TO 83:BPUT#f%,b%?i%:NEXT
CLOSE#f%
SYS "OS_File",18,R$+"tri",&AFF
ENDPROC
DEF FNvar(v$)
LOCAL b%,n%:DIM b% 256
SYS "XOS_ReadVarVal",v$,b%,255,0,3 TO ,,n%
b%?n%=13:=$b%
