"""The records a game writes (logs/check.jsonl, logs/audit.jsonl and the like), one JSON object a line: the one reader
every co-op script uses (rows), so a change of how a record is read is made here once."""
import re
import json
import os
import subprocess


def rows(path, has=None, prefix=None, keep=None, encoding='utf-8'):
    """Each object of the file at path, in order. A line that is no JSON (a record cut off as its game ended) is skipped.
    Before a line is parsed (fast pre-filters, as the readers had them): has, a text it must contain; prefix, a text it
    must start with; keep, a test of the raw line."""
    with open(path, encoding=encoding, errors='replace') as f:
        for line in f:
            if has is not None and has not in line:
                continue
            if prefix is not None and not line.startswith(prefix):
                continue
            if keep is not None and not keep(line):
                continue
            try:
                yield json.loads(line)
            except json.JSONDecodeError:
                continue


# A game's frame-time line (coop_ent_log.c, every 10 s): group 1 the frames counted, group 2 their mean in ms.
PERF = re.compile(r'coop: perf: (\d+) frames in 10 s: mean ([\d.]+) ms')


def log_lines(path):
    """A game's totk.log as lines, the NUL bytes a killed game leaves at its end taken out."""
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().replace('\x00', '').splitlines()


def logf(d, name):
    """a game's file: <d>/logs/<name> in a game folder, <d>/<name> in a kept session (build/sessions/<stamp>/1 and 2)"""
    p = os.path.join(d, 'logs', name)
    return p if os.path.exists(p) or not os.path.exists(os.path.join(d, name)) else os.path.join(d, name)


def main_checkout():
    """The repository's main checkout (where build/ holds the extracted game and the play build), from a worktree too:
    the parent of git's common directory. None when git cannot say."""
    try:
        out = subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'], capture_output=True, text=True,
                             cwd=os.path.dirname(os.path.abspath(__file__))).stdout.strip()
    except OSError:
        return None
    return os.path.dirname(out) if out else None


def main_dir():
    """main_checkout() as a Path, for a tool that cannot go on without the main checkout's build/: it stops with a
    message when git cannot say where that is."""
    m = main_checkout()
    if not m:
        raise SystemExit('the main checkout was not found: run this from inside the repository (git rev-parse failed)')
    from pathlib import Path
    return Path(m)
