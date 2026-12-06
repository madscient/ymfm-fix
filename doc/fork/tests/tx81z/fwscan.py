"""Find the pieces of the TX81Z's IRQ1 handler in each firmware image.

usage: python fwscan.py <tx81z.zip from mkromset.py>

For each image: the IRQ1 vector, and the file offsets of four instruction
sequences of the handler read with MAME's unidasm (-arch hd6301) in version
1.6: the status read and bit 5 test, the channel taken from bits 4-2, the key
on of all four operators through $08, and the $40 written to $14. One match of
each in every image says the handler has these steps, not that the rest of it
is the same. The images are banked 32 KB at a time at $8000; the handler of
1.6 is at $8FF6 of the upper bank (file offset $8FF6).
"""
import sys
import zipfile

PIECES = {
    'ldb $2001; bitb #$20': bytes.fromhex('f62001c520'),
    'andb #$1C; lsrb; lsrb': bytes.fromhex('c41c5454'),
    'orb #$78; lda #$08': bytes.fromhex('ca788608'),
    'ldb #$40; lda #$14': bytes.fromhex('c6408614'),
}

if len(sys.argv) < 2:
    sys.exit(__doc__)
with zipfile.ZipFile(sys.argv[1]) as z:
    for name in sorted(z.namelist()):
        d = z.read(name)
        print(name, 'IRQ1 vector', d[0xFFF8:0xFFFA].hex())
        for label, pat in PIECES.items():
            offs = [i for i in range(len(d)) if d.startswith(pat, i)]
            print('    %s @ %s' % (label, ','.join('%05X' % o for o in offs) or 'none'))
