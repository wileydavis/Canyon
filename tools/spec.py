#!/usr/bin/env python3
"""A picture of a render: log-frequency spectrogram, with bar lines."""
import sys, numpy as np
sys.path.insert(0, 'tools')
from analyze import read_wav
from scipy import signal
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

def spec(path, out, t0=0.0, t1=None, bpm=120.0, title=None):
    x, sr = read_wav(path)
    m = x.mean(axis=1)
    a = int(t0 * sr); b = int((t1 if t1 else len(m) / sr) * sr)
    m = m[a:b]
    f, t, S = signal.spectrogram(m, sr, nperseg=4096, noverlap=4096 - 512, window='hann')
    S = 10 * np.log10(S + 1e-14)
    fl = np.geomspace(25, 18000, 360)
    idx = np.clip(np.searchsorted(f, fl), 1, len(f) - 1)
    img = S[idx, :]
    top = np.percentile(img, 99.8)
    fig, ax = plt.subplots(figsize=(14, 6), dpi=80)
    ax.imshow(img, origin='lower', aspect='auto', cmap='magma', vmin=top - 70, vmax=top,
              extent=[t0, t0 + len(m) / sr, 0, len(fl)])
    ticks = [30, 50, 100, 200, 400, 800, 1600, 3200, 6400, 12800]
    ax.set_yticks([np.searchsorted(fl, v) for v in ticks]); ax.set_yticklabels([str(v) for v in ticks])
    bar = 240.0 / bpm
    for k in range(int(t0 / bar), int((t0 + len(m) / sr) / bar) + 1):
        ax.axvline(k * bar, color='w', lw=0.4, alpha=0.5)
    ax.set_xlabel('seconds (lines are bars)'); ax.set_ylabel('Hz')
    ax.set_title(title or path)
    fig.tight_layout(); fig.savefig(out); plt.close(fig)

if __name__ == '__main__':
    args = sys.argv[1:]
    path, out = args[0], args[1]
    t0 = float(args[2]) if len(args) > 2 else 0.0
    t1 = float(args[3]) if len(args) > 3 else None
    spec(path, out, t0, t1)
