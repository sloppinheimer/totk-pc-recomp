"""The records a game writes (logs/check.jsonl, logs/audit.jsonl and the like), one JSON object a line: the one reader
every co-op script uses (rows), so a change of how a record is read is made here once."""
import json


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
