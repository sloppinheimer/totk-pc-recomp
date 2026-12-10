"""The records a game writes (logs/check.jsonl, logs/audit.jsonl and the like), one JSON object a line: the one reader
every co-op script uses (rows), so a change of how a record is read is made here once."""
import json


def rows(path, has=None, encoding='utf-8'):
    """Each object of the file at path, in order. A line that is no JSON (a record cut off as its game ended) is skipped.
    has: a text the raw line must contain, tested before it is parsed (a fast pre-filter, as the readers had it)."""
    with open(path, encoding=encoding, errors='replace') as f:
        for line in f:
            if has is not None and has not in line:
                continue
            try:
                yield json.loads(line)
            except json.JSONDecodeError:
                continue
