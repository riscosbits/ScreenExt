# ScreenExt for RISC OS

`!ScreenExt` extends the RISC OS desktop to the HDMI1 output of a Raspberry Pi 4. Real Filer and application windows can move between screens. The primary display keeps the iconbar and standard error boxes.

Select the ScreenExt icon to start or stop the extension. The **Choices…** window offers RGB or BRG output, a shared desktop resolution and extension to the left or right. **Iconbar** keeps the bar on the primary screen by default and can span both screens as a single bar. HDMI1 retains its startup timing and firmware scales the desktop area while preserving its aspect ratio. Stop the extension before starting another HDMI1 client such as SimplPres Presenter Mode or ScreenTwo mirroring.

[Version 0.5](dist/0.5) automatically selects the tested softload modules for the official Pi 5.30 stable ROM and the supported Pi 5.31 builds. Its HostFS app directory contains the native ARM executable and the three supporting modules. [Installation guide](InstallationGuide.txt) · [Build and test instructions](BUILDING.md)

## Source layout

- [src](src) contains the Wimp app and the shared SecondScreen 0.19 output module.
- [riscos/!ScreenExt](riscos/!ScreenExt) contains the canonical app resources, including `!Sprites22,ff9`, and the guarded desktop startup loaders.
- [tools](tools) contains the build entry point, the BCMVideo and WindowManager patch generators and the ARM source they add.
- [tests](tests) contains native validation and desktop diagnostics.
- [vendor/ROOL](vendor/ROOL) contains the pinned upstream inputs used by the module builds. [Third-party notices](NOTICES.md)
