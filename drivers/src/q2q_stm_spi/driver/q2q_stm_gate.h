/* q2q 2026-11-22: "panel off" gate of the two touch drivers (build flag Q2Q_STM_PANEL_GATE, own bit in Q2Q_STM_GATE_BIT).
 * With one display active Windows routes BOTH digitizers to it (dm2), so a contact on the panel that is off would act on
 * the other screen. The display miniport knows the fold (inner off) and case (cover off) state and publishes it through the
 * kernel callback object \Callback\Q2qTouchGate every ~128 ms: Argument1 = bit 0 inner off, bit 1 cover off.
 * FAIL OPEN: the last notification is a lease of 1.5 s. No publisher, a stopped or stuck publisher, or a failed
 * registration all mean "not muted", so a missed update can never leave a touchscreen dead.
 * This part has no kernel types so that it can be tested on the host. */
#ifndef Q2Q_STM_GATE_H
#define Q2Q_STM_GATE_H

#define Q2Q_GATE_INNER_OFF 1u
#define Q2Q_GATE_COVER_OFF 2u
#define Q2Q_GATE_LEASE_100NS 15000000LL

/* one atomic word: interrupt time (100 ns) with the two state bits in its low bits */
static __inline unsigned long long Q2qGatePack(unsigned long long now, unsigned int bits)
{
    return (now & ~3ULL) | (bits & 3u);
}

static __inline int Q2qGateIsMuted(unsigned long long word, unsigned long long now, unsigned int own_bit)
{
    unsigned long long stamp = word & ~3ULL;
    long long age = (long long)(now - stamp);
    if (!stamp || age >= Q2Q_GATE_LEASE_100NS || age <= -Q2Q_GATE_LEASE_100NS)
        return 0;
    return (word & own_bit) != 0;
}

#endif
