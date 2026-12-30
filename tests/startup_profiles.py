"""Generate a read-only RPCEmu selector test from the production BASIC loader.

Run with the path to an isolated HostFS root. Supply a raw April WindowManager
as WF752,ffd there. Other fixture names and usage are in startup_profiles.md.
"""

from pathlib import Path
import sys


LOADER = Path(__file__).resolve().parents[1] / "riscos/!ScreenExt/!!!ScrnExt,ffb"


def generate(root):
    source = LOADER.read_text(encoding="ascii").splitlines()

    def extract(first, last):
        return "\n".join(line for line in source if line and
                         first <= int(line.split()[0]) <= last)

    cases = []
    for leaf in ("WF752", "W1964", "W36F5", "W64A2", "WABB6", "WC1A3", "M234A"):
        path = root / (leaf + ",ffd")
        if leaf != "WF752" and not path.exists():
            continue
        size, prefix = ((0x20C80, "20C80/694/") if leaf == "M234A"
                        else (0x20B48, "20B48/283F/"))
        if path.stat().st_size != size:
            raise ValueError(f"Unexpected length for {leaf}")
        cases.append(f'{40 + len(cases)} PROCfixture("{leaf}",&{size:X},"{prefix}{leaf[1:]}")')

    # Supply a RAM buffer in place of a validated Pi ROM address. Keep the
    # production split, CRC calls, selector, logging and DATA rows verbatim.
    program = f'''10 root$="HostFS::HostFS.$.":log%=OPENOUT(root$+"Result")
20 ON ERROR PROCline("FAIL at "+STR$(ERL)+" "+REPORT$):CLOSE#log%:QUIT
30 DIM off%(4),buf% &21000:base%=buf%+&100:v$="37A4/ECC7/2AE1":s$="3760/59E5/4754":count%=0
{chr(10).join(cases)}
50 OSCLI "Load "+root$+"WF752 "+STR$~base%
60 RESTORE 1500
70 FOR k%=1 TO 4:READ off%(k%):NEXT
80 FOR k%=1 TO 4
90 FOR j%=-1 TO 8
100 PROCedit(off%(k%)+j%,j%=0 OR (j%>=4 AND j%<=7))
110 NEXT:NEXT
120 PROCedit(&400,FALSE):PROCedit(&105A4,FALSE):PROCedit(&20B47,FALSE)
130 PROCexpect("unknown","20B48/283F/8509",base%,FALSE)
140 PROCexpect(v$,"20B48/0000/8509",base%,FALSE)
150 PROCexpect(v$,"20B44/283F/8509",base%,FALSE)
160 PROCline("PASS "+STR$(count%)+" selector checks"):CLOSE#log%:QUIT
200 DEF PROCfixture(leaf$,n%,raw$)
210 OSCLI "Load "+root$+leaf$+" "+STR$~base%
220 IF FNsig(base%,n%)<>raw$ THEN ERROR 201,"Unexpected fixture "+leaf$
230 PROCline("Testing "+raw$)
240 PROCexpect(v$,raw$,base%,TRUE):PROCexpect(s$,raw$,base%,n%=&20B48)
250 ENDPROC
300 DEF PROCedit(offset%,allowed%)
310 LOCAL addr%,raw$:addr%=base%+offset%:?addr%=?addr% EOR 1
320 raw$=FNsig(base%,&20B48)
330 PROCexpect(v$,raw$,base%,allowed%)
340 IF raw$<>FNsig(base%,&20B48) THEN ERROR 201,"Selector modified fixture"
350 ?addr%=?addr% EOR 1
360 ENDPROC
400 DEF PROCexpect(video$,raw$,ptr%,allowed%)
410 LOCAL result$:result$=FNpair(video$,raw$,ptr%)
420 IF (result$<>"")<>allowed% THEN ERROR 201,"Wrong decision "+video$+" "+raw$
430 IF allowed% AND (driverFile$<>"BCMSoft" OR wimpFile$<>"WimpView") THEN ERROR 201,"Wrong patch files"
440 count%+=1
450 ENDPROC
690 DEF FNsig(base%,size%)
{extract(700, 920)}
{extract(1090, 1230)}
1500 DATA &19314,&19C54,&19DBC,&19F78
'''
    (root / "Check,fff").write_bytes(program.encode("ascii"))


if __name__ == "__main__":
    generate(Path(sys.argv[1]))
