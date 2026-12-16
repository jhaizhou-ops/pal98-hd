"""Exercise the linked reader with synthetic assets only."""
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

test = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    for case in ('ok', 'compressed', 'alias', 'duplicate', 'missing', 'truncated'):
        pak = Path(tmp) / 'test.pal98pak'
        method = zipfile.ZIP_DEFLATED if case == 'compressed' else zipfile.ZIP_STORED
        with zipfile.ZipFile(pak, 'w', method) as z:
            z.writestr('pal98pak.json', '{}')
            z.writestr('hd2d_pack/manifest.json', '{}')
            z.writestr('hd2d_pack/x.webp', 'x')
            z.writestr('hd2d_pack/map/y.webp', 'y')
            z.writestr('hd2d_pack/glyphs.tsv', 'g')
            if case != 'missing':
                z.writestr('game/Sss.mkf', 'abc')
            if case == 'duplicate':
                z.writestr('game/SSS.MKF', 'def')
            if case == 'alias':
                z.writestr('game/../1.rpg', 'bad')
        if case == 'truncated':
            pak.write_bytes(pak.read_bytes()[:-32])
        before = pak.read_bytes()
        subprocess.run([test, pak, 'ok' if case == 'ok' else 'reject'], cwd=tmp, check=True)
        assert before == pak.read_bytes()
print('PAL98PAK read, seek, glob, save isolation and malformed packages OK')
