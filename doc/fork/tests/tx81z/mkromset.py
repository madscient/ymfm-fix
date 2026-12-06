"""Make the tx81z romset for MAME from firmware images.

usage: python mkromset.py <tx81z binary> <out rompath> <image or folder> [...]

The ROM names and CRCs come from `<tx81z binary> -listroms tx81z`, so nothing
of MAME's driver is copied here. The images may be .bin files or zip members,
named anyhow; they are matched by CRC. MAME also wants the character ROM of
the HD44780 (hd44780_a00.bin, a bad dump in MAME); if it is not among the
images, a zero-filled one is written. It only affects the LCD, and MAME then
warns about a wrong checksum.
"""
import os
import re
import subprocess
import sys
import zipfile
import zlib


def images(paths):
    for p in paths:
        files = [os.path.join(p, n) for n in sorted(os.listdir(p))] if os.path.isdir(p) else [p]
        for f in files:
            if f.lower().endswith('.zip'):
                with zipfile.ZipFile(f) as z:
                    for i in z.infolist():
                        yield z.read(i)
            elif os.path.isfile(f):
                yield open(f, 'rb').read()


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    mame, out = sys.argv[1], sys.argv[2]
    listing = subprocess.run([mame, '-listroms', 'tx81z'], capture_output=True, text=True).stdout
    wanted = {}  # crc -> (name, size)
    for line in listing.splitlines():
        m = re.match(r'(\S+)\s+(\d+)\s+.*CRC\(([0-9a-f]{8})\)', line)
        if m:
            wanted[int(m.group(3), 16)] = (m.group(1), int(m.group(2)))
    if not wanted:
        sys.exit('no ROM list from ' + mame)
    found = {}
    for data in images(sys.argv[3:]):
        crc = zlib.crc32(data)
        if crc in wanted:
            found[wanted[crc][0]] = data
    os.makedirs(out, exist_ok=True)
    main_roms = {n: d for n, d in found.items() if not n.startswith('hd44780')}
    with zipfile.ZipFile(os.path.join(out, 'tx81z.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
        for n in sorted(main_roms):
            z.writestr(n, main_roms[n])
    lcd = [v for v in wanted.values() if v[0].startswith('hd44780')]
    for name, size in lcd:
        data = found.get(name, bytes(size))
        with zipfile.ZipFile(os.path.join(out, 'hd44780.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
            z.writestr(name, data)
        print('hd44780:', name, 'found' if name in found else 'zero-filled')
    print('tx81z: %d of %d firmware images' % (len(main_roms), len(wanted) - len(lcd)))
    for n in sorted(main_roms):
        print('   ', n)


main()
