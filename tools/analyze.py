#!/usr/bin/env python3
"""Ears for a machine: numbers that say what a render sounds like."""
import sys, struct, numpy as np
from scipy import signal

def read_wav(path):
    with open(path, 'rb') as f:
        data = f.read()
    assert data[:4] == b'RIFF' and data[8:12] == b'WAVE'
    pos = 12; fmt = None; raw = None
    while pos + 8 <= len(data):
        cid = data[pos:pos+4]; sz = struct.unpack('<I', data[pos+4:pos+8])[0]
        body = data[pos+8:pos+8+sz]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', body[:16])
        elif cid == b'data': raw = body
        pos += 8 + sz + (sz & 1)
    tag, ch, sr, _, _, bits = fmt
    if tag == 3: x = np.frombuffer(raw, dtype='<f4')
    elif bits == 16: x = np.frombuffer(raw, dtype='<i2') / 32768.0
    elif bits == 24:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
        x = (b[:,0].astype(np.int32) | (b[:,1].astype(np.int32) << 8) | (b[:,2].astype(np.int8).astype(np.int32) << 16)) / 8388608.0
    else: x = np.frombuffer(raw, dtype='<i4') / 2147483648.0
    return x.reshape(-1, ch).astype(np.float64), sr

def kweight(x, sr):
    # BS.1770 pre-filter (shelf) and RLB high-pass, coefficients re-derived for sr
    f0, G, Q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    K = np.tan(np.pi * f0 / sr); Vh = 10 ** (G / 20); Vb = Vh ** 0.4996667741545416
    a0 = 1 + K / Q + K * K
    b = [(Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0]
    a = [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0]
    y = signal.lfilter(b, a, x, axis=0)
    f0, Q = 38.13547087602444, 0.5003270373238773
    K = np.tan(np.pi * f0 / sr)
    a0 = 1 + K / Q + K * K
    b = [1 / a0, -2 / a0, 1 / a0]; a = [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0]
    return signal.lfilter(b, a, y, axis=0)

def lufs(x, sr):
    y = kweight(x, sr)
    blk = int(0.4 * sr); hop = int(0.1 * sr)
    if len(y) < blk: return float('-inf'), float('-inf')
    ms = []
    for i in range(0, len(y) - blk + 1, hop):
        ms.append(np.sum(np.mean(y[i:i+blk] ** 2, axis=0)))
    ms = np.array(ms)
    l = -0.691 + 10 * np.log10(ms + 1e-20)
    g = ms[l > -70]
    if len(g) == 0: return float('-inf'), float('-inf')
    rel = -0.691 + 10 * np.log10(np.mean(g)) - 10
    g2 = ms[(l > -70) & (l > rel)]
    integ = -0.691 + 10 * np.log10(np.mean(g2)) if len(g2) else float('-inf')
    # short-term max (3 s)
    st = []
    blk3 = int(3 * sr)
    for i in range(0, max(1, len(y) - blk3 + 1), hop * 5):
        st.append(-0.691 + 10 * np.log10(np.sum(np.mean(y[i:i+blk3] ** 2, axis=0)) + 1e-20))
    return integ, max(st)

BANDS = [(20, 60, 'sub'), (60, 150, 'bass'), (150, 400, 'lowmid'), (400, 1500, 'mid'), (1500, 5000, 'himid'), (5000, 10000, 'high'), (10000, 20000, 'air')]

def band_levels(m, sr):
    f, p = signal.welch(m, sr, nperseg=8192)
    out = {}
    for lo, hi, name in BANDS:
        sel = (f >= lo) & (f < hi)
        out[name] = 10 * np.log10(np.sum(p[sel]) * (f[1] - f[0]) + 1e-20)
    return out

def db(v): return 20 * np.log10(max(v, 1e-12))

def report(path, bpm=120.0, timeline=False, t0=None, t1=None):
    x, sr = read_wav(path)
    if t0 is not None or t1 is not None:
        a = int((t0 or 0) * sr); b = int((t1 if t1 is not None else len(x) / sr) * sr)
        x = x[a:b]
    if x.shape[1] == 1: x = np.repeat(x, 2, axis=1)
    bad = not np.all(np.isfinite(x))
    m = x.mean(axis=1); s = 0.5 * (x[:,0] - x[:,1])
    peak = np.max(np.abs(x)) if len(x) else 0
    up = signal.resample_poly(x[:min(len(x), sr * 30)], 4, 1, axis=0)
    tp = np.max(np.abs(up)) if len(up) else 0
    rms = np.sqrt(np.mean(x ** 2))
    integ, stmax = lufs(x, sr)
    corr = np.sum(x[:,0] * x[:,1]) / (np.sqrt(np.sum(x[:,0]**2) * np.sum(x[:,1]**2)) + 1e-20)
    # low-band stereo: below 120 Hz the side should be gone
    sos = signal.butter(4, 120, 'lp', fs=sr, output='sos')
    lowm = signal.sosfilt(sos, m); lows = signal.sosfilt(sos, s)
    lowside = db(np.sqrt(np.mean(lows**2))) - db(np.sqrt(np.mean(lowm**2)) + 1e-12)
    clip = int(np.sum(np.abs(x) >= 0.98))
    dc = np.abs(np.mean(x, axis=0)).max()
    # biggest sample-to-sample jump (clicks)
    jump = np.max(np.abs(np.diff(x, axis=0))) if len(x) > 1 else 0
    print(f"{path}: {len(x)/sr:.1f}s  finite={'NO' if bad else 'yes'}  peak {db(peak):.2f} dBFS  true-peak {db(tp):.2f}  rms {db(rms):.1f}  crest {db(peak)-db(rms):.1f} dB")
    print(f"  loudness {integ:.1f} LUFS integrated, {stmax:.1f} max short-term   corr {corr:.2f}  side/mid below 120Hz {lowside:.1f} dB  dc {dc:.5f}  samples>=0.98: {clip}  max jump {jump:.3f}")
    bl = band_levels(m, sr)
    tot = 10 * np.log10(sum(10 ** (v / 10) for v in bl.values()))
    print("  bands rel. total: " + "  ".join(f"{k} {v - tot:+.1f}" for k, v in bl.items()))
    sl = band_levels(s, sr)
    print("  side  rel. total: " + "  ".join(f"{k} {v - tot:+.1f}" for k, v in sl.items()))
    if timeline:
        # one row per bar, one cell per sixteenth: level of lows / mids / highs
        tick = 60.0 / bpm / 4 * sr
        sosl = signal.butter(4, 150, 'lp', fs=sr, output='sos')
        sosm = signal.butter(4, [300, 3000], 'bp', fs=sr, output='sos')
        sosh = signal.butter(4, 6000, 'hp', fs=sr, output='sos')
        chars = " .:-=+*#%@"
        for name, sos in (('low', sosl), ('mid', sosm), ('high', sosh)):
            y = signal.sosfilt(sos, m)
            nt = int(len(y) / tick)
            e = np.array([np.sqrt(np.mean(y[int(i*tick):int(i*tick + tick*0.6)] ** 2)) for i in range(nt)])
            ref = np.max(e) + 1e-12
            lv = np.clip((20 * np.log10(e / ref + 1e-9) + 36) / 36, 0, 0.999)
            rows = []
            for b0 in range(0, nt, 16):
                rows.append("".join(chars[int(v * len(chars))] for v in lv[b0:b0+16]))
            print(f"  {name:>4}: " + " | ".join(rows))
    return dict(peak=peak, tp=tp, lufs=integ, corr=corr, bad=bad, clip=clip)

if __name__ == '__main__':
    args = sys.argv[1:]
    tl = '--timeline' in args
    bpm = 120.0; t0 = t1 = None
    paths = []
    i = 0
    while i < len(args):
        a = args[i]
        if a == '--bpm': bpm = float(args[i+1]); i += 2; continue
        if a == '--from': t0 = float(args[i+1]); i += 2; continue
        if a == '--to': t1 = float(args[i+1]); i += 2; continue
        if a != '--timeline': paths.append(a)
        i += 1
    for p in paths: report(p, bpm, tl, t0, t1)
