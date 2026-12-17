#!/usr/bin/env python3
"""Where HWUI's frames spend their time: a summary of `dumpsys gfxinfo <package> framestats` (#9).

    framestats.py <file>          a saved dump
    framestats.py -               stdin, e.g. adb ... shell dumpsys gfxinfo com.android.systemui framestats | framestats.py -

HWUI keeps the last ~120 frames of each window. Per frame (ms):
  ui       IntendedVsync -> SyncQueued: input, animation, measure/layout, recording (the UI thread)
  sync     SyncQueued -> IssueDrawCommandsStart: the RenderThread's sync of the display lists
  issue    IssueDrawCommandsStart -> SwapBuffers: Skia's GL calls (the RenderThread, CPU)
  dequeue  DequeueBufferDuration: waiting for a free buffer from SurfaceFlinger (display-bound)
  queue    QueueBufferDuration
  gpu      SwapBuffers -> GpuCompleted: what the GPU still had to do after the swap
  total    IntendedVsync -> FrameCompleted
A frame over 16.7 ms is counted under the stage that took longest.
"""
import statistics
import sys


def frames(text):
    header = None
    out = []
    inside = False
    for line in text.splitlines():
        line = line.strip()
        if line.startswith('---PROFILEDATA---'):
            inside = not inside
            header = None
            continue
        if not inside or not line:
            continue
        cols = line.rstrip(',').split(',')
        if cols[0] == 'Flags':
            header = cols
            continue
        if header is None or len(cols) < len(header):
            continue
        row = dict(zip(header, (int(c) for c in cols[:len(header)])))
        if row.get('Flags', 0) != 0:  # 1 = a window's first frame, 4 = a surface canvas; leave out
            continue
        out.append(row)
    return out


def stages(r):
    ms = 1e6
    s = {
        'ui': (r['SyncQueued'] - r['IntendedVsync']) / ms,
        'sync': (r['IssueDrawCommandsStart'] - r['SyncQueued']) / ms,
        'issue': (r['SwapBuffers'] - r['IssueDrawCommandsStart']) / ms,
        'dequeue': r.get('DequeueBufferDuration', 0) / ms,
        'queue': r.get('QueueBufferDuration', 0) / ms,
        'gpu': max(0, r.get('GpuCompleted', 0) - r['SwapBuffers']) / ms if r.get('GpuCompleted') else 0.0,
        'total': (r['FrameCompleted'] - r['IntendedVsync']) / ms,
    }
    return s


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))]


def main():
    src = sys.argv[1] if len(sys.argv) > 1 else '-'
    text = sys.stdin.read() if src == '-' else open(src, encoding='utf-8', errors='replace').read()
    rows = [stages(r) for r in frames(text)]
    if not rows:
        print('framestats: no frames')
        return
    names = ['ui', 'sync', 'issue', 'dequeue', 'queue', 'gpu', 'total']
    print(f'framestats: {len(rows)} frames (ms)   ' + '  '.join(f'{n:>7}' for n in names))
    for label, f in (('median', lambda v: statistics.median(v)), ('p90', lambda v: pct(v, 0.9)),
                     ('max', max)):
        print(f'  {label:>6}' + ' ' * 22 + '  '.join(f'{f([r[n] for r in rows]):7.1f}' for n in names))
    slow = [r for r in rows if r['total'] > 16.7]
    by = {}
    for r in slow:
        k = max(('ui', 'sync', 'issue', 'dequeue', 'gpu'), key=lambda n: r[n])
        by[k] = by.get(k, 0) + 1
    print(f'  over 16.7 ms: {len(slow)} frames; longest stage: '
          + (', '.join(f'{k} {v}' for k, v in sorted(by.items(), key=lambda kv: -kv[1])) or 'none'))


if __name__ == '__main__':
    main()
