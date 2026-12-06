"""Imports a save from a PCSX2 memory card image (.ps2) into the port's memory card folder (game/mc0).

    python tools/mc_import.py <card.ps2>                         list the card's top-level directories
    python tools/mc_import.py <card.ps2> <dir> [<mc0 folder>]    copy directory <dir> into game/mc0 (or the folder)
    python tools/mc_import.py <card.ps2> <dir> --as BESLES-53524 the same, renamed (the directory and the file that
                                                                  bears its name), e.g. a US save (BASLUS-21087) for
                                                                  the PAL game, which reads it under its own name

The card is the PS2 memory card file system: a superblock, pages of 512 bytes (each followed by 16 bytes of ECC in
PCSX2's images), clusters of two pages, a FAT reached through an indirect cluster list, and directories of 512-byte
entries. Saves are the user's own files: never commit them (saves/ and game/ are git-ignored).
"""
import os
import struct
import sys


def main():
    args = sys.argv[1:]
    rename = None
    if '--as' in args:
        i = args.index('--as')
        rename = args[i + 1]
        del args[i:i + 2]
    if not args:
        sys.exit(__doc__)
    card = open(args[0], 'rb').read()
    if not card.startswith(b'Sony PS2 Memory Card Format '):
        sys.exit('not a formatted PS2 memory card')
    page_len, ppc = struct.unpack_from('<2H', card, 0x28)
    clusters_per_card, alloc_offset, _alloc_end, root_cluster = struct.unpack_from('<4I', card, 0x30)
    ifc = struct.unpack_from('<32I', card, 0x50)
    raw_page = page_len + 16 if len(card) % (page_len + 16) == 0 else page_len
    cluster_size = page_len * ppc
    per = cluster_size // 4

    def read_cluster(n):
        return b''.join(card[(n * ppc + p) * raw_page:(n * ppc + p) * raw_page + page_len] for p in range(ppc))

    fat_clusters = []
    for ind in ifc:
        if ind in (0, 0xFFFFFFFF) or len(fat_clusters) * per >= clusters_per_card:
            continue
        for w in struct.unpack('<%dI' % per, read_cluster(ind)):
            if w == 0xFFFFFFFF:
                break
            fat_clusters.append(w)
    fat = []
    for c in fat_clusters:
        fat.extend(struct.unpack('<%dI' % per, read_cluster(c)))

    def read_chain(first, length):
        out, c = [], first
        while len(out) * cluster_size < length:
            out.append(read_cluster(alloc_offset + c))
            e = fat[c]
            if e == 0xFFFFFFFF or not (e & 0x80000000):
                break
            c = e & 0x7FFFFFFF
        return b''.join(out)[:length]

    def entries(first, count):
        data = read_chain(first, count * 512)
        for i in range(count):
            e = data[i * 512:(i + 1) * 512]
            mode, length = struct.unpack_from('<H2xI', e, 0)
            cluster = struct.unpack_from('<I', e, 0x10)[0]
            name = e[0x40:0x60].split(b'\0')[0].decode('latin1')
            if mode & 0x8000 and name not in ('.', '..'):
                yield mode, length, cluster, name

    root_len = struct.unpack_from('<I', read_chain(root_cluster, 512), 4)[0]
    top = [e for e in entries(root_cluster, root_len) if e[0] & 0x20]
    if len(args) == 1:
        for _mode, length, cluster, name in top:
            files = [f[3] for f in entries(cluster, length)]
            print('%-34s %3d files: %s' % (name, len(files), ', '.join(files)))
        return
    want = args[1]
    outdir = args[2] if len(args) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'game', 'mc0')
    for _mode, length, cluster, name in top:
        if name != want:
            continue
        dst = os.path.join(outdir, rename or name)
        os.makedirs(dst, exist_ok=True)
        for fmode, flen, fcl, fname in entries(cluster, length):
            if fmode & 0x10:
                out = rename if (rename and fname == name) else fname
                open(os.path.join(dst, out), 'wb').write(read_chain(fcl, flen))
                print('wrote %s/%s (%d bytes)' % (rename or name, out, flen))
        return
    sys.exit('no directory ' + want)


if __name__ == '__main__':
    main()
