/* A Wimp task that computes while events arrive for it (see ../events.sh). Run as a Linux process, the loader's proxy
   polls the Wimp for it meanwhile: every event it gets then must still reach this program. Started by events-poke,
   which sends the events when told this one is ready, and is told what arrived. */
#include <stdint.h>
#include <string.h>
#include <swis.h>
#include "events.h"

static uint32_t blk[64], w[22];

static uint32_t now (void)
{
  uint32_t t;
  _swix (OS_ReadMonotonicTime, _OUT (0), &t);
  return t;
}

int main (void)
{
  static int msgs[] = { MSG_READY, MSG_HELLO, MSG_DONE, MSG_REPLY, 0 };
  uint32_t task = 0, win = 0, reason = 0, poker = 0, got[4] = { 0, 0, 0, 0 };
  int ready = 0;
  if (_swix (Wimp_Initialise, _INR (0, 3) | _OUT (1), 310, 0x4B534154, "events busy", msgs, &task))
    return 1;
  w[0] = 200, w[1] = 200, w[2] = 800, w[3] = 600;	/* visible area */
  w[6] = -1;						/* on top */
  w[7] = 0x80000002;					/* moveable, the new flags */
  w[8] = 0x01070207, w[9] = 0x000c0103;		/* colours */
  w[10] = 0, w[11] = -400, w[12] = 600, w[13] = 0;	/* work area */
  w[15] = 3 << 12;					/* the work area takes clicks */
  w[16] = 1;						/* Wimp sprite area */
  if (_swix (Wimp_CreateWindow, _IN (1) | _OUT (0), w, &win))
    return 1;
  blk[0] = win;
  memcpy (blk + 1, w, 7 * 4);
  _swix (Wimp_OpenWindow, _IN (1), blk);
  uint32_t end = now () + 1000;
  while (now () < end)
    {
      if (_swix (Wimp_PollIdle, _INR (0, 2) | _OUT (0), 0, blk, now () + 10, &reason))
	break;
      if (reason == 1)
	{
	  int more = 0;
	  _swix (Wimp_RedrawWindow, _IN (1) | _OUT (0), blk, &more);
	  while (more)
	    _swix (Wimp_GetRectangle, _IN (1) | _OUT (0), blk, &more);
	  if (ready)
	    got[0]++;
	}
      else if (reason == 2)
	{
	  _swix (Wimp_OpenWindow, _IN (1), blk);
	  if (ready && blk[0] == win)
	    got[1]++;
	}
      else if (reason == 6 && blk[3] == win)
	got[2]++;
      else if (reason == 18 && blk[4] == MSG_HELLO)
	{
	  got[3]++;
	  poker = blk[1];
	  blk[0] = 20, blk[3] = blk[2], blk[4] = MSG_REPLY;
	  _swix (Wimp_SendMessage, _INR (0, 2), 17, blk, poker);
	}
      if (!ready && reason == 0)
	{
	  /* the window is up: say so, then compute without polling while the events arrive */
	  memset (blk, 0, 32);
	  blk[0] = 24, blk[4] = MSG_READY, blk[5] = win;
	  _swix (Wimp_SendMessage, _INR (0, 2), 17, blk, 0);
	  volatile unsigned long x = 0;
	  for (uint32_t t = now () + 250; now () < t;)
	    for (unsigned long i = 0; i < 20000000ul; i++)
	      x += i * 3;
	  ready = 1;
	  end = now () + 300;
	}
    }
  if (poker)
    {
      memset (blk, 0, 64);
      blk[0] = 36, blk[4] = MSG_DONE;
      memcpy (blk + 5, got, sizeof got);
      _swix (Wimp_SendMessage, _INR (0, 2), 17, blk, poker);
    }
  _swix (Wimp_CloseDown, _INR (0, 1), task, 0x4B534154);
  return 0;
}
