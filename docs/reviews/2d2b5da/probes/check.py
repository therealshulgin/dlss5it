"""Verify the documented observations on 2d2b5da. A matching baseline means defects reproduced."""
import sys
from pathlib import Path

directory = Path(sys.argv[1])

def read(name):
    return (directory / (name + ".txt")).read_text(encoding="utf-8-sig", errors="replace")

def expect(tag, text, *parts):
    for part in parts:
        if part not in text:
            raise SystemExit(f"{tag}: missing evidence {part!r}")
    print(tag, "OK")

worker = read("worker")
controller = read("shaders")
blue = read("blue")
expect("R1", worker, "inferences=2 input1=64 input2=192 output2=192",
       "inferences=1 input1=64 input2=192 output2=64")
expect("R2", controller, "B=97 confidence=1 prior R=1.25 reused R=1 RGB8 R at gain .5=197 same=12288/12288",
       "B=96 confidence=1 prior R=1.25 reused R=1.25 RGB8 R at gain .5=242 same=12288/12288")
expect("R3", controller, "480ms dt=500ms scale=0.5 limited=1", "480ms dt=501ms scale=1 limited=0")
expect("R4", controller, *[f"setting={n} dt=31.25ms display=60Hz avg requested=64/s" for n in (0, 6)])
recovery = read("recovery").split("queued=12")
if len(recovery) != 2 or recovery[1].count("recovered=0 cache recreated=0") != 3:
    raise SystemExit("R5: expected three failed attempts with a full queue")
expect("R5 control", recovery[0], "queued=11", "recovered=1 cache recreated=1")
for half, mfg in [(1, 1), (0, 2)]:
    expect("B1", worker, f"half={half} mfg={mfg} compare=1 frozen=1 paused=1 iterations=3->1 modelCalls=9->12")
expect("B1 control", worker, "half=0 mfg=1 compare=1 frozen=1 paused=1 iterations=3->3 modelCalls=9->9")
expect("B2", worker, "B2 distinct=1->7 live=1", "0x80070003) persistent=1")
expect("B2 panel", blue, "B2 badge before=1 after=0 live=1")
expect("B3", blue, "B3 full=1 suspended=1 backDisabled=1 waitingFor=90000ms timeoutAge=0ms")

if "--trial" in sys.argv:
    trial = read("trial-shaders")
    expect("Trial R2", trial, "B=97 confidence=1 prior R=1.25 reused R=1.25 RGB8 R at gain .5=242 same=12288/12288")
    expect("Trial R3", trial, "480ms dt=501ms scale=0.5 limited=1", "15ms dt=2000ms scale=1 limited=0")
    expect("Trial R5", read("trial-recovery").split("queued=12")[-1], "reset attempt 1 recovered=1 cache recreated=1")
    if read("trial-worker").count("iterations=3->3 modelCalls=9->9") != 6:
        raise SystemExit("Trial B1: expected six stable paused-loop comparisons")
    expect("Trial B1", read("trial-worker"), "half=0 mfg=2 compare=0", "half=1 mfg=1 compare=1")
    expect("Trial existing tests", read("trial-policies") + read("trial-regression"),
           "Live performance policies OK", "occlusion and HUD OK")
