# ScreenExt for RISC OS

`!ScreenExt` extends the RISC OS desktop to the HDMI1 output of a Raspberry Pi 4. Real Filer and application windows can move between screens. The primary display keeps the iconbar and standard error boxes.

Select the ScreenExt icon to start or stop the extension. The **Choices…** window offers RGB or BRG output, a shared desktop resolution and extension to the left or right. **Iconbar** keeps the bar on the primary screen by default and can span both screens as a single bar. HDMI1 retains its startup timing and firmware scales the desktop area while preserving its aspect ratio. Stop the extension before starting another HDMI1 client such as SimplPres Presenter Mode or ScreenTwo mirroring.

ScreenExt 0.5.9 centres the Iris browser and the Iris and Impression Style startup banners on HDMI0. Impression Style pages open inside their frames, successive documents are offset, and the first missing-font warning appears on the primary monitor. [Release](https://github.com/riscosbits/ScreenExt/releases/tag/v0.5.9) · [Installation guide](InstallationGuide.txt) · [Build and test instructions](BUILDING.md)

## Source layout

- [src](src) contains the Wimp app and the shared SecondScreen 0.19 output module.
- [riscos/!ScreenExt](riscos/!ScreenExt) contains the app resources, including `!Sprites22,ff9`, and the PreDesk loader.
- [riscos/legacy-arming](riscos/legacy-arming) preserves the earlier startup scripts for reference.
- [tools](tools) contains the build entry point, the BCMVideo and WindowManager patch generators and the ARM source they add.
- [tests](tests) contains native validation and desktop diagnostics.
- [vendor/ROOL](vendor/ROOL) contains the pinned upstream inputs used by the module builds. [Third-party notices](NOTICES.md)

## Licence

ScreenExt and SecondScreen are licensed under the [Apache License, Version 2.0](LICENSE). This covers the original project work and the ScreenExt modifications. WimpView derives from the Apache-licensed WindowManager. BCMSoft derives from BCMVideo, which contains both Apache 2.0 and BSD 3-Clause material.

See [third-party notices](NOTICES.md) for the BSD 3-Clause terms, including the BCMSupport and VCHIQ protocol definitions. Files under [vendor/ROOL](vendor/ROOL) retain their upstream licences. Keep the Licence and Notices files inside !ScreenExt when redistributing the application.
