@echo off
setlocal
cd /d "%~dp0"

set "GXX=g++"
set "WINDRES=windres"
if exist "C:\mingw64\bin\g++.exe" set "GXX=C:\mingw64\bin\g++.exe"
if exist "C:\mingw64\bin\windres.exe" set "WINDRES=C:\mingw64\bin\windres.exe"

if not exist "build" mkdir "build"

echo [1/3] Compiling resources...
"%WINDRES%" -I src src\app.rc -O coff -o build\app.res
if errorlevel 1 goto fail

echo [2/3] Building GUI: OpenBGI-NSP-Packer.exe ...
"%GXX%" -std=c++17 -O2 -Wall -Wextra -municode -mwindows -static -static-libgcc -static-libstdc++ -Wl,--no-insert-timestamp -Isrc src\gui.cpp src\packer.cpp build\app.res -o OpenBGI-NSP-Packer.exe -lcomctl32 -lcomdlg32 -lole32 -luuid -lshell32 -lbcrypt -lgdiplus -lgdi32 -luser32 -lversion
if errorlevel 1 goto fail

echo [3/3] Building CLI: OpenBGI-NSP-CLI.exe ...
"%GXX%" -std=c++17 -O2 -Wall -Wextra -municode -static -static-libgcc -static-libstdc++ -Wl,--no-insert-timestamp -Isrc src\cli.cpp src\packer.cpp -o OpenBGI-NSP-CLI.exe -lbcrypt -lgdiplus -lgdi32 -luser32 -luuid -lole32 -lversion
if errorlevel 1 goto fail

echo.
echo Build OK:
echo   OpenBGI-NSP-Packer.exe
echo   OpenBGI-NSP-CLI.exe
exit /b 0

:fail
echo.
echo Build FAILED.
exit /b 1
