r"""Cases for tools/coop/sync_audit.py attack_effects, on made-up two-game records (no game data): an attack effect of one
game's Link is shown about its stand-in, one showing for one cast; later only where the showing game's world stood (a menu,
a load); a record that ends in that stand is not judged, and it says so.
Run: .venv\Scripts\python.exe tests\coop_audit_fx.py"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
import sync_audit as sa  # noqa: E402

FX = 'PlayerGrave'


def game(me, casts=(), shown=(), menu=(None, None), n=40):
    out = []
    for i in range(n):
        t = float(i)
        out.append({'t': t, 'id': me, 'loading': 0, 'menu': int(menu[0] is not None and menu[0] <= t < menu[1]), 'me': {'p': [0.0, 0.0, 0.0]},
                    'links': [{'owner': 3 - me}], 'fx': [{'t': c, 'name': FX, 'p': [0.0, 0.0, 0.0]} for c in casts if t <= c < t + 1],
                    'fx_near': [{'t': s, 'owner': 3 - me, 'name': FX} for s in shown if t <= s < t + 1]})
    return out


CASES = [   # (name, player 2's casts, player 1's game: its showings, its menu, its length; findings, not judged)
    ('shown at once', [18.4], dict(shown=[18.5]), 0, 0),
    ('not shown', [18.4], dict(), 1, 0),
    ('shown 5 s late, no menu', [18.4], dict(shown=[23.4]), 1, 0),
    ('shown as the menu ends (pose1130 Octorok)', [18.4], dict(shown=[20.8], menu=(17, 21)), 0, 0),
    ('never shown, the menu over', [18.4], dict(menu=(17, 21)), 1, 0),
    ('never shown, the menu to the record\'s end', [18.4], dict(menu=(17, 99)), 0, 1),
    ('three casts in the menu, one shown', [18.2, 18.6, 19.0], dict(shown=[20.8], menu=(17, 21)), 2, 0),
    ('one shown at once, one in the menu never', [16.0, 18.4], dict(shown=[16.1], menu=(17, 21)), 1, 0),
    ('shown before the menu and after it', [16.0, 18.4], dict(shown=[16.1, 20.8], menu=(17, 21)), 0, 0),
    ('never shown in the menu, the record ends 0.5 s after it', [18.4], dict(menu=(17, 21), n=22), 0, 1),
]
bad = 0
sa.joined_at.update({(1, 2): -1000.0, (2, 1): -1000.0})
for name, casts, b, want, want_open in CASES:
    got = []
    getattr(sa, '_fx_stood',[]).clear(), getattr(sa, '_fx_open', []).clear()
    sa.attack_effects(game(1, **b), game(2, casts=casts, n=b.get('n', 40)), lambda kind, key, t, text: got.append(text))
    ok = len(got) == want and len(getattr(sa, '_fx_open', [])) == want_open
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}: {len(got)} found, {len(getattr(sa, '_fx_open', []))} not judged; expected {want} and {want_open}")
print('all cases pass' if not bad else f'{bad} cases fail')
sys.exit(1 if bad else 0)
