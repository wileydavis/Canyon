#!/usr/bin/env python3
"""Look at one hit: how fast it starts, how long it lasts, what it is tuned to."""
import sys, numpy as np
sys.path.insert(0, 'tools')
from analyze import read_wav, db
from scipy import signal

def peaks(seg, sr, k=5, fmin=25):
    if len(seg) < 256: return []
    w = np.hanning(len(seg)); n = 1 << int(np.ceil(np.log2(len(seg) * 4)))
    sp = np.abs(np.fft.rfft(seg * w, n)); f = np.fft.rfftfreq(n, 1 / sr)
    sp[f < fmin] = 0
    idx, _ = signal.find_peaks(sp, height=np.max(sp) * 0.12, distance=max(1, int(12 / (f[1] - f[0]))))
    idx = sorted(idx, key=lambda i: -sp[i])[:k]
    return [(float(f[i]), float(20 * np.log10(sp[i] / np.max(sp)))) for i in sorted(idx)]

def hit(path, t0, dur=0.5):
    x, sr = read_wav(path)
    m = x.mean(axis=1)
    a = int(t0 * sr); seg = m[a:a + int(dur * sr)]
    env = np.abs(signal.hilbert(seg))
    env = signal.sosfiltfilt(signal.butter(2, 200, 'lp', fs=sr, output='sos'), env)
    pk = env.max(); ip = int(env.argmax())
    if pk < 1e-7: print(f"{path} @ {t0:.3f}s: silence"); return
    first = int(np.argmax(env > 0.1 * pk)); i90 = int(np.argmax(env > 0.9 * pk))
    after = env[ip:]
    def fall(dbdown):
        below = np.nonzero(after < pk * 10 ** (-dbdown / 20))[0]
        return below[0] / sr * 1000 if len(below) else float('nan')
    print(f"{path} @ {t0:.3f}s: peak {db(np.max(np.abs(seg))):.1f} dBFS  onset at +{first/sr*1000:.1f} ms  rise {max(i90-first,0)/sr*1000:.1f} ms  -10dB after {fall(10):.0f} ms  -20dB after {fall(20):.0f} ms  -40dB after {fall(40):.0f} ms")
    e = peaks(seg[first:first + int(0.03 * sr)], sr)
    l = peaks(seg[first + int(0.06 * sr):first + int(0.30 * sr)], sr)
    print("   first 30 ms: " + ", ".join(f"{f:.0f} Hz ({d:.0f})" for f, d in e))
    print("   60-300 ms : " + ", ".join(f"{f:.0f} Hz ({d:.0f})" for f, d in l))

if __name__ == '__main__':
    path = sys.argv[1]
    for t in sys.argv[2:]:
        hit(path, float(t))
