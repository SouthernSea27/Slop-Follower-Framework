#!/usr/bin/env python3
"""Minimal TES5 reader: find records by FormID or EDID and dump subrecords.
usage: esm_read.py Skyrim.esm --fid 0005C84B [--type PACK] | --edid NAME --type PACK"""
import struct, sys, zlib, argparse

def subrecords(data):
    off, out, big = 0, [], None
    while off + 6 <= len(data):
        t = data[off:off+4].decode('ascii', 'replace'); sz, = struct.unpack_from('<H', data, off+4); off += 6
        if t == 'XXXX':
            big, = struct.unpack_from('<I', data, off); off += sz; continue
        if big is not None: sz, big = big, None
        out.append((t, data[off:off+sz])); off += sz
    return out

def records(buf, want_type=None):
    """yield (type, formid, flags, data, rawheader+data) for every record, recursing into groups."""
    stack = [(0, len(buf))]
    off = 0
    end = len(buf)
    def walk(off, end):
        while off < end:
            t = buf[off:off+4]
            if t == b'GRUP':
                gsz, = struct.unpack_from('<I', buf, off+4)
                label = buf[off+8:off+12]; gtype, = struct.unpack_from('<I', buf, off+12)
                if gtype == 0 and want_type and label.decode('ascii', 'replace') != want_type:
                    off += gsz; continue
                yield from walk(off+24, off+gsz)
                off += gsz
            else:
                dsz, flags, fid = struct.unpack_from('<III', buf, off+4)
                data = buf[off+24:off+24+dsz]
                raw = buf[off:off+24+dsz]
                if flags & 0x40000:
                    data = zlib.decompress(data[4:])
                yield (t.decode('ascii', 'replace'), fid, flags, data, raw)
                off += 24 + dsz
    yield from walk(0, end)

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('esm'); ap.add_argument('--fid'); ap.add_argument('--edid'); ap.add_argument('--type')
    a = ap.parse_args()
    buf = open(a.esm, 'rb').read()
    want = int(a.fid, 16) if a.fid else None
    for t, fid, flags, data, raw in records(buf, a.type):
        subs = subrecords(data)
        edid = next((d.rstrip(b'\0').decode('cp1252', 'replace') for n, d in subs if n == 'EDID'), '')
        if (want is not None and fid == want) or (a.edid and edid == a.edid):
            print(f'{t} {fid:08X} flags={flags:08X} EDID={edid} size={len(data)}')
            for n, d in subs:
                print(f'  {n} {len(d):4d} {d[:64].hex(" ")}' + (f'  "{d.rstrip(b"\0").decode("cp1252","replace")}"' if n in ('EDID','BNAM','FULL') or (n=='ANAM' and d.isascii()) else ''))
