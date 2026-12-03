# ScreenExt for RISC OS

`!ScreenExt` extends the RISC OS desktop to the HDMI1 output of a Raspberry Pi 4. Real Filer and application windows can move between screens. The primary display keeps the iconbar and standard error boxes.

Select the ScreenExt icon to start or stop the extension. The **Choices…** window offers RGB or BRG output, a shared desktop resolution and extension to the left or right. **Iconbar** keeps the bar on the primary screen by default and can span both screens as a single bar. HDMI1 retains its startup timing and firmware scales the desktop area while preserving its aspect ratio. Stop the extension before starting another HDMI1 client such as SimplPres Presenter Mode or ScreenTwo mirroring.

[ScreenExt 0.5.2](dist/0.5.2) supports desktop refresh rates from Monitor Definition Files. The update was tested on a Pi 4 with the Generic MDF at 1920 × 1080, 30 Hz. The `!!!ScrnExt` startup was verified on RISC OS 5.30 stable and a 5.31 build with the November 2026 WindowManager. [Installation guide](dist/0.5.2/InstallationGuide.txt) · [Build and test instructions](BUILDING.md)

## Source layout

- [src](src) contains the Wimp app and the shared SecondScreen 0.19 output module.
- [riscos/!ScreenExt](riscos/!ScreenExt) contains the app resources, including `!Sprites22,ff9`, and the PreDesk loader.
- [riscos/legacy-arming](riscos/legacy-arming) preserves the earlier startup scripts for reference.
- [tools](tools) contains the build entry point, the BCMVideo and WindowManager patch generators and the ARM source they add.
- [tests](tests) contains native validation and desktop diagnostics.
- [vendor/ROOL](vendor/ROOL) contains the pinned upstream inputs used by the module builds. [Third-party notices](NOTICES.md)
