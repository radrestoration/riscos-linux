/* rolresolv.h: what the Resolver module (modules/Resolver) and Linux's
   rol-resolvd (images/fe/rol-resolvd.c) say to each other.

   A SOCK_SEQPACKET connection on the abstract AF_UNIX name "rol-resolver"
   (no file: it is reached the same way from protected RISC OS). Each
   message is one packet. The module sends requests; rol-resolvd answers
   each one, in any order, with a reply carrying the request's id. Both
   ends are little-endian and these are 32-bit words on both, so the
   structures are the same in the ARM module and the Linux program.

   Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE). */
#ifndef ROLRESOLV_H
#define ROLRESOLV_H

#define RR_SOCKET	"rol-resolver"	/* abstract: "\0rol-resolver" */

#define RR_NAMELEN	256		/* a name, with its terminator */
#define RR_MAXADDR	16		/* IPv4 addresses in a reply */
#define RR_MAXALIAS	8		/* aliases in a reply */
#define RR_DATALEN	2048

/* request kinds */
#define RR_BYNAME	1		/* name: a host name */
#define RR_BYADDR	2		/* name[0..3]: an IPv4 address, network order */

/* reply status */
#define RR_OK		0
#define RR_NOTFOUND	1		/* no such host, or no IPv4 address for it */
#define RR_TRYAGAIN	2		/* no answer now (no network, a time-out) */
#define RR_FAIL		3		/* any other failure */
#define RR_BUSY		4		/* rol-resolvd has too many lookups going */

struct rr_req
{
  unsigned id;
  unsigned kind;
  char name[RR_NAMELEN];
};

/* data: naddr addresses (4 bytes each), then the official name and
   nalias aliases, each terminated by a zero byte */
struct rr_rep
{
  unsigned id;
  unsigned status;
  unsigned naddr;
  unsigned nalias;
  unsigned char data[RR_DATALEN];
};

#define RR_REP_HDR	16		/* the reply's fixed part */

#endif
