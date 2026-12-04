@echo off
chcp 65001 >nul
rem Extrae Cyberpunk 2077 (macOS, GOG) en una carpeta lista para la Odin.
rem Cambia estas dos rutas si hace falta:
set "SRC=F:\Descargas\CYBERPUNK MAC"
set "OUT=F:\Cyberpunk2077"

echo Origen:  %SRC%
echo Destino: %OUT%
echo.
py "%~dp0gog_mac_extract.py" install "%SRC%" "%OUT%"
echo.
echo Si pone "Ejecutable del juego: OK", envia la carpeta %OUT% a la microSD de la Odin.
pause
