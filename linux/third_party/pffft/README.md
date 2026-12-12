# PFFFT

Julien Pommier's PFFFT ("a pretty fast FFT"), as it is, from <https://bitbucket.org/jpommier/pffft> at commit
67a4a6a113179ab4ac398298f46fce8dd60498dc (2026-10-16): `pffft.c` and `pffft.h`, unchanged. Its licence, FFTPACK's
(BSD-style), is at the top of both files; THIRD_PARTY_NOTICES.md repeats it.

The Linux build's Darwin layer does vDSP's complex FFT with it (`linux/darwin/dw_accelerate.c`), where the Mac has
Apple's Accelerate. Neither the Mac edition nor Learn & Play uses it.
