#!/usr/bin/env python3
"""Independent TES5 plugin dumper/validator. usage: dump_esp.py file.esp  (exit 1 on any inconsistency)"""
import sys, struct

errors = []
def err(msg):
    errors.append(msg); print("!! ERROR: " + msg)

def rd(fmt, buf, off):
    return struct.unpack_from("<" + fmt, buf, off)

def zs(b):
    if not b.endswith(b"\0"): err("zstring not null-terminated: %r" % b[:20])
    return repr(b.rstrip(b"\0").decode("cp1252"))

def fid(v): return "0x%08X" % v

CMP = ["==", "!=", ">", ">=", "<", "<="]
def d_ctda(b):
    if len(b) != 32: return "BAD SIZE %d" % len(b)
    op, = rd("B", b, 0); fn, = rd("H", b, 8)
    p1, p2, ro, ref = rd("IIII", b, 12); p3, = rd("i", b, 28)
    val = rd("f", b, 4)[0] if not op & 4 else fid(rd("I", b, 4)[0])
    fl = [n for m, n in ((1, "OR"), (2, "UseAliases"), (4, "UseGlobal"), (8, "UsePackData"), (0x10, "SwapSubjTarget")) if op & m]
    return "func=%d cmp=%s val=%s flags=%s p1=%s p2=%s runOn=%d ref=%s p3=%d" % (
        fn, CMP[op >> 5], val, fl, fid(p1), fid(p2), ro, fid(ref), p3)

def d_trdt(b):
    if len(b) != 24: return "BAD SIZE %d" % len(b)
    emo, val, unk = rd("III", b, 0); num = b[12]; snd, = rd("I", b, 16); fl = b[20]
    return "emotion=%d value=%d unk=%d resp#=%d sound=%s flags=%d" % (emo, val, unk, num, fid(snd), fl)

def d_mgef_data(b):
    if len(b) != 152: return "BAD SIZE %d (expected 152)" % len(b)
    flags, cost, assoc, skill, resist = rd("IfIii", b, 0)
    arch, av = rd("Ii", b, 64)
    cast, deliv, av2 = rd("IIi", b, 80)
    return "flags=0x%08X cost=%g assoc=%s skill=%d resist=%d archetype=%d av=%d castType=%d delivery=%d av2=%d" % (
        flags, cost, fid(assoc), skill, resist, arch, av, cast, deliv, av2)

def d_spit(b):
    if len(b) != 36: return "BAD SIZE %d" % len(b)
    cost, fl, typ, ct, cast, dl, cd, rng, perk = rd("IIIfIIffI", b, 0)
    return "cost=%d flags=0x%X type=%d charge=%g castType=%d delivery=%d castDur=%g range=%g perk=%s" % (
        cost, fl, typ, ct, cast, dl, cd, rng, fid(perk))

def u32d(b): return fid(rd("I", b, 0)[0]) if len(b) == 4 else "BAD SIZE"
def u32n(b): return str(rd("I", b, 0)[0]) if len(b) == 4 else "BAD SIZE"
def f32d(b): return "%g" % rd("f", b, 0)[0] if len(b) == 4 else "BAD SIZE"

DEC = {  # (record type or '*', subrecord) -> decoder
    ("*", "EDID"): zs, ("*", "FULL"): zs, ("*", "DESC"): zs, ("*", "NAM1"): zs, ("*", "NAM2"): zs,
    ("*", "NAM3"): zs, ("*", "RNAM"): zs, ("MGEF", "DNAM"): zs, ("TES4", "CNAM"): zs, ("TES4", "SNAM"): zs,
    ("TES4", "MAST"): zs,
    ("TES4", "HEDR"): lambda b: "version=%g numRecords=%d nextObjectId=0x%X" % rd("fiI", b, 0) if len(b) == 12 else "BAD SIZE %d" % len(b),
    ("TES4", "DATA"): lambda b: str(rd("Q", b, 0)[0]),
    ("GLOB", "FNAM"): lambda b: repr(b.decode("latin1")), ("GLOB", "FLTV"): f32d,
    ("FACT", "DATA"): lambda b: "flags=0x%X" % rd("I", b, 0)[0],
    ("QUST", "DNAM"): lambda b: "flags=0x%04X priority=%d b3=%d unk=%d type=%d" % (
        rd("HBBII", b, 0)) if len(b) == 12 else "BAD SIZE %d" % len(b),
    ("QUST", "ANAM"): u32n,
    ("DLBR", "QNAM"): u32d, ("DLBR", "TNAM"): u32n, ("DLBR", "DNAM"): lambda b: "flags=0x%X" % rd("I", b, 0)[0],
    ("DLBR", "SNAM"): u32d,
    ("DIAL", "PNAM"): f32d, ("DIAL", "BNAM"): u32d, ("DIAL", "QNAM"): u32d,
    ("DIAL", "DATA"): lambda b: "flags=%d category=%d subtype=%d" % rd("BBH", b, 0) if len(b) == 4 else "BAD SIZE",
    ("DIAL", "SNAM"): lambda b: repr(b.decode("latin1")), ("DIAL", "TIFC"): u32n,
    ("INFO", "ENAM"): lambda b: "flags=0x%X resetHours=%d" % rd("HH", b, 0) if len(b) == 4 else "BAD SIZE",
    ("INFO", "CNAM"): lambda b: "favor=%d" % b[0], ("INFO", "TRDT"): d_trdt, ("*", "CTDA"): d_ctda,
    ("MGEF", "DATA"): d_mgef_data, ("SPEL", "SPIT"): d_spit, ("SPEL", "ETYP"): u32d, ("SPEL", "EFID"): u32d,
    ("SPEL", "EFIT"): lambda b: "magnitude=%g area=%d duration=%d" % rd("fII", b, 0) if len(b) == 12 else "BAD SIZE",
}

