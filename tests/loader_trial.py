"""Write a non-loading RISC OS BASIC test to an isolated HostFS root.

Use raw module bodies (no length word), named as below by second CRC.
Run BASIC -quit HostFS::HostFS.$.TrialCheck and read TrialLog.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1])
source = Path(__file__).resolve().parents[1] / "riscos/!ScreenExt/!!!ScrnExt,ffb"
lines = source.read_text(encoding="ascii").splitlines()
numbers = [int(x.split()[0]) for x in lines if x]
assert numbers == sorted(set(numbers))
assert max(map(len, lines)) < 240
assert all("RMLoad" not in x for x in lines if x and int(x.split()[0]) >= 400)
fixtures = ["M2AE1", "M4754", "M234A", "WF752", "W36F5", "W1964", "WABB6", "W64A2", "WC1A3"]
for leaf in fixtures:
    size = {"M2AE1": 0x37A4, "M4754": 0x3760, "M234A": 0x20C80}.get(leaf, 0x20B48)
    assert (root / (leaf + ",ffd")).stat().st_size == size

program = '''10 root$="HostFS::HostFS.$.":log%=OPENOUT(root$+"TrialLog")
20 ON ERROR PROCline("FAIL at "+STR$(ERL)+" "+REPORT$):CLOSE#log%:QUIT
30 DIM vb% &4000,wb% &21000,p% 27:n%=0
40 PROCtest(FNboard=0)
50 PROCtest(FNsupported(&C03112)):PROCtest(FNsupported(&C03130)):PROCtest(FNsupported(&C03141))
60 PROCtest(NOT FNsupported(&C04170)):PROCtest(NOT FNsupported(&403112)):PROCtest(NOT FNsupported(&C02112)):PROCtest(NOT FNsupported(&C03150))
70 !p%=28:p%!4=&80000000:p%!8=&10002:p%!12=4:p%!16=&80000004:p%!20=&C03112:p%!24=0
80 PROCtest(FNrevision(p%)=&C03112)
90 FOR j%=0 TO 24 STEP 4:IF j%<>20 THEN p%!j%=p%!j% EOR 1:PROCtest(FNrevision(p%)=0):p%!j%=p%!j% EOR 1
100 NEXT
110 PROCtest(FNromsize(0)=0):PROCtest(FNromsize(vb%)=0)
120 PROCload("M2AE1",vb%):v$=FNversion(vb%,&37A4,"BCMVideo"):PROCtest(v$="0.63")
130 PROCtest(FNsignature(vb%,&37A4)="37A4/ECC7/2AE1")
140 PROCload("M234A",wb%):w$=FNversion(wb%,&20C80,"WindowManager"):PROCtest(w$="5.88")
150 PROCtest(FNpair(v$,&37A4,w$,&20C80)<>""):PROCtest(FNpair("0.62",&3760,w$,&20C80)="")
160 PROCtest(FNpair(v$,&37A4,w$,&20B48)=""):PROCtest(FNpair(v$,&37A0,w$,&20C80)="")
170 PROCtest(FNpair("0.630",&37A4,w$,&20C80)=""):PROCtest(FNpair(v$,&37A4,"5.89",&20C80)="")
180 PROCload("M4754",vb%):v$=FNversion(vb%,&3760,"BCMVideo"):PROCtest(v$="0.62")
190 PROCtest(FNsignature(vb%,&3760)="3760/59E5/4754")
''' + "\n".join(f'{200+i} PROCwimp("{leaf}")' for i, leaf in enumerate(fixtures[3:])) + '''
210 a$=FNsignature(wb%,&20B48):wb%?&12000=wb%?&12000 EOR 1
220 PROCtest(a$<>FNsignature(wb%,&20B48)):PROCtest(FNpair(v$,&3760,FNversion(wb%,&20B48,"WindowManager"),&20B48)<>"")
230 wb%!16=&20B48:PROCtest(FNfield(wb%,&20B48,16)="")
240 wb%!16=-1:PROCtest(FNfield(wb%,&20B48,16)="")
250 ON ERROR IF ERR=201 AND REPORT$="Invalid ROM module name for WindowManager" THEN PROCline("PASS "+STR$(n%+1)+" loader checks"):CLOSE#log%:QUIT ELSE PROCline("FAIL "+REPORT$):CLOSE#log%:QUIT
260 a$=FNversion(vb%,&3760,"WindowManager"):ERROR 202,"Accepted wrong name"
300 DEF PROCtest(ok%)
310 n%+=1:IF NOT ok% THEN ERROR 201,"Check "+STR$(n%)
320 ENDPROC
330 DEF PROCload(leaf$,ptr%)
340 OSCLI "Load "+root$+leaf$+" "+STR$~ptr%
350 ENDPROC
360 DEF PROCwimp(leaf$)
362 LOCAL w$
364 PROCload(leaf$,wb%):w$=FNversion(wb%,&20B48,"WindowManager")
366 PROCtest(FNsignature(wb%,&20B48)="20B48/283F/"+MID$(leaf$,2))
368 PROCtest(w$="5.87")
370 PROCtest(FNpair(v$,&3760,w$,&20B48)<>""):PROCtest(FNpair("0.63",&37A4,w$,&20B48)<>"")
372 PROCtest(driverFile$="BCMSoft" AND wimpFile$="WimpView")
374 ENDPROC
''' + "\n".join(x for x in lines if x and int(x.split()[0]) >= 400) + "\n"
(root / "TrialCheck,fff").write_bytes(program.encode("ascii"))
