/* q2q fold 0.4.3.0 (2026-11-22): read decision of the GPIO transport, free of kernel types so it can be tested on the host.
 * 0.4.2.0 trusted the attn line as soon as it had seen it low once, and the first read after power-on always has it low
 * (controller-ready event): if attn then did not follow touches, input fell to one read per 64 ticks (~2 per second).
 * Now only a touch-down that was read BECAUSE attn was low proves the line:
 *   attn low                     read
 *   a contact is down            read every tick (moves and release do not depend on attn)
 *   idle, attn not proven        read every 3rd tick (24 ms)
 *   idle, attn proven            read every 64th tick (safety net)
 * A touch-down found by an idle probe while attn was high withdraws the proof, so the rate recovers by itself. */
#ifndef Q2Q_STM_BBPOLL_H
#define Q2Q_STM_BBPOLL_H

#define Q2Q_BB_PROBE_UNPROVEN 3u
#define Q2Q_BB_PROBE_PROVEN   64u

typedef struct {
    unsigned char attn_proven;
    unsigned int idle_ticks;
} Q2Q_BB_POLL;

enum { Q2Q_BB_SKIP = 0, Q2Q_BB_READ_ATTN = 1, Q2Q_BB_READ_TRACK = 2, Q2Q_BB_READ_PROBE = 3 };

static __inline int Q2qBbPollDecide(Q2Q_BB_POLL *poll, int attn_low, int contacts_active)
{
    if (attn_low) {
        poll->idle_ticks = 0;
        return Q2Q_BB_READ_ATTN;
    }
    if (contacts_active) {
        poll->idle_ticks = 0;
        return Q2Q_BB_READ_TRACK;
    }
    if (++poll->idle_ticks >= (poll->attn_proven ? Q2Q_BB_PROBE_PROVEN : Q2Q_BB_PROBE_UNPROVEN)) {
        poll->idle_ticks = 0;
        return Q2Q_BB_READ_PROBE;
    }
    return Q2Q_BB_SKIP;
}

static __inline void Q2qBbPollResult(Q2Q_BB_POLL *poll, int reason, int touch_down)
{
    if (!touch_down)
        return;
    if (reason == Q2Q_BB_READ_ATTN)
        poll->attn_proven = 1;
    else if (reason == Q2Q_BB_READ_PROBE)
        poll->attn_proven = 0;
}

#endif
