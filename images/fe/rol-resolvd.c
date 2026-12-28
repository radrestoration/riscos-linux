/* rol-resolvd: looks host names up for RISC OS's Resolver module
 * (modules/Resolver), through Linux's own resolver.
 *
 * RISC OS's Resolver hands each lookup to this program over a local socket
 * (the abstract AF_UNIX name "rol-resolver", SOCK_SEQPACKET; the messages
 * are in modules/Resolver/rolresolv.h). Each request is answered in a
 * thread of its own with gethostbyname2_r or gethostbyaddr_r, so the
 * machine's own settings decide: /etc/hosts, the name servers in
 * /etc/resolv.conf (DHCP's, or a VPN's), /etc/nsswitch.conf. Lookups that
 * take a while (a name server that doesn't answer) don't hold up others.
 *
 * Started by init as root, it gives up root for RISC OS's own Linux user
 * (riscos, uid 1000), so that its lookups go out as RISC OS's own
 * traffic does (the VPN's kill switch lets root's name lookups out).
 * Started by anyone else, it runs as that user. One rol-resolvd serves
 * any number of connections; a second one finds the name taken and
 * exits.
 *
 *   rol-resolvd [-f]      -f: stay in the foreground and report each
 *                          lookup on stderr (for tests)
 *
 * Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE). */
#define _GNU_SOURCE
#include <errno.h>
#include <stddef.h>
#include <grp.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "../../modules/Resolver/rolresolv.h"

#define RO_UID 1000		/* RISC OS's own Linux user (init: protected RISC OS) */
#define RO_GID 1000
#define MAX_LOOKUPS 64		/* at once, over all connections */

static int verbose;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int running;		/* lookups going on */

struct conn
{
  int fd;
  int refs;			/* the reader, and each lookup for it */
};

struct job
{
  struct conn *c;
  struct rr_req q;
};

static void
conn_put (struct conn *c)
{
  pthread_mutex_lock (&lock);
  int last = --c->refs == 0;
  pthread_mutex_unlock (&lock);
  if (last)
    {
      close (c->fd);
      free (c);
    }
}

/* Appends s to the reply's strings; 0 if it doesn't fit */
static int
put (struct rr_rep *p, unsigned *n, const char *s)
{
  size_t l = strlen (s) + 1;
  if (*n + l > RR_DATALEN)
    return 0;
  memcpy (p->data + *n, s, l);
  *n += (unsigned) l;
  return 1;
}

static unsigned
status_of (int herr)
{
  switch (herr)
    {
    case HOST_NOT_FOUND:
    case NO_DATA:
      return RR_NOTFOUND;
    case TRY_AGAIN:
      return RR_TRYAGAIN;
    default:
      return RR_FAIL;
    }
}

static void
reply (struct conn *c, struct rr_rep *p, unsigned n)
{
  /* one packet: SOCK_SEQPACKET sends it whole, whatever other threads do */
  if (send (c->fd, p, RR_REP_HDR + n, MSG_NOSIGNAL) < 0 && verbose)
    fprintf (stderr, "rol-resolvd: reply %u: %s\n", p->id, strerror (errno));
}

static void *
lookup (void *arg)
{
  struct job *j = arg;
  struct rr_rep *p = calloc (1, sizeof *p);
  char buf[16384];
  struct hostent he, *h = NULL;
  int herr = NO_RECOVERY;
  unsigned n = 0;
  if (!p)
    goto out;
  p->id = j->q.id;
  if (j->q.kind == RR_BYNAME)
    {
      j->q.name[RR_NAMELEN - 1] = 0;
      if (gethostbyname2_r (j->q.name, AF_INET, &he, buf, sizeof buf, &h, &herr) != 0)
	h = NULL;
    }
  else if (j->q.kind == RR_BYADDR)
    {
      if (gethostbyaddr_r (j->q.name, 4, AF_INET, &he, buf, sizeof buf, &h, &herr) != 0)
	h = NULL;
    }
  if (!h)
    p->status = status_of (herr);
  else if (h->h_addrtype != AF_INET || h->h_length != 4)
    p->status = RR_NOTFOUND;
  else
    {
      /* a reverse lookup: only the names (the module has the address) */
      if (j->q.kind == RR_BYNAME)
	for (char **a = h->h_addr_list; *a && p->naddr < RR_MAXADDR; a++)
	  memcpy (p->data + 4 * p->naddr++, *a, 4);
      n = 4 * p->naddr;
      if (!put (p, &n, h->h_name ? h->h_name : j->q.name))
	p->status = RR_FAIL;
      for (char **a = h->h_aliases; p->status == RR_OK && a && *a
	   && p->nalias < RR_MAXALIAS; a++)
	if (put (p, &n, *a))
	  p->nalias++;
    }
  if (verbose)
    {
      char a[INET_ADDRSTRLEN] = "";
      if (j->q.kind == RR_BYADDR)
	inet_ntop (AF_INET, j->q.name, a, sizeof a);
      fprintf (stderr, "rol-resolvd: %u %s %s: status %u, %u addresses, %u aliases\n",
	       p->id, j->q.kind == RR_BYADDR ? "address" : "name",
	       j->q.kind == RR_BYADDR ? a : j->q.name, p->status, p->naddr, p->nalias);
    }
  if (p->status != RR_OK)
    p->naddr = p->nalias = n = 0;
  reply (j->c, p, n);
out:
  free (p);
  conn_put (j->c);
  free (j);
  pthread_mutex_lock (&lock);
  running--;
  pthread_mutex_unlock (&lock);
  return NULL;
}

