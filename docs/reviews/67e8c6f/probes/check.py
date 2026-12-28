"""Check the archived excerpts only. Does not launch hardware or app tests."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
def read(name):
    data = (root / 'evidence' / (name + '.txt')).read_text(encoding="utf-8-sig")
    if re.search(r'(?i)[a-z]:[\\/]|(?:pid|hwnd)[ =]\d+|\b[0-9a-f]{64}\b', data):
        raise ValueError(f'Check redaction of {name}')
    return data

def expect(data, pattern, count=1):
    hits = re.findall('^' + pattern, data, re.M)
    if len(hits) != count:
        raise ValueError(f'{pattern!r} matches {len(hits)} rows, expected {count}')
    return hits

red, blue = read('rouge-worker'), read('bleue')
xr, xb = read('contre-rouge'), read('contre-bleu')
trials = read('variants')
before, trials = trials.split('\nVARIANTS\n')
after, dense = trials.split('\nDENSE\n')
expect(blue, r'B1 dx=12 dy=-?12 width=8 factor=2 .*midpoint_lost=36 midpoint_trail=0', 2)
expect(xb, r'V1 original grid=\d+ shift=16 lost=64 background=64 outside=0', 2)
expect(xb, r'V1 previous grid=80 shift=16 lost=64 ')
expect(after, r'B1 dx=12 dy=-?12 width=8 factor=2 .*midpoint_lost=0 midpoint_trail=0', 2)
expect(dense, r'B1 dx=12 dy=-?12 width=8 factor=4 .*integer_shift_errors=2 ', 2)
expect(blue, r'B2 (cold|expired) .*corrected=0 .*track_ON=1 monitor_ON=1 free_ON=0', 2)
expect(xb, r'V2 200ms .*corrected=0 .*on=1 proposed_on=0')
expect(xb, r'V2 150ms .*corrected=1 .*on=1 proposed_on=1')
expect(after, r'B2 (cold|expired) .*track_ON=0 monitor_ON=0 free_ON=0', 2)
expect(after, r'B2 (exact|recovery) .*track_ON=1 monitor_ON=1 free_ON=0', 2)
expect(blue, r'B3 corrected=3/5 correctionAgeP50=20\.000 .*median=40')
expect(xb, r'V3 corrected=5/7 correctionAgeP50=12\.000 corrected_P50=24')
expect(after, r'B3 corrected=3/5 correctionAgeP50=40\.000')
expect(blue, r'B4 \w+ conflict=1 .*runtime=F8 global_reloaded=F8', 2)
expect(xb, r'V4 active=1 deny=1 .*runtime=F9 disk_unlinked=F9')
expect(after, r'B4 \w+ conflict=1 .*runtime=F8 global_reloaded=Ctrl \+ Alt \+ E', 2)
expect(red, r'R1 .*state_gen=0 first=1 corrected=1 same_preview=1', 2)
expect(xr, r'XR1 change_preference=0 .*old_preview=1 first=1 corrected=1 .*resumed_gen=7')
expect(dense, r'R1 .*state_gen=1 first=0 corrected=0 same_preview=0 .*resumed_pixel=92', 3)
expect(red, r'R2 .*accepted_pixel=64 .*refresh_pixel=91', 2)
expect(xr, r'XR2 refused_exact=1 .*sink_pixel=64 preview_pixel=93 presented=0')
expect(red, r'R3 budget_change=1 sink_ok=16 report_ok=15 .*state_cancelled=9 rows_cancelled=5')
expect(xr, r'XR3 .*budget=100->8 .*accepted_gap=2 generated_gap=2 cancelled_gap=1 passes_gap=3')
expect(blue, r'B5 freeze=1 .*rows_generated=0 status_cancelled=4 rows_cancelled=0')
expect(xb, r'V5 .*freeze=1 accepted=1 generated=1 rows=0 cancelled=2 rows_cancelled=0')
cold = read('cold')
for mode, gen in [('baseline',0),('prewarm',1)]:
    times = expect(cold, rf'mode={mode} budget=20 frame=4 generated={gen} cancelled={1-gen} after_ms=([\d.]+)',3)
    print(mode, 'frame 4, ms', times)
expect(read('loss'), r'loss async=[01] chain=100 lost=1 steps=1 retry=(sync pixel=92|none) shutdown=ok',4)
expect(read('ctest'), r'\s*\d+/20 Test .*Passed',20)
expect(read('controls'), r'PASS \w+',7)
expect(read('controls'), r'--(design|profile)-test rc=0',2)
expect(read('depth'), r'(reset|pan) estimated-vs-flat MAE=0 max=0 changed_RGB8=0',2)
expect(read('cadence'), r'fast n=100 passes=5 .*evaluations=245 reused=97 ')
for doc in root.glob('*.md'):
    for path in re.findall(r'\]\(([^)#]+)', doc.read_text(encoding='utf-8')):
        if '://' not in path and not (doc.parent / path).is_file():
            raise ValueError(f'{doc.name} missing {path}')
print('Archived controls, red/blue findings, cross-checks, trial excerpts and file links OK')
