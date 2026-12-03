# NOTICE

**WOA Helper q2q** is a reduced adaptation of **WOA Helper** for the Samsung Galaxy Z Fold3
(SM-F926B, codename q2q).

- Original repository: https://github.com/n00b69/woa-helper (reviewed at commit
  `0a74418244a261cf4a1a5ef802dd1e0eef535613`).
- License: WOA Helper License, Version 1.0. The upstream text is copied verbatim in `LICENSE`,
  SHA-256 `f010ccc0cc25d62393f09e5dea3234b1e90935eedd55f5a0449f32322637aafa`.
  Its two conditions apply to this folder:
  1. nothing related to WOA Helper or derived from it may be sold;
  2. credit and a link to the original repository must be kept.

## Credits of the original app (from the upstream readme)

- [KuatoDev](https://github.com/KuatoDev) made the original app.
- [Halal Beef](https://github.com/halal-beef) updated the original app.
- [Bibarub](https://github.com/bibarub) worked on the original app and wrote the USB host mode
  script and StA.
- [Marius586](https://github.com/Marius586) updated the original app, added features and
  refactored code.
- [Victoria Freeman](https://github.com/Victoria-Freeman) added features and refactored code.
- [M2K](https://github.com/remtrik) updated the app and refactored the whole codebase.
- [the sog](https://github.com/n00b69) updated Marius' fork and added features.
- [Ali](https://github.com/gixousiyq) helped refine the code.
- [Misha803](https://github.com/Misha803) tested the app.

## What is derived and what is new

| Part | Relation to upstream |
| --- | --- |
| Android quickboot, boot backup/restore and Windows mount flow (`android/`) | Same feature design and file layout as upstream: a UEFI folder, a backups folder, a mount point, and a reboot after flashing. Rewritten in plain Java plus a root `sh` back end, without libsu or the upstream toolbox. Its own q2q checks are added. |
| `android/assets/q2q_dualboot.sh` | New. It is the only code that touches block devices, and it only ever writes `boot`. |
| `windows/q2q_switch_to_android.c` | New, independent implementation of the "Switch to Android" (StA) role. No code from `n00b69/sta` is used, because that repository has no license file. The disk identity and bounded write follow this project's `scripts/q2q_recovery_return.c`. |

None of the upstream binary assets are included or executed. That covers `sta.exe`, `sdd.exe`,
`mount.ntfs`, `libntfs-3g.so`, the DBKP blobs, devcfg images and the Windows tools.
