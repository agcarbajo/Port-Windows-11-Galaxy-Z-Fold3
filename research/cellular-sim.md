# Second SIM slot and eSIM

Status on 2026-12-08: **mobile data works in Windows with the physical SIM in slot 1 or in slot 2**. The daily QBI filter
picks the subscription automatically. Windows' own SIM selection and the eSIM are not done yet.

## What the phone has

Seen from Android, read only, with `tools/cellular/android_sim_collect.sh` and `tools/cellular/q2qqrtr.c slots`:

- The modem runs dual SIM dual standby (`persist.radio.multisim.config=dsds`). It reports two physical SIM slots.
- The eUICC (eSIM) is not a third independent slot. It shares the second SIM line with the tray's second position
  (`persist.radio.esim.slotswitch=tsds2`).
- Samsung's RIL switches that line with `QMI_UIM_SWITCH_SLOT`: logical slot 2 to physical 3 for the eSIM, and back to
  physical 2 for the card. So slot 2 and the eSIM cannot be active at the same time.
- With a card only in slot 2, the RIL binds it to the GW **secondary** provisioning session (subscription 2).

## Why Windows does not use it

- The Qualcomm MBIM driver (QBI) is single-subscription. It only follows the primary session and logical slot 1. Its UICC
  low-level access (logical channels and APDUs), which the Windows eSIM manager uses, is also fixed to slot 1.
- Two attempts were made, each answered OK by the modem:
  - starting the primary GW session on slot 2 (`CHANGE_PROVISIONING_SESSION`);
  - Windows' own SIM selection (`netsh mbn set slotmapping`, which QBI turns into `SWITCH_SLOT` logical 1 to physical 2).
- In both cases the SIM never became ready, and the logical-to-physical mapping did not change. On this modem logical
  slot 1 is physical slot 1.

## What it would take

QBI would need second-subscription support:

- bind NAS, WDS and DMS to subscription 2;
- use the secondary GW session;
- send UICC commands to slot 2, which also covers eSIM profile management.

None of this needs changes to the modem's NV or EFS.

## Static analysis of the subscription-2 route (2026-12-08)

Done on the PC only, from the driver's own QMI tables, the traces of the earlier attempts and the symbol strings of Samsung's
RIL in this firmware:

- **The modem will not move slot 2 to subscription 1.**
  - After the primary-session request on slot 2, the driver keeps receiving NAS indications, but no UIM card-status
    indication ever arrives. The trace is not losing events.
  - Logical slot 1 cannot be remapped to physical slot 2. The RIL only switches logical slot 2 between physical 2 (card)
    and 3 (eSIM). Disabling logical slot 2 first would not change that wiring.
- **Subscription 2 is the native route.**
  - Android puts the slot-2 card on the GW secondary session.
  - Samsung's RIL binds every QMI client to its subscription: NAS, WDS, DSD, DMS, WMS, PBM and voice
    (`...BindSubscription`).
  - It switches the default data subscription with a permanent or temporary parameter.
- **The driver has none of the bind messages, but its own QMI tables contain them.**
  - NAS `BIND_SUBSCRIPTION`: one mandatory 1-byte TLV.
  - WDS `Bind Subscription` (0xAF), as in libqmi.
  - DSD and DMS have request pairs of the same shape, but there is no public source to confirm them.
- **The change on the driver side is small.**
  - Its card-status logic goes through two helpers, and one of them already accepts card index 1.
  - All UIM file reads use a fixed session type, and every QMI request leaves through one dispatch function.
- **Candidate tested (sim4):**
  - provision the GW secondary session on slot 2;
  - bind the driver's NAS client to subscription 2;
  - make the driver read the secondary session indexes;
  - translate its UIM requests to the secondary session and slot 2.
  - Everything is a runtime command: nothing is written to the modem's NV or EFS.
  - Data will also need the default data subscription on subscription 2. That is left for after the registration test,
    because the modem may store that preference.

## Result of the subscription-2 trial (2026-12-08)

- **Sequence observed:**
  - the GW secondary session on slot 2 was accepted;
  - the NAS bind to subscription 2 was accepted;
  - the driver then saw the secondary session index and the USIM application ready.
- **What Windows reported:**
  - `ReadyState Initialized`;
  - `RegisterState Home` on the home network (NR);
  - the home provider was read correctly.
- **No mobile data yet:**
  - packet service stayed in `Attaching`, waiting for the data-system module to report an attach;
  - the modem attaches packet data on the default data subscription, and that is still subscription 1, which has no SIM.
- **Next step:**
  - move the default data subscription to subscription 2, temporarily, through the NAS dual-standby request;
  - it is prepared but not run, because it is not yet proven that the modem does not store it in NV.

## Data on subscription 2 and the automatic filter (2026-12-08)

- **The NAS route for the data subscription is not supported.**
  - The NAS dual-standby request with "default data subscription = 2" was answered with QMI error 94 (not supported).
  - Packet service stayed in `Attaching`.
- **On this modem the default data subscription (DDS) is set through the data-system service (DSD).**
  - The driver's own QMI tables have `SWITCH_DDS` (a DDS value plus an optional permanent/temporary type), `GET_CURRENT_DDS`
    and `BIND_SUBSCRIPTION`.
  - Samsung's RIL uses the same DSD messages (`TxSetDualStandbyPref`, `RxSwitchDdsIndi`, `TxDsdBindSubscription`).
- **Two steps were needed:**
  - `SWITCH_DDS` to subscription 2 alone was accepted, but the driver's DSD client still reported "not attached";
  - after also binding that DSD client to subscription 2, the attach was reported.
  - Result: packet service attached, APN context active, IPv4 up, and HTTP over the modem working for the whole test.
- **One filter for both slots.** The filter keeps a single flag in memory, which is zero at load.
  - If slot 1 holds a present card, the flag stays at zero and every changed code path does exactly what the previous
    daily filter did. This was checked offline by emulating both binaries with the same synthetic card-status responses:
    the QMI requests are byte-identical.
  - Only when slot 1 has no card and slot 2 has a USIM does the filter set the flag. It then:
    - starts the secondary GW session on slot 2;
    - binds NAS and DSD to subscription 2;
    - switches the DDS (permanent, as Android does when the user picks the data SIM);
    - reads the secondary session indexes;
    - sends its UIM requests to slot 2.
  - Nothing is written to the modem's NV or EFS by the driver. The DDS preference is the modem's own setting. Under Windows
    it lives in the modem's file-system copy, which is restored from the golden set at every boot.
- **Still to do:**
  - Windows' SIM selection: the slot-mapping query still reports slot 0 when slot 2 is in use.
  - The eSIM: the eUICC shares line 2. With the physical SIM in slot 1, line 2 is free for it.
