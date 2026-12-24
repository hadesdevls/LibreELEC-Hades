# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Deliberately break one rule per isolated copy of the settings client.
from pathlib import Path
import sys

VARIANTS = {
    'echo': ("scoped = home.getProperty(hc.DETAIL_API) == '1'", 'scoped = True'),
    'stale': ("if self.home is not None and self.home.getProperty(self.key) == '1':", 'if self.home is not None:'),
    'shared': ("self.owned = scoped or home.getProperty(self.key) != '1'", 'self.owned = True'),
    'mixed': ('not scoped or before == (get(hc.DETAIL_SAMPLE) if audio else self.video_marker(get))', 'True'),
    'empty': ('                if not before:\n                    continue', '                pass'),
    'stop': ('            finally:\n                reader.close()',
             '            except RuntimeError:\n                raise\n            reader.close()'),
}


def prepare(source, output):
    code = (source / 'hades_check_ui.py').read_text()
    logic = (source / 'hades_check.py').read_bytes()
    for name, (old, new) in VARIANTS.items():
        if code.count(old) != 1:
            raise ValueError('expected one match for ' + name)
        dest = output / name
        dest.mkdir()
        (dest / 'hades_check_ui.py').write_text(code.replace(old, new))
        (dest / 'hades_check.py').write_bytes(logic)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
