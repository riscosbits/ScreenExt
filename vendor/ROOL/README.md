# RISC OS Open build inputs

The WindowManager and BCMVideo inputs come from the RISC OS Open BCM2835 development source used for ScreenExt. This directory keeps the source and resources for the native module builds with their upstream licence files. [RISC OS Open source archives](https://www.riscosopen.org/content/downloads/risc-os-tarballs#bcm2835dev)

`HEADER-ORIGINS.tsv` records where each exported assembly header came from in that source tree. The staged build applies the ScreenExt changes to working copies using `tools/stage_wimp.py` and `tools/stage_singlepage.py`.