def hexp(b, n=16):
    return " ".join("%02X" % x for x in b[:n]) + (" ..." if len(b) > n else "")

counts = {"records": 0, "groups": 0}
state = {"last_dial": None, "infos_since_dial": 0, "dial_tifc": None}

def parse_subs(rtype, data, indent):
    pos, edid = 0, None
    pad = " " * indent
    while pos < len(data):
        if pos + 6 > len(data): err("%s: truncated subrecord header at +%d" % (rtype, pos)); return edid
        st = data[pos:pos + 4].decode("latin1"); sz, = rd("H", data, pos + 4); pos += 6
        if pos + sz > len(data): err("%s/%s: size %d overruns record (%d left)" % (rtype, st, sz, len(data) - pos)); return edid
        b = data[pos:pos + sz]; pos += sz
        dec = DEC.get((rtype, st)) or DEC.get(("*", st))
        txt = ""
        if dec:
            try: txt = "  -> " + dec(b)
            except Exception as e: err("%s/%s decode failed: %s" % (rtype, st, e)); txt = "  -> DECODE ERROR"
            if "BAD SIZE" in txt: err("%s/%s bad size %d" % (rtype, st, sz))
        if st == "EDID" and not edid: edid = b.rstrip(b"\0").decode("cp1252")
        if rtype == "DIAL" and st == "TIFC": state["dial_tifc"] = rd("I", b, 0)[0] if sz == 4 else None
        print("%s    %s size=%d [%s]%s" % (pad, st, sz, hexp(b), txt))
    if pos != len(data): err("%s: subrecords end at %d, dataSize %d" % (rtype, pos, len(data)))
    return edid

def parse_block(buf, start, end, indent, parent_label=None):
    pos = start
    pad = " " * indent
    while pos < end:
        if pos + 24 > end: err("truncated header at 0x%X" % pos); return
        typ = buf[pos:pos + 4].decode("latin1")
        size, = rd("I", buf, pos + 4)
        if typ == "GRUP":
            lab_raw = buf[pos + 8:pos + 12]; gtype, = rd("I", buf, pos + 12)
            stamp, vc, ver, unk = rd("HHHH", buf, pos + 16)
            if size < 24 or pos + size > end:
                err("GRUP at 0x%X size %d exceeds parent (end 0x%X)" % (pos, size, end)); return
            lab = lab_raw.decode("latin1") if gtype == 0 else fid(rd("I", lab_raw, 0)[0])
            print("%sGRUP type=%d label=%s size=%d @0x%X" % (pad, gtype, lab, size, pos))
            counts["groups"] += 1
            if gtype == 7:
                if state["last_dial"] is None or rd("I", lab_raw, 0)[0] != state["last_dial"]:
                    err("topic-children GRUP label %s != preceding DIAL %s" % (lab, state["last_dial"]))
                state["infos_since_dial"] = 0
            parse_block(buf, pos + 24, pos + size, indent + 2)
            if gtype == 7 and state["dial_tifc"] is not None and state["dial_tifc"] != state["infos_since_dial"]:
                err("DIAL TIFC=%d but %d INFO in children group" % (state["dial_tifc"], state["infos_since_dial"]))
            pos += size
        else:
            flags, form, stamp, vc, ver, unk = rd("IIHHHH", buf, pos + 8)
            if pos + 24 + size > end:
                err("record %s at 0x%X dataSize %d exceeds container end" % (typ, pos, size)); return
            if flags & 0x40000: err("%s %08X is compressed (unsupported by dumper)" % (typ, form)); pos += 24 + size; continue
            counts["records"] += 1
            if typ == "DIAL": state["last_dial"] = form
            if typ == "INFO": state["infos_since_dial"] += 1
            print("%s%s form=%s flags=0x%X dataSize=%d ver=%d vc=%d/%d" % (pad, typ, fid(form), flags, size, ver, stamp, vc))
            edid = parse_subs(typ, buf[pos + 24:pos + 24 + size], indent)
            print("%s  EDID=%s" % (pad, edid))
            pos += 24 + size
    if pos != end: err("block ended at 0x%X, expected 0x%X" % (pos, end))

def main():
    if len(sys.argv) != 2: print(__doc__); sys.exit(2)
    buf = open(sys.argv[1], "rb").read()
    if buf[:4] != b"TES4": err("file does not start with TES4"); sys.exit(1)
    size, = rd("I", buf, 4); flags, form = rd("II", buf, 8); ver, = rd("H", buf, 20)
    print("TES4 flags=0x%X (master=%s light=%s localized=%s) form=%s ver=%d dataSize=%d" % (
        flags, bool(flags & 1), bool(flags & 0x200), bool(flags & 0x80), fid(form), ver, size))
    if 24 + size > len(buf): err("TES4 overruns file"); sys.exit(1)
    parse_subs("TES4", buf[24:24 + size], 0)
    # HEDR count check (spec: records only, excluding TES4 and GRUP headers)
    hedr = struct.unpack_from("<fiI", buf, 24 + 6)
    parse_block(buf, 24 + size, len(buf), 0)
    print("\nsummary: %d records, %d groups, file %d bytes" % (counts["records"], counts["groups"], len(buf)))
    if hedr[1] != counts["records"]: err("HEDR numRecords %d != actual %d" % (hedr[1], counts["records"]))
    if errors:
        print("%d ERROR(S)" % len(errors)); sys.exit(1)
    print("OK: all sizes consistent, 0 mismatches")

if __name__ == "__main__":
    main()
