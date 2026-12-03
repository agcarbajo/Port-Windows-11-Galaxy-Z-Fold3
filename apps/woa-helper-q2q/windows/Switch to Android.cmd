@echo off
rem q2q dualboot v2 (2026-11-29): double-click, accept UAC, the phone switches to Android at once (no typed confirmation).
rem All write guards are in q2q_switch_to_android (identity, hashes, exact-size boot write, one readback); see switch-to-android.ps1.
net session >nul 2>&1 || (powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs" & exit /b)
powershell -NoProfile -ExecutionPolicy Bypass -File "%SystemDrive%\q2q-dualboot\switch-to-android.ps1"
if errorlevel 1 (echo. & echo No se ha cambiado a Android. & pause)
