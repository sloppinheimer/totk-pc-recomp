"""Frame-time p95 and p99 of one game's run, from its check.jsonl frame lines ("k":"f", one a frame, "fr" the frame
number): the time between two consecutive frames, in ms. A gap in the frame numbers (a frame without a line) is left
out, and so are steps over 1 s (a load or a pause). The survey's load line prints it beside fps and frames over 33 ms:
the lead's measure of what a change costs per frame, 2026-11-25.
    python tools/coop/frame_times.py <check.jsonl>   ->   "p95 17.2 ms, p99 21.0 ms over 6012 frames" or "none"
"""
import re
import sys

F = re.compile(r'^\{"k":"f","t":([\d.]+),"fr":(\d+)')


def main():
    dts, last = [], None
    with open(sys.argv[1], encoding='utf-8', errors='replace') as f:
        for l in f:
            m = F.match(l)
            if not m:
                continue
            t, fr = float(m.group(1)), int(m.group(2))
            if last and fr == last[1] + 1 and 0 < t - last[0] <= 1.0:
                dts.append((t - last[0]) * 1000.0)
            last = (t, fr)
    if not dts:
        print('none')
        return
    dts.sort()

    def q(p):
        return dts[min(len(dts) - 1, int(p * len(dts)))]
    print('p95 %.1f ms, p99 %.1f ms over %d frames' % (q(0.95), q(0.99), len(dts)))


if __name__ == '__main__':
    main()
