# ScreenExt startup selector checks

[RB-000013](https://easybug.riscosbits.co.uk/index.php?r=issue&ref=RB-000013)
reports BCMVideo `37A4/ECC7/2AE1` and WindowManager `20B48/283F/8509`.
The profile lookup stops before either RMLoad. The full-width warning
in ExtLog follows because the stock modules are still active.

## Automated comparison

The official [0.5.4](https://github.com/riscosbits/ScreenExt/releases/tag/v0.5.4)
and [0.5.9](https://github.com/riscosbits/ScreenExt/releases/tag/v0.5.9)
ZIPs have byte-identical `!ScreenExt/!!!ScrnExt` files. Both have SHA-256
`f9728edb013ce2d2ed16c82f01be38cdec16efef0e89cca336e8501d9f171978`.

Six local stock WindowManager images with prefix `20B48/283F/` and
suffixes `F752`, `1964`, `36F5`, `64A2`, `ABB6` and `C1A3` compared
byte for byte equal after clearing just five bytes at each of four
WIMPSymbol resource records. Their load words start at module offsets
`19314`, `19C54`, `19DBC` and `19F78` in hex. Clear offsets +0 and +4
through +7 at each record in a comparison copy. The second half starts
at `105A4` and gives OS_CRC `3DE6` with those bytes zeroed.
The loader feeds zeros into the CRC without writing to the module.

## RISC OS 5.30 in RPCEmu

* Replayed the two published fingerprint strings through lines 90–120,
  FNpair and the profile table from each released loader. Both produced
  `No tested ScreenExt pair for these ROM modules`.
* The patched selector passed all 60 decisions with the fixtures below.
  These cover both BCMVideo signatures, the April and November layouts,
  all 20 date bytes individually, surrounding bytes including filetypes,
  other changes in each half, and unknown BCMVideo, size or first CRC.
* Separate runs through the patched log and error paths selected 5.31
  for `64A2` and 5.30 for `36F5`. Flipping a bit at offset `11000`
  in a copy of `F752` gave a second-half result of `D6E4` after excluding
  dates. The loader rejected it before loading either patch.

To repeat the selector checks, use an isolated HostFS root.

1. Supply raw stock WindowManager module bodies without the ROM length
   word. Name the required April image `WF752,ffd`. Optional April images
   are `W1964,ffd`, `W36F5,ffd`, `W64A2,ffd`, `WABB6,ffd` and `WC1A3,ffd`.
   The optional November image is `M234A,ffd` (`20C80/694/234A`).
   The images are local test inputs and are excluded from this repository.
2. Run `python tests/startup_profiles.py <HostFS-root>` on the host.
3. In RISC OS run `BASIC -quit HostFS::HostFS.$.Check`. Read
   `HostFS::HostFS.$.Result`. Expect 48 checks with just WF752 and two
   more per optional image. The harness substitutes RAM for the validated
   module address and supplies BCMVideo signatures. It never loads a patch.

## Physical hardware and outstanding checks

No hardware test was performed for this change. The exact `8509` module
was unavailable. Its raw suffix alone cannot establish that only dates
changed. The fallback must reject it if its second half fails the new check.

On the affected Pi, back up the existing PreDesk loader. Put the proposed
`!!!ScrnExt` (filetype `&FFB`) inside the installed app, run Install and
restart normally. Check StartupLog for the original pair, the font-date
result, the selected profile and `DONE: both ScreenExt modules loaded`.
Check extension and release on HDMI1. If the check fails, retain the full
StartupLog for diagnosis. Restore the backed-up loader and restart to revert.

[RB-000014](https://easybug.riscosbits.co.uk/index.php?r=issue&ref=RB-000014)
reports success after reverting to 0.5.4. The official loaders make the same
decision for the same inputs. Compare fresh StartupLog and ExtLog files
from both runs, the actual PreDesk copies and whether 0.5.4 was a trial.
If both loads succeeded, investigate the later extension path separately.
