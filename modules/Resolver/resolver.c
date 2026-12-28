/* Resolver: host name lookups for RISC OS on Linux, passed through to
   Linux.

   RISC OS on Linux is one Linux process, and Linux already has a resolver
   that knows the machine's settings: /etc/hosts, the name servers that
   DHCP or a VPN gave, and anything else /etc/nsswitch.conf names. This
   module hands each lookup to the images' rol-resolvd
   (images/fe/rol-resolvd.c), which asks Linux's C library and sends the
   answer back, over a local socket (rolresolv.h). The socket is opened
   through IXSupport_LinuxSyscall, so this works natively and under QEMU
   alike. It does not work outside RISC OS on Linux, and isn't meant to.

   It has the title, SWI chunk and command of the ROM's Resolver, and the
   same interface as far as its callers in RISC OS Open's sources use it
   (TCPIPLibs' inetlib, the URL fetchers, OmniNFS, mbedTLS):

     &46000 Resolver_GetHostByName  R0 = 0, R1 = name
              -> R1 = struct hostent *, or 0 if there's no such host;
                 R0 = 0, or an errno (as GetHost). Waits for the answer.
     &46001 Resolver_GetHost        R0 = name
              -> R0 = 0 and R1 = struct hostent *;
                 R0 = EINPROGRESS (36), R1 = 0: still looking (call again);
                 R0 = ENOENT (2): no such host; ETIMEDOUT (60): no answer.
                 Never waits.
     &46002 Resolver_GetCache, &46003 Resolver_CacheControl: named for
              OS_SWINumberToString; they return "Bad Resolver request".
     *ResolverConfig  forgets what has been looked up. (The ROM's reads
              the Inet$ variables; here Linux's settings are used, so
              there is nothing else to read.)

   A name that is a dotted IPv4 address ("192.0.2.1") is looked up the
   other way: the hostent has the address and, as its name, the name Linux
   finds for it, or the address itself when it finds none (OmniNFS
   uses GetHost like this; inetlib's gethostbyaddr does, through
   GetHostByName, when &46001 isn't named GetHostByAddr).

   The hostent blocks are in the RMA, where every program can read them.
   They are kept with the name, as a cache: an answer is reused for a
   minute (a failure for 5 seconds), and a block stays valid until 32
   other names have been looked up since, or *ResolverConfig.

   Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE). */
#include "cmodule.h"
#include "../LinuxCodec/rolsys.h"
#include "rolresolv.h"

#define NR_poll		168
#define NR_socket	281
#define NR_connect	283
#define NR_send		289
#define NR_recv		291
#define AF_UNIX_	1
#define SOCK_SEQPACKET_	5
#define MSG_DONTWAIT_	0x40
#define POLLIN_		1

#define OS_ReadMonotonicTime	0x42

int escape_state (void);	/* header.s */

/* RISC OS's errno numbers (TCPIPLibs' sys/errno.h, as BSD's) */
#define R_ENOENT	2
#define R_EINPROGRESS	36
#define R_ETIMEDOUT	60

#define AF_INET_	2

/* The ROM Resolver's error texts (ResolverBlob's Messages). Its error
   numbers aren't published: these are provisional, the next block after
   the port's modules' (&8235xx-&8238xx); ask RISC OS Open for the real
   ones before this goes into a release. */
ERROR_BLOCK (bad_params, 0x823900, "Bad parameters to Resolver SWI");
ERROR_BLOCK (no_service, 0x823902, "No DNS service configured (Linux's rol-resolvd isn't running)");
ERROR_BLOCK (no_memory, 0x823906, "No free memory for Resolver");
ERROR_BLOCK (bad_request, 0x823907, "Bad Resolver request");
ERROR_BLOCK (escape, 0x11, "Escape");

#define SLOTS		32
#define WAIT_CS		3000	/* a GetHostByName waits this long at most */
#define ANSWER_CS	6000	/* an answer is reused this long */
#define FAILED_CS	500	/* a failure this long */
#define PENDING_CS	3000	/* a GetHost lookup gives up after this */

enum { FREE, PENDING, DONE };

