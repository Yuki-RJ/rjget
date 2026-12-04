@echo off
rem Builds rjget (the Amiga executable, no extension) with the toolchain of Bartman's amiga-debug.
setlocal
for /d %%D in ("%USERPROFILE%\.vscode\extensions\bartmanabyss.amiga-debug-*") do set "EXT=%%~sD"
set "PATH=%EXT%\bin\win32;%EXT%\bin\win32\opt\bin;%PATH%"
cd /d "%~dp0"
m68k-amiga-elf-gcc -m68000 -Os -nostdlib -Wall -Wextra -Wno-volatile-register-var -Wno-array-bounds -fomit-frame-pointer -fno-exceptions -ffunction-sections -fdata-sections -Wl,--emit-relocs,--gc-sections,-Ttext=0 rjget.c -o rjget.elf || goto :end
elf2hunk rjget.elf rjget
:end
pause
