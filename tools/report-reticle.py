"""THE FINALS 4K white reticle, 192x192 source/endpoint/mask PNGs.
py tools/report-reticle.py PID --dir RUN/local/cache --csv NAME.csv --motion
--motion includes only CSV rows with slice >= 2. No output image is written.
Only complete, source-verified arms count. A missing arm excludes its entire
possible path from the background count. Dot detection is independent.
"""
import argparse, csv, struct, zlib
from pathlib import Path
from collections import defaultdict
from math import hypot


def load(path):
    # WIC non-interlaced RGBA8. Read only the PNG format written by HudProbe.
    if path.stat().st_size > 1024*1024:
        raise ValueError(f'not a HUD crop: {path}')
    b = path.read_bytes()
    if len(b) < 33 or b[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack_from('>2I5B', b, 16) != (576,192,8,6,0,0,0):
        raise ValueError(f'not a HUD PNG: {path}')
    i = 8
    data = bytearray()
    while i < len(b):
        n = int.from_bytes(b[i:i+4], 'big')
        block = b[i+4:i+8+n]
        if zlib.crc32(block) != int.from_bytes(b[i+8+n:i+12+n], 'big'):
            raise ValueError(f'bad PNG CRC: {path}')
        if block[:4] == b'IDAT':
            data.extend(block[4:])
        i += n+12
    decoder = zlib.decompressobj()
    expected = 192*(576*4+1)
    data = decoder.decompress(data, expected+1)
    if not decoder.eof or len(data) != expected:
        raise ValueError('bad PNG layout')
    out = []
    prev = bytearray(576*4+4)
    for pos in range(0,len(data),576*4+1):
        f = data[pos]
        row = bytearray(4)+data[pos+1:pos+1+576*4]
        if f > 4:
            raise ValueError('unknown PNG filter')
        if f:
            for j in range(4,len(row)):
                a,b,c = row[j-4],prev[j],prev[j-4]
                if f == 4:
                    u,v,w = abs(b-c),abs(a-c),abs(a+b-2*c)
                    pred = a if u <= v and u <= w else b if v <= w else c
                else:
                    pred = a if f == 1 else b if f == 2 else (a+b)//2
                row[j] = (row[j]+pred) & 255
        out.append([tuple(row[k:k+3]) for k in range(4,len(row),4)])
        prev = row
    return out


def measure(rows, totals, counts):
    # Rotate the four arms onto one 1D radial coordinate. Match on source
    # alone, independent of both the model and mask. r=0 is the inner pixel.
    def src(arm,r,t):
        p,q = (95-r if arm in ('left','top') else 96+r),96+t
        return rows[q][p] if arm in ('left','right') else rows[p][q]
    arms = ('left','right','top','bottom')
    offsets = []
    partial = []
    for arm in arms:
        # 19x6 light interior bounded by two dark, one-pixel end caps.
        l = [sum(sum(src(arm,r,t)) for t in range(-2,2))/12 for r in range(96)]
        def score(k):
            return sum(l[k+2:k+21])/19 - (l[k]+l[k+23])/2
        # Verify the full white run, including contrast against the two long
        # borders. A bright background edge does not suffice as evidence.
        def striped(r):
            sides = sum(sum(src(arm,r,t)) for t in (-5,4))/6
            return l[r] >= 190 and l[r]-sides >= 70
        k = max(range(10,73),key=score)
        full = score(k) >= 70 and sum(striped(r) for r in range(k+2,k+21)) >= 17
        offsets.append(k if full else None)
        partial.append(any(striped(r) for r in range(74,96)))
    # A symmetric four-arm sight. Require at least one other matching arm.
    accepted = [k if k is not None and sum(j is not None and abs(k-j)<=1 for j in offsets)>=2
                else None for k in offsets]
    for k,j in zip(offsets,accepted):
        state = ('whole' if j is not None else 'ambiguous' if k is not None
                 else 'clipped' if sum(partial)>=3 else 'absent')
        counts['arms_'+state] += 1
    offsets = accepted
    arms_visible = sum(k is not None for k in offsets)
    core = [rows[y][x] for x in range(88,104) for y in range(88,104) if hypot(x-95.5,y-95.5)<=3]
    rim = [rows[y][x] for x in range(88,104) for y in range(88,104) if 5<=hypot(x-95.5,y-95.5)<=6]
    def avg(rgb):
        return sum(map(sum,rgb))/(3*len(rgb))
    dot_ok = sum(min(c)>=200 for c in core) >= 16 and avg(core)-avg(rim) >= 70
    counts['dot_whole' if dot_ok else 'dot_ambiguous'] += 1
    marked = err = hits = bright = 0
    for y,row in enumerate(rows):
        for x in range(192):
            src_rgb,out_rgb,m = row[x],row[x+192],row[x+384]
            if m not in ((0,0,0),(255,255,255)):
                raise ValueError('nonbinary mask')
            on = int(m[0] == 255)
            marked += on
            diff = sum(abs(a-b) for a,b in zip(src_rgb,out_rgb))
            u,v = abs(x-95.5),abs(y-95.5)
            arm = (0 if x < 96 else 1) if u>v else (2 if y < 96 else 3)
            r,t = int(max(u,v))-(offsets[arm] or 999),int(min(u,v))
            zones = []
            if not dot_ok and hypot(u,v)<=8:
                zones = ['excluded']
            elif hypot(u,v) <= 3:
                zones = ['dot','core','dot_alone' if not arms_visible else 'dot_with_arms']
            elif hypot(u,v) <= 7:
                zones = ['dot_edge','edge']
            elif 2 <= r <= 20 and t <= 2:
                zones = [arms[arm], 'horizontal' if arm < 2 else 'vertical', 'core','arms']
            elif 0 <= r <= 23 and t <= 4:
                zones = ['bar_edge','edge']
            elif (-1 <= r <= 24 and t <= 5) or hypot(u,v) <= 8:
                zones = ['halo']
            elif offsets[arm] is None and t <= 5:
                zones = ['excluded']
            else:
                zones = ['outside']
            if 'core' in zones and min(src_rgb) >= 200:
                zones.append('bright')
                zones.append('dot_bright' if 'dot' in zones else 'arms_bright')
                bright += 1
                hits += on
            for z in zones:
                a = totals[z]
                a[0] += 1
                a[1] += on
                a[2] += diff
                a[3] += int(diff != 0)
                a[4] += int(diff != 0 and on)
            err += int(on and diff != 0)
    print(f'offsets L/R/T/B={offsets} dot={dot_ok} bright={hits}/{bright} marked={marked} marked_changed={err}')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('pid',type=int)
    p.add_argument('--dir',type=Path,required=True)
    p.add_argument('--csv',type=Path)
    p.add_argument('--motion',action='store_true')
    args = p.parse_args()
    if args.motion and not args.csv:
        p.error('--motion needs --csv')
    phase = {}
    if args.csv:
        with args.csv.open(encoding='utf-8-sig',newline='') as f:
            phase = {int(row['frame']):int(row['slice']) for row in csv.DictReader(f)}
    totals = defaultdict(lambda:[0]*5)
    counts = dict.fromkeys(('arms_whole','arms_clipped','arms_absent','arms_ambiguous','dot_whole','dot_ambiguous'),0)
    count = 0
    seen = set()
    for path in sorted(args.dir.glob(f'hud-center-{args.pid}-*.png')):
        n = int(path.stem.split('-')[-1])
        s = phase.get(n,0)
        if args.motion and s < 2:
            continue
        if n in seen:
            p.error('duplicate frame, use a separate capture directory for each run')
        seen.add(n)
        print(f'frame={n} slice={s}',end=' ')
        measure(load(path), totals, counts)
        count += 1
    if not count:
        p.error('no matching crops')
    print(' '.join(f'{k}={v}' for k,v in counts.items()))
    print('excluded_arms=',count*4-counts['arms_whole'],'excluded_dots=',count-counts['dot_whole'])
    print('crops',count,'zone: marked/source pixels, coverage%, mean absolute 8-bit RGB channel error, changed pixels, marked changed')
    for zone,(n,m,d,change,bad) in sorted(totals.items()):
        print(f'{zone:12} {m:6}/{n:<7} {100*m/n:9.5f}%  MAE={d/(3*n):7.3f}  changed={change:<7}  marked_changed={bad}')
