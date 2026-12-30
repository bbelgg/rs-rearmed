Wine's msvcr100 and msvcp100 (the C and C++ runtime of Visual C++ 2010), made for RS Re-ARMed's Learn & Play.

msvcr100.dll and msvcp100.dll are built from Wine 11.0 as the RS Re-ARMed project changed it on 2026-12-24. The C in msvcr100/
and msvcp100/ is their code, translated by the project's recompiler. imports.txt lists what that code asks of Windows.

All of it is under the GNU Lesser General Public License, version 2.1 or later (COPYING.LIB; LICENSE, AUTHORS: Wine's).
The mathematics is musl's, under the MIT licence (COPYRIGHT.musl). A few helpers for 64-bit division are from GCC's
runtime library, under its runtime library exception.

The source: https://dl.winehq.org/wine/source/11.0/wine-11.0.tar.xz, and the changes and the scripts that make this file,
in win-x86/crt/wine of https://github.com/bbelgg/rs-rearmed.
