/* Starts events-busy as a Linux process and, while it computes, forces a redraw of its window and sends it an open
   request, a click and a recorded message (see ../events.sh). Usage: events-poke <events-busy> <result file> */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <swis.h>
#include "events.h"

static uint32_t blk[64], state[16];

static uint32_t now (void)
{
  uint32_t t;
  _swix (OS_ReadMonotonicTime, _OUT (0), &t);
  return t;
}

int main (int argc, char **argv)
{
  static int msgs[] = { MSG_READY, MSG_HELLO, MSG_DONE, MSG_REPLY, 0 };
  static char cmd[256];
  uint32_t task = 0, reason = 0, busy = 0, win = 0, send_at = 0, replies = 0, bounced = 0, got[4] = { 0, 0, 0, 0 };
  int done = 0;
  if (argc < 3
      || _swix (Wimp_Initialise, _INR (0, 3) | _OUT (1), 310, 0x4B534154, "events poke", msgs, &task))
    return 1;
  snprintf (cmd, sizeof cmd, "Run %s", argv[1]);
  _swix (OS_CLI, _IN (0), "Set X86Run$Linux 64");
  _swix (Wimp_StartTask, _IN (0), cmd);
  uint32_t end = now () + 2000;
  while (!done && now () < end)
    {
      if (_swix (Wimp_PollIdle, _INR (0, 2) | _OUT (0), 0, blk, now () + 10, &reason))
	break;
      if ((reason == 17 || reason == 18) && blk[4] == MSG_READY)
	{
	  busy = blk[1], win = blk[5];
	  send_at = now () + 50;
	  _swix (OS_CLI, _IN (0), "Unset X86Run$Linux");
	}
      else if ((reason == 17 || reason == 18) && blk[4] == MSG_REPLY)
	replies++;
      else if (reason == 19 && blk[4] == MSG_HELLO && blk[1] == task)
	bounced++;
      else if ((reason == 17 || reason == 18) && blk[4] == MSG_DONE)
	{
	  memcpy (got, blk + 5, sizeof got);
	  done = 1;
	}
      if (send_at && now () >= send_at)
	{
	  send_at = 0;
	  state[0] = win;
	  _swix (Wimp_GetWindowState, _IN (1), state);
	  _swix (Wimp_ForceRedraw, _INR (0, 4), win, 0, -400, 600, 0);
	  _swix (Wimp_SendMessage, _INR (0, 2), 2, state, win);
	  memset (blk, 0, 32);
	  blk[0] = 300, blk[1] = 300, blk[2] = 4, blk[3] = win, blk[4] = -1;
	  _swix (Wimp_SendMessage, _INR (0, 2), 6, blk, win);
	  memset (blk, 0, 32);
	  blk[0] = 20, blk[4] = MSG_HELLO;
	  _swix (Wimp_SendMessage, _INR (0, 2), 18, blk, busy);
	}
    }
  FILE *f = fopen (argv[2], "w");		/* the test waits for this file */
  if (f)
    {
      fprintf (f, "done %d redraw %d open %d click %u message %u replies %u bounced %u\n", done, got[0] > 0, got[1] > 0,
	       got[2], got[3], replies, bounced);
      fclose (f);
    }
  _swix (Wimp_CloseDown, _INR (0, 1), task, 0x4B534154);
  return 0;
}
