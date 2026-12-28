REM resolver: the Resolver module (modules/Resolver), which hands lookups
REM to Linux's rol-resolvd. Run with rol-resolvd going: localhost both
REM ways, a name that can't exist (.invalid, RFC 6761), GetHost polled
REM until it answers, the cache, *ResolverConfig, the SWI names and the
REM errors. With ResolverTest$Mode "none" (RISC_OS_ResolverTest_Mode=none),
REM rol-resolvd isn't running: the lookups must fail with an error.
REM Prints "resolver ok" if all is well.
REM
REM Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).
ON ERROR PRINT "error: ";REPORT$;" (line ";ERL;")":END
DIM b% 256
bad%=0
mode$=FNvar("ResolverTest$Mode")
SYS "OS_Module",18,"Resolver" TO ,,,base%
help$="":p%=base%+base%!20:WHILE ?p%<>0 AND LEN(help$)<250:help$+=CHR$?p%:p%+=1:ENDWHILE
IF INSTR(help$,"by Linux")=0 THEN PROCfail("the Resolver isn't this one: "+help$)
SYS "OS_SWINumberToString",&46000,b%,256:IF FNz(b%)<>"Resolver_GetHostByName" THEN PROCfail("&46000 is "+FNz(b%))
SYS "OS_SWINumberToString",&46001,b%,256:IF FNz(b%)<>"Resolver_GetHost" THEN PROCfail("&46001 is "+FNz(b%))
IF mode$="none" THEN
  e$=FNerr("localhost")
  IF INSTR(e$,"No DNS service configured")=0 THEN PROCfail("no rol-resolvd: "+e$)
  SYS "XResolver_GetHost","localhost" TO r0%;f%
  IF (f% AND 1)=0 THEN PROCfail("no rol-resolvd: GetHost gave "+STR$r0%)
  PROCend
ENDIF
REM localhost, waiting
SYS "Resolver_GetHostByName",0,"localhost" TO r0%,h%
IF r0%<>0 OR h%=0 THEN PROCfail("localhost: R0="+STR$r0%+" R1="+STR$~h%) ELSE PROChost("localhost",h%,"127.0.0.1")
REM the same answer again (the cache): the same block
SYS "Resolver_GetHostByName",0,"LocalHost" TO r0%,h2%
IF h2%<>h% THEN PROCfail("LocalHost again: another block (&"+STR$~h2%+", &"+STR$~h%+")")
REM *ResolverConfig forgets it: a new lookup
OSCLI "ResolverConfig"
SYS "Resolver_GetHostByName",0,"localhost" TO r0%,h%
IF r0%<>0 OR h%=0 THEN PROCfail("localhost after ResolverConfig: R0="+STR$r0%)
REM no such name: R1=0 and ENOENT (2), or ETIMEDOUT (60) where Linux can't
REM reach a name server
SYS "Resolver_GetHostByName",0,"no-such-host.invalid" TO r0%,h%
IF h%<>0 OR (r0%<>2 AND r0%<>60) THEN PROCfail("no-such-host.invalid: R0="+STR$r0%+" R1="+STR$~h%)
REM GetHost: EINPROGRESS (36) until the answer, never waiting
OSCLI "ResolverConfig"
PROCgethost("localhost")
IF r0%<>0 OR h%=0 THEN PROCfail("GetHost localhost: R0="+STR$r0%+" after "+STR$n%+" calls") ELSE PROChost("localhost",h%,"127.0.0.1")
PROCgethost("another-no-such-host.invalid")
IF h%<>0 OR (r0%<>2 AND r0%<>60) THEN PROCfail("GetHost no such host: R0="+STR$r0%)
REM a dotted address: looked up the other way, the address kept
SYS "Resolver_GetHostByName",0,"127.0.0.1" TO r0%,h%
IF r0%<>0 OR h%=0 THEN PROCfail("127.0.0.1: R0="+STR$r0%) ELSE PROChost("",h%,"127.0.0.1")
IF h%<>0 THEN IF INSTR(FNz(!h%),"localhost")=0 THEN PROCfail("127.0.0.1's name is "+FNz(!h%))
REM bad parameters, and the SWIs this Resolver doesn't do
e$=FNerr("")
IF INSTR(e$,"Bad parameters")=0 THEN PROCfail("empty name: "+e$)
SYS "XResolver_GetCache" TO e%;f%
IF (f% AND 1)=0 THEN PROCfail("GetCache gave no error") ELSE IF FNz(e%+4)<>"Bad Resolver request" THEN PROCfail("GetCache: "+FNz(e%+4))
PROCend

REM GetHost until it answers (20 s at most): r0%, h%, n% (the calls)
DEF PROCgethost(n$)
LOCAL t%,t2%
SYS "OS_ReadMonotonicTime" TO t%
n%=0
REPEAT
  SYS "Resolver_GetHost",n$ TO r0%,h%
  n%+=1
  SYS "OS_ReadMonotonicTime" TO t2%
UNTIL r0%<>36 OR t2%-t%>2000
ENDPROC
DEF PROCend
IF bad%=0 THEN PRINT "resolver ok"
END
DEF PROCfail(m$)
PRINT "FAIL ";m$
bad%+=1
ENDPROC
REM checks a hostent: its name (if n$ isn't ""), AF_INET, 4 bytes, the first address
DEF PROChost(n$,h%,a$)
LOCAL p%
IF n$<>"" AND FNz(!h%)<>n$ THEN PROCfail("name "+FNz(!h%)+", wanted "+n$)
IF h%!8<>2 OR h%!12<>4 THEN PROCfail("type "+STR$h%!8+" length "+STR$h%!12)
p%=!(h%!16)
IF p%=0 THEN PROCfail("no address"):ENDPROC
IF STR$?p%+"."+STR$p%?1+"."+STR$p%?2+"."+STR$p%?3<>a$ THEN PROCfail("address "+STR$?p%+"."+STR$p%?1+"."+STR$p%?2+"."+STR$p%?3+", wanted "+a$)
ENDPROC
DEF FNerr(n$)
LOCAL e%,f%
SYS "XResolver_GetHostByName",0,n$ TO e%;f%
IF (f% AND 1)=0 THEN ="(no error)"
=FNz(e%+4)
DEF FNz(a%)
LOCAL s$
WHILE ?a%>=32 AND LEN(s$)<250:s$+=CHR$?a%:a%+=1:ENDWHILE
=s$
DEF FNvar(n$)
LOCAL l%,f%
SYS "XOS_ReadVarVal",n$,b%,255,0,3 TO ,,l%;f%
IF f% AND 1 THEN =""
b%?l%=13
=$b%