struct slot
{
  int state;
  unsigned kind;
  char name[RR_NAMELEN];	/* RR_BYADDR: the dotted form */
  unsigned id;
  int err;			/* DONE: 0, or a RISC OS errno */
  void *hostent;		/* DONE, err 0: the RMA block */
  unsigned when;		/* sent (PENDING), answered (DONE) */
  unsigned used;		/* last asked for */
};

static struct slot slots[SLOTS];
static int sock = -1;
static unsigned next_id;
static struct rr_rep rep;	/* the reply being read */

static unsigned
now_cs (void)
{
  regs r = {{ 0 }};
  swix_regs (OS_ReadMonotonicTime, &r);
  return r.r[0];
}

static int
streq (const char *a, const char *b)
{
  while (*a && *a == *b)
    a++, b++;
  return *a == *b;
}

/* Copies a control-terminated name, lower-cased (names are compared
   without case); 0 if it is empty or too long. */
static int
copy_name (char *d, const char *s)
{
  int n = 0;
  while ((unsigned char) s[n] > ' ')
    {
      if (n == RR_NAMELEN - 1)
	return 0;
      char c = s[n];
      d[n++] = (char) (c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
  d[n] = 0;
  return n;
}

/* "a.b.c.d", each part 0-255 in decimal: 1, with the address in a[] */
static int
dotted (const char *s, unsigned char a[4])
{
  for (int i = 0; i < 4; i++)
    {
      unsigned v = 0;
      int digits = 0;
      while (*s >= '0' && *s <= '9' && digits < 4)
	v = v * 10 + (unsigned) (*s++ - '0'), digits++;
      if (!digits || v > 255 || *s != (i == 3 ? 0 : '.'))
	return 0;
      a[i] = (unsigned char) v;
      s++;
    }
  return 1;
}

static void
sock_close (void)
{
  if (sock >= 0)
    lclose (sock);
  sock = -1;
  /* answers on the way are lost: those lookups start again when asked */
  for (int i = 0; i < SLOTS; i++)
    if (slots[i].state == PENDING)
      slots[i].state = FREE;
}

static int
sock_open (void)
{
  if (sock >= 0)
    return 0;
  int s = lsys (NR_socket, AF_UNIX_, SOCK_SEQPACKET_ | O_CLOEXEC, 0, 0, 0, 0);
  if (s < 0)
    return -1;
  char addr[2 + 1 + sizeof RR_SOCKET - 1];
  addr[0] = AF_UNIX_;
  addr[1] = 0;
  addr[2] = 0;			/* abstract name */
  memcpy (addr + 3, RR_SOCKET, sizeof RR_SOCKET - 1);
  if (lsys (NR_connect, (unsigned) s, (unsigned) addr, sizeof addr, 0, 0, 0) < 0)
    {
      lclose (s);
      return -1;
    }
  sock = s;
  return 0;
}

static void
free_slot (struct slot *s)
{
  rma_free (s->hostent);
  s->hostent = NULL;
  s->state = FREE;
}

/* Builds the hostent for a reply in one RMA block: the structure, the
   alias and address pointer lists, the addresses, then the strings. */
static void *
make_hostent (const struct rr_rep *p, unsigned len)
{
  unsigned naddr = p->naddr, nalias = p->nalias;
  if (naddr > RR_MAXADDR || nalias > RR_MAXALIAS || len < RR_REP_HDR + naddr * 4)
    return NULL;
  const unsigned char *d = p->data;
  const char *strs = (const char *) d + naddr * 4;
  unsigned slen = len - RR_REP_HDR - naddr * 4;
  /* the official name and the aliases must all be there, terminated */
  unsigned n = 0, k = 0;
  while (k < 1 + nalias)
    {
      if (n >= slen)
	return NULL;
      if (strs[n++] == 0)
	k++;
    }
  unsigned size = 5 * 4 + (nalias + 1) * 4 + (naddr + 1) * 4 + naddr * 4 + n;
  unsigned *h = rma_claim (size);
  if (!h)
    return NULL;
  char **aliases = (char **) (h + 5);
  unsigned char **addrs = (unsigned char **) (aliases + nalias + 1);
  unsigned char *abytes = (unsigned char *) (addrs + naddr + 1);
  char *s = (char *) (abytes + naddr * 4);
  memcpy (abytes, d, naddr * 4);
  memcpy (s, strs, n);
  h[0] = (unsigned) s;		/* h_name */
  h[1] = (unsigned) aliases;	/* h_aliases */
  h[2] = AF_INET_;		/* h_addrtype */
  h[3] = 4;			/* h_length */
  h[4] = (unsigned) addrs;	/* h_addr_list */
  s += strlen (s) + 1;
  for (unsigned i = 0; i < nalias; i++)
    {
      aliases[i] = s;
      s += strlen (s) + 1;
    }
  aliases[nalias] = NULL;
  for (unsigned i = 0; i < naddr; i++)
    addrs[i] = abytes + i * 4;
  addrs[naddr] = NULL;
  return h;
}

/* A reverse lookup with no name: the address, with itself as its name */
static void *
make_numeric (const char *dotted_name)
{
  struct rr_rep *p = &rep;
  unsigned char a[4];
  dotted (dotted_name, a);
  p->status = RR_OK;
  p->naddr = 1;
  p->nalias = 0;
  memcpy (p->data, a, 4);
  unsigned n = strlen (dotted_name) + 1;
  memcpy (p->data + 4, dotted_name, n);
  return make_hostent (p, RR_REP_HDR + 4 + n);
}

static void
answer (unsigned len)
{
  if (len < RR_REP_HDR)
    return;
  for (int i = 0; i < SLOTS; i++)
    {
      struct slot *s = &slots[i];
      if (s->state != PENDING || s->id != rep.id)
	continue;
      s->state = DONE;
      s->when = now_cs ();
      s->hostent = NULL;
      switch (rep.status)
	{
	case RR_OK:
	  /* a reverse lookup answers with the name; the address is ours */
	  if (s->kind == RR_BYADDR && rep.naddr == 0)
	    {
	      unsigned char a[4];
	      dotted (s->name, a);
	      unsigned n = len - RR_REP_HDR;
	      if (n + 4 > RR_DATALEN)
		n = RR_DATALEN - 4;
	      memmove (rep.data + 4, rep.data, n);
	      memcpy (rep.data, a, 4);
	      rep.naddr = 1;
	      len += 4;
	    }
	  s->hostent = make_hostent (&rep, len);
	  s->err = s->hostent ? 0 : R_ENOENT;
	  break;
	default:
	  /* an address with no name (or no answer) is still itself */
	  if (s->kind == RR_BYADDR)
	    {
	      s->hostent = make_numeric (s->name);
	      s->err = s->hostent ? 0 : R_ENOENT;
	    }
	  else
	    s->err = rep.status == RR_NOTFOUND ? R_ENOENT : R_ETIMEDOUT;
	  break;
	}
      return;
    }
}

/* Reads the answers that have arrived (wait_ms: how long to wait for the
   first one, 0 for none) */
static void
pump (int wait_ms)
{
  if (sock < 0)
    return;
  if (wait_ms)
    {
      struct { int fd; short events, revents; } pfd = { sock, POLLIN_, 0 };
      lsys (NR_poll, (unsigned) &pfd, 1, (unsigned) wait_ms, 0, 0, 0);
    }
  for (;;)
    {
      int n = lsys (NR_recv, (unsigned) sock, (unsigned) &rep, sizeof rep, MSG_DONTWAIT_, 0, 0);
      if (n > 0)
	{
	  answer ((unsigned) n);
	  continue;
	}
      if (n == 0 || (n != -EAGAIN && n != -EINTR))
	sock_close ();		/* rol-resolvd went away */
      return;
    }
}

static struct slot *
find (const char *name)
{
  for (int i = 0; i < SLOTS; i++)
    if (slots[i].state != FREE && streq (slots[i].name, name))
      return &slots[i];
  return NULL;
}

/* A slot for a new lookup: a free one, else the one asked for longest
   ago that isn't waiting for an answer */
static struct slot *
new_slot (void)
{
  struct slot *best = NULL;
  for (int i = 0; i < SLOTS; i++)
    {
      struct slot *s = &slots[i];
      if (s->state == FREE)
	return s;
      if (s->state == DONE && (!best || (int) (s->used - best->used) < 0))
	best = s;
    }
  if (best)
    free_slot (best);
  return best;
}

static oserror *
send_request (struct slot *s)
{
  struct rr_req q;
  unsigned len;
  q.id = ++next_id;
  q.kind = s->kind;
  if (s->kind == RR_BYADDR)
    {
      dotted (s->name, (unsigned char *) q.name);
      len = 8 + 4;
    }
  else
    {
      unsigned n = strlen (s->name) + 1;
      memcpy (q.name, s->name, n);
      len = 8 + n;
    }
  for (int tries = 0; tries < 2; tries++)
    {
      if (sock_open () < 0)
	return ERR (no_service);
      if (lsys (NR_send, (unsigned) sock, (unsigned) &q, len, MSG_DONTWAIT_, 0, 0) == (int) len)
	{
	  s->id = q.id;
	  s->state = PENDING;
	  s->when = now_cs ();
	  return NULL;
	}
      sock_close ();		/* a stale connection: rol-resolvd restarted */
    }
  return ERR (no_service);
}

/* Looks name up, waiting for the answer or not. Gives the slot (DONE, or
   PENDING when not waiting), or an error. */
static oserror *
lookup (const char *asked, int wait, struct slot **out)
{
  char name[RR_NAMELEN];
  unsigned char a[4];
  if (!asked || !copy_name (name, asked))
    return ERR (bad_params);
  pump (0);
  unsigned t = now_cs ();
  struct slot *s = find (name);
  if (s && s->state == DONE
      && (int) (t - s->when) >= (s->err ? FAILED_CS : ANSWER_CS))
    {
      free_slot (s);		/* too old: ask again */
      s = NULL;
    }
  if (s && s->state == PENDING && (int) (t - s->when) >= PENDING_CS)
    {
      s->state = DONE;		/* no answer: give up on it */
      s->err = R_ETIMEDOUT;
      s->hostent = NULL;
      s->when = t;
    }
  if (!s)
    {
      s = new_slot ();
      if (!s)
	return ERR (no_memory);	/* all of them waiting for answers */
      memcpy (s->name, name, sizeof name);
      s->kind = dotted (name, a) ? RR_BYADDR : RR_BYNAME;
      s->hostent = NULL;
      oserror *e = send_request (s);
      if (e)
	{
	  s->state = FREE;
	  return e;
	}
    }
  s->used = t;
  if (wait)
    {
      while (s->state == PENDING)
	{
	  if (escape_state ())
	    return ERR (escape);
	  if ((int) (now_cs () - s->when) >= WAIT_CS)
	    {
	      s->state = DONE;
	      s->err = R_ETIMEDOUT;
	      s->when = now_cs ();
	      break;
	    }
	  pump (100);
	  if (s->state == FREE)		/* lost with the connection */
	    return ERR (no_service);
	}
    }
  *out = s;
  return NULL;
}

oserror *
mod_init (const char *tail, int instance, void *pw)
{
  (void) tail;
  (void) instance;
  (void) pw;
  return NULL;
}

oserror *
mod_final (int fatal)
{
  (void) fatal;
  for (int i = 0; i < SLOTS; i++)
    free_slot (&slots[i]);
  sock_close ();
  return NULL;
}

oserror *
mod_swi (unsigned number, regs *r)
{
  struct slot *s;
  oserror *e;
  switch (number)
    {
    case 0:			/* GetHostByName */
      e = lookup ((const char *) r->r[1], 1, &s);
      if (e)
	return e;
      r->r[0] = (unsigned) s->err;
      r->r[1] = s->err ? 0 : (unsigned) s->hostent;
      return NULL;
    case 1:			/* GetHost */
      e = lookup ((const char *) r->r[0], 0, &s);
      if (e)
	return e;
      if (s->state == PENDING)
	{
	  r->r[0] = R_EINPROGRESS;
	  r->r[1] = 0;
	}
      else
	{
	  r->r[0] = (unsigned) s->err;
	  r->r[1] = s->err ? 0 : (unsigned) s->hostent;
	}
      return NULL;
    default:			/* GetCache, CacheControl and anything else */
      return ERR (bad_request);
    }
}

oserror *
mod_command (int index, const char *tail, int argc)
{
  (void) tail;
  (void) argc;
  if (index == 0)		/* ResolverConfig: forget the answers */
    for (int i = 0; i < SLOTS; i++)
      if (slots[i].state == DONE)
	free_slot (&slots[i]);
  return NULL;
}

void
mod_service (regs *r)
{
  (void) r;
}
