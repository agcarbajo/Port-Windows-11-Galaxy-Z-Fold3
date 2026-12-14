# Sustained load: CPU throttling, Android builds, GPU

These notes are from 2026-12-14, on the daily image with no desktop session; everything ran as SYSTEM from a trial hook. The
app-mix part (browser tabs, chat apps, Steam, Android Studio's window, animations) is still to be measured.

## CPU: the big clusters throttle under load

`tools/q2q_anim_probe.cpp canary` times a fixed integer loop on CPU 0, 4 and 7 (A55, A78, X1) every few seconds. It
reports two numbers per core, as a percentage of the best clock seen in the boot:

- warm: after 50 ms of spinning, which is what the cluster can deliver;
- cold: the first burst, which is what a short UI burst gets.

Measured with busy threads pinned to one cluster at a time:

| Load | A55 | A78 | X1 | Hottest CPU sensor |
|---|---|---|---|---|
| 1 thread on the X1 | 97 % | 80 % | 84 % | 87 C |
| 4 threads on the A55 | 97 % | 75 % (min 30 %) | 53 % (min 31 %) | 86 C |
| all 8 cores | 98 % | 59-78 % (min 30 %) | 64-82 % (min 31 %) | 86 C |
| 60 s idle afterwards | 99 % | 100 % | 100 % | 64 C |

The hottest CPU sensor stays at about 85-86 C. Above that, the A78 and X1 drop as low as their lowest frequency row
(~710/845 MHz), even when only the A55 are busy. Windows has no CPU idle states or OS frequency control on this port (PPM
"None"), so the cores keep the clocks the firmware set and the SoC heats up quickly.

## Android builds: use a native ARM64 JDK

Android Studio for Windows is an x64 app. On this phone its bundled runtime and any JDK that Gradle downloads by itself
are x64 too, so they run under emulation.

A Kotlin Multiplatform project (AGP 9.1, Kotlin 2.4, Gradle 9.5) asks for an Azul Zulu 21 daemon JVM. The full
`assembleDebug --rerun-tasks` build (59 tasks) took:

| Daemon JDK | Cold daemon | Warm daemon |
|---|---|---|
| Zulu 21 x64 (emulated) | not finished in 470 s | - |
| Zulu 21 ARM64 (native) | 3 min 53 s | 1 min 44 s |
| Zulu 21 ARM64, build folders excluded from Defender | 3 min 29 s | 1 min 21 s |

Gradle's own JDK download also failed here: it chose the x64 Zulu, and moving it out of the temporary folder gave
"access denied".

The fix needs no project change. Unpack the official Zulu 21 `win_aarch64` zip into `%USERPROFILE%\.jdks\`. Gradle
detects that folder by itself, and with Studio's x64 runtime as the launcher, the daemon then runs on the ARM64 JDK
(`gradlew javaToolchains` shows aarch64). Microsoft Defender exclusions for these folders cut another 20-25 %:

- `.gradle`
- `.jdks`
- the projects folder
- the Android SDK
- Studio's system folder

## GPU under sustained load

An off-screen Direct3D 11 load (a full-screen pixel shader) starts at 30 fps and settles at 21.5 fps after about 20 s. At
88 C the miniport's thermal cap keeps the GPU at its 443 MHz level most of the time. It stays the same with all 8 CPU
cores busy. There were no TDRs and no crashes.

## CPU idle states (not adopted)

Moving the eight processors under processor containers (`ACPI0010`) and adding `_LPI` states from this phone's device tree
(core WFI / rail power collapse, L3 power collapse) was tried on 2026-12-14:

- With the containers, Windows reports "ACPI LPI" idle states and "Power Engine Plugin" performance states: the Qualcomm PEP
  takes over CPU frequency, but its table has max = min (300 / 710 MHz), so every core stays at its lowest clock. Cool, but a
  build is 1.8x slower.
- With the PEP's processor management off (`qcpep\Parameters\EnableProcessorManagement = 0`) the idle states work at full clocks
  (the A55 cores power-collapse 75-90 % of the time at idle), but the idle temperature does not change measurably with the lock
  screen on.

