@echo off
rem CyberpunkArmada - extrae Cyberpunk 2077 (version Mac de GOG) para jugarlo en ArmadaOS.
cd /d "%~dp0"
powershell.exe -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0extractor.ps1"
echo.
pause
