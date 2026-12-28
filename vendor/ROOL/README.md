# RISC OS Open build inputs

The WindowManager and BCMVideo inputs come from the RISC OS Open BCM2835 development source used for ScreenExt. This directory keeps the source and resources for the native module builds with their upstream licence files. [RISC OS Open source archives](https://www.riscosopen.org/content/downloads/risc-os-tarballs#bcm2835dev)

`HEADER-ORIGINS.tsv` records where each exported assembly header came from in that source tree. The staged build applies the ScreenExt changes to working copies using `tools/stage_wimp.py` and `tools/stage_singlepage.py`.

## Upstream licences

These build inputs retain their own licences and file headers. The top-level Apache licence covers ScreenExt's original work. See [third-party notices](../../NOTICES.md) for the BSD 3-Clause components and headers.

The SDFS, SDHCIDevice and SDIO headers in the exported header set are CDDL 1.0 source files. Their [SDFS licence](RiscOS/Sources/FileSys/SDFS/SDFS/LICENCE) and [SDIODriver licence](RiscOS/Sources/HWSupport/SD/SDIODriver/LICENCE) accompany the sources. These headers are not distributed in the application ZIP.
