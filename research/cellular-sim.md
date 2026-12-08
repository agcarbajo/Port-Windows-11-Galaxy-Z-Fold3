# Second SIM slot and eSIM

Status on 2026-12-08: **not working in Windows**. Mobile data works with the SIM in slot 1.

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
