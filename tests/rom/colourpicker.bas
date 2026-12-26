REM ColourPicker: ColourPicker_OpenDialogue in the desktop; the dialogue is left open for the test to look at the screen
ON ERROR PRINT "FAIL: ";REPORT$;" at line ";ERL:END
DIM q% 256, blk% 64
SYS "Wimp_Initialise",310,&4B534154,"CPTest",0 TO ,me%
blk%!0=1:blk%!4=0:blk%!8=200:blk%!12=-2000:blk%!16=2000:blk%!20=700:blk%!24=0:blk%!28=0
blk%!32=&0080FF20:blk%!36=0
SYS "ColourPicker_OpenDialogue",0,blk%
REPEAT
SYS "Wimp_Poll",0,q%
UNTIL FALSE
