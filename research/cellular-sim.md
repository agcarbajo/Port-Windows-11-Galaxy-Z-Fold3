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

## eSIM: the eUICC answers under Windows (2026-12-09)

- **What the eSIM switch looks like when it works (Android).** Modem debug messages were captured in Android with the
  vendor `diag_mdlog` (message masks only, decoded with the modem's own QShrink 4 database; `tools/cellular/modem_diag.sh`,
  `run_modem_diag.sh`, `decode_qmdl.py`). Enabling the eSIM profile from Settings gives:
  - power down of SIM line 2;
  - `start set gpio` and `eSIM mode(2,3) efs update success!`;
  - card reset and power up at 1.8 V;
  - `This is an eUICC card`, about 45 ms later.
  The same sequence is what the Windows driver already sends (power down, slot switch 0x46 {2, 3}, power up).
- **Modem debug messages under Windows.** The Qualcomm DiagRouter only forwards message masks to peripherals that are
  connected when the masks are set. The modem starts later than the client. `tools/cellular/q2qdiag.c` now asks for the
  SSID ranges again and re-sends the same masks at +10 to +120 s and then every 60 s.
- **Timing.** The first Windows attempts sent the power down while the modem was still probing the empty physical slot 2
  (1.8 V, then 3 V). The power down failed with error 3, and the GPIO switched to the eUICC in the middle of that probe.
  The driver now waits first (a chain of read-only slot-status queries) and only sends the switch if the power down
  succeeded.
- **The eUICC lives in the NXP NFC/eSE combo.** The modem calls it `combo_euicc`. In the device tree the NXP NFC controller
  (`pn547` on I2C at `0x2b`, with the `p61` eSE on SPI) takes:
  - its 1.8 V supply from `pm8350c_l13` (L13C);
  - its enable line (VEN) from TLMM GPIO 62.
- **What Android does with the combo.** In Android (`tools/cellular/euicc_hw_probe.sh`, read only), L13C is always on at
  1.8 V and the driver reports `en: 1, firm: 0, pvdd: 1`, whether the eSIM is on or off. Two experiments, with NFC switched off:
  - with no NFC session, the eUICC still works;
  - after a power cycle of the NFC controller through its own driver, with no NCI command at all
    (`tools/cellular/q2qnfcpwr.c`), it still works.
  So the eUICC needs power and VEN, not an initialized NFC stack.
- **What Windows had.** Under Windows L13C was off, with its setpoint at the DT `init-voltage` of 3.0 V, and GPIO 62 was an
  output driven low.
- **Fix in the UEFI.** `uefi/drivers/Q2qL13cVoteDxe` sends, at ReadyToBoot, the RPMh votes for `ldoc13` (cmd-db `0x41700`) in
  this order:
  1. 1800 mV, then HPM. A setpoint-only build was checked first: 1800 mV with the LDO still off, so the enable never gives
     3.0 V.
  2. Enable.
  3. A wait, then VEN as a GPIO output driven high with the DT `nfc_enable_active` configuration. The level is set before the
     output enable, so the line never glitches low.
- **Result.**
  - With a 1 ms wait between the supply and VEN, the eUICC still did not answer.
  - With 20 ms it does: `This is an eUICC card`, eUICC phase 2, the modem's LPA opens ISD-R and reads the EID and the
    profile list, and the driver reports slot 2 as an eUICC with a card present (`is_euicc 1`).
  - A read-only TLMM probe under Windows (`tools/cellular/q2qtlmmprobe.c`) shows that VEN stays high for the whole session.
- **Still to do:**
  - a second boot to confirm the 20 ms;
  - a daily UEFI with only this change;
  - letting Windows choose between the physical SIM and the eSIM, instead of switching at every boot;
  - profile management from Settings, through the driver's UICC low-level access.

## SIM choice from Settings and the eSIM profiles page (2026-12-13)

Windows has one cellular executor (the modem's logical slot 1). Choosing "SIM 1"/"SIM 2" in Settings sends MBIM slot mapping,
which the Qualcomm filter (QBI) turns into UIM `SWITCH_SLOT` (0x46) {logical 1, physical = index + 1}.

- **The bug in the stock path.** Before switching, QBI sends Windows ReadyState 0 (shown as the stack being off) and writes the
  next state into its cache without telling Windows. Only the card indications that follow a real switch bring Windows back.
  - With slot 2 empty, "SIM 2" maps line 1 to the empty contact.
  - "SIM 1" then finds no active physical slot, takes the "mapping is already in effect" shortcut, and switches nothing back.
  - Windows stays without mobile service until a reboot. The modem does not keep the mapping across reboots.
- **Daily fix (prov13g, `tools/cellular/mbbfilter/build_q2qmbbfilter_setguard.py`).** A switch to slot 2 is refused when the
  modem's own slot status (UIM 0x47) shows no card there. Windows keeps SIM 1.
- **Trial filter (prov22d, `tools/cellular/mbbfilter/build_q2qmbbfilter_prov22.py`):** "SIM 2" with slot 2 empty selects the
  eUICC.
  - Moving the eUICC onto line 1 directly (0x46 {1, 3}) does nothing: it shares the second contact through a mux.
  - The filter runs Android's sequence on line 2 inside Windows' own request: `POWER_DOWN(2)` -> 0x46 {2, 3} -> `POWER_UP(2)`.
    Only then does it answer, and line 2 is presented to Windows as slot 1.
  - "SIM 1" runs the same chain back to {2, 2}.
  - The chain never sends the "off" state nor writes the cache. Windows only follows the card indications of the real switch,
    so a chain that fails leaves Windows as it was.
- **ReadyState ordering.** Windows probes the eUICC (ATR, terminal capability, logical channel, APDUs) when ReadyState changes
  to 7 (NoEsimProfile).
  - Reporting 7 before the eUICC answers its ATR makes Windows try once, get an error and give up.
  - A repeated 7 is ignored.
  - The filter reports 0 until the ATR confirms an eUICC, then 7.
  - SimClass `Logical | Removable` is needed as well.
- **Result in trials.**
  - "SIM 2" -> NoEsimProfile in under 10 s and Windows probes the eUICC on its own (all APDUs `90 00`), with no service restart.
  - "SIM 1" -> registered with mobile data again.
  - With the earlier variant, Settings showed "Connect with eSIM" and the eSIM profiles page (add profile, profile list, EID,
    SM-DP address).
  - Android afterwards is unchanged: SIM 1 with data, the eSIM profile disabled.
  - With prov22d, choosing SIM 2 in Settings' own selector shows the eSIM profiles page; it is the daily filter since
    2026-12-13. Data on an eSIM profile is still to be checked.
- The builders patch the Qualcomm filter binary from the user's own BSP. They need the private helper module
  `build_q2qmbbfilter_prov.py` (assembler, disassembler and the earlier patch offsets), which is not published.
