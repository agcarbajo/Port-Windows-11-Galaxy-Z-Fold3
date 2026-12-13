@echo off
rem q2q FpSecure (2026-12-13): once per boot, in its own process, the secure start-up the fingerprint TA needs
rem (keymaster64 StrongBox start-up + HwVault credentials 0/1/11 from the K250A; q2qfp_secure.c). It waits up to 900 s
rem for q2qspss NVM READY of this boot. The WinBio adapter only reads the marker HKLM\SOFTWARE\q2qfp\Boot\SecureReady.
if not exist "%ProgramData%\q2qfp" mkdir "%ProgramData%\q2qfp"
"%~dp0q2q_fptest.exe" secure 900 > "%ProgramData%\q2qfp\secure-boot.log" 2>&1
echo exit %ERRORLEVEL% >> "%ProgramData%\q2qfp\secure-boot.log"