static void *
reader (void *arg)
{
  struct conn *c = arg;
  pthread_attr_t at;
  pthread_attr_init (&at);
  pthread_attr_setdetachstate (&at, PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize (&at, 256 * 1024);
  for (;;)
    {
      struct rr_req q;
      memset (&q, 0, sizeof q);
      ssize_t n = recv (c->fd, &q, sizeof q, 0);
      if (n < 0 && errno == EINTR)
	continue;
      if (n <= 0)
	break;
      if (n < 8 || (q.kind != RR_BYNAME && q.kind != RR_BYADDR))
	continue;		/* not a request: ignored */
      struct job *j = malloc (sizeof *j);
      int busy;
      pthread_mutex_lock (&lock);
      busy = running >= MAX_LOOKUPS || !j;
      if (!busy)
	running++, c->refs++;
      pthread_mutex_unlock (&lock);
      if (!busy)
	{
	  j->c = c;
	  j->q = q;
	  pthread_t t;
	  if (pthread_create (&t, &at, lookup, j) == 0)
	    continue;
	  pthread_mutex_lock (&lock);
	  running--, c->refs--;
	  pthread_mutex_unlock (&lock);
	}
      free (j);
      struct rr_rep r = { .id = q.id, .status = RR_BUSY };
      reply (c, &r, 0);
    }
  pthread_attr_destroy (&at);
  conn_put (c);
  return NULL;
}

int
main (int argc, char **argv)
{
  if (argc > 1 && !strcmp (argv[1], "-f"))
    verbose = 1;
  signal (SIGPIPE, SIG_IGN);
  int l = socket (AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  if (l < 0)
    {
      perror ("rol-resolvd: socket");
      return 1;
    }
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  memcpy (a.sun_path + 1, RR_SOCKET, sizeof RR_SOCKET - 1);
  socklen_t alen = (socklen_t) (offsetof (struct sockaddr_un, sun_path) + 1 + sizeof RR_SOCKET - 1);
  if (bind (l, (struct sockaddr *) &a, alen) < 0)
    {
      /* EADDRINUSE: one is running already */
      fprintf (stderr, "rol-resolvd: %s\n", errno == EADDRINUSE ? "already running" : strerror (errno));
      return errno == EADDRINUSE ? 0 : 1;
    }
  if (listen (l, 16) < 0)
    {
      perror ("rol-resolvd: listen");
      return 1;
    }
  if (getuid () == 0
      && (setgroups (0, NULL) || setgid (RO_GID) || setuid (RO_UID) || setuid (0) == 0))
    {
      fprintf (stderr, "rol-resolvd: can't give up root\n");
      return 1;
    }
  if (verbose)
    fprintf (stderr, "rol-resolvd: listening as uid %d\n", (int) getuid ());
  for (;;)
    {
      int fd = accept4 (l, NULL, NULL, SOCK_CLOEXEC);
      if (fd < 0)
	{
	  if (errno != EINTR && errno != ECONNABORTED)
	    sleep (1);
	  continue;
	}
      struct conn *c = calloc (1, sizeof *c);
      pthread_t t;
      if (c)
	{
	  c->fd = fd;
	  c->refs = 1;
	  if (pthread_create (&t, NULL, reader, c) == 0)
	    {
	      pthread_detach (t);
	      continue;
	    }
	  free (c);
	}
      close (fd);
    }
}
