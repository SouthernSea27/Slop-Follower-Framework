#!/usr/bin/env python3
"""Generate SFF.esp (Skyrim SE, TES5 format, ESL-flagged) and SFF.seq. Stdlib only.

Layout notes (SSE):
  record header 24 bytes: type[4] dataSize u32 flags u32 formID u32 stamp u16 vcinfo u16 version u16 unk u16
  GRUP header   24 bytes: 'GRUP' groupSize u32(incl. header) label[4] groupType u32 stamp u16 vcinfo u16 ver u16 unk u16
  subrecord: type[4] size u16 data
All records uncompressed, form version 44. Plugin is non-localized (inline zstrings).
"""
import os
import struct

OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dist")
ESP_PATH = os.path.join(OUT_DIR, "SFF.esp")
SEQ_PATH = os.path.join(OUT_DIR, "Seq", "SFF.seq")

FORM_VERSION = 44
TES4_FLAGS = 0x200          # ESL only
NEXT_OBJECT_ID = 0x81D
INCLUDE_EMPTY_OTFT_INAM = False   # toggle: UESP does not say whether an empty INAM is valid

# ---------------------------------------------------------------- FormIDs (table)
def L(n):                    # local FormID: file index 0x01 (one master -> own index is 1)
    return 0x01000000 | n

def S(n):                    # Skyrim.esm FormID (index 0x00)
    return n

ID = dict(
    FACT_Managed=L(0x801),
    QUST_Dialogue=L(0x802),
    MGEF_Summon=L(0x812),
    SPEL_Summon=L(0x813),
    OTFT_Empty=L(0x814),
    PACK_FollowRiding=L(0x818),
    MGEF_SummonSpell=L(0x816),
    SPEL_SummonSpell=L(0x817),
    MGEF_Recruit=L(0x819),
    SPEL_Recruit=L(0x81A),
    CONT_Sale=L(0x81B),
    CONT_Uniform=L(0x81C),
)
DELIVERY_SELF, DELIVERY_TARGET_ACTOR = 0, 3
FACTION_POTENTIAL_FOLLOWER = S(0x0005C84D)
EQUIP_VOICE = S(0x00025BEE)
EQUIP_EITHER_HAND = S(0x00013F44)
AV_CONJURATION = 19

# Dialogue table: key, DLBR id, DIAL id, INFO id, prompt, response, conditions
# condition tuple: (function, param1, compare, value, flags)  flags: 'OR' optional
F_GetActorValue, F_GetInFaction, F_GetGlobalValue = 14, 71, 74
F_IsInCombat, F_IsChild, F_GetPlayerTeammate = 289, 365, 453
AV_WAITING_FOR_PLAYER = 95
EQ, NE, GT, GE, LT, LE = 0, 1, 2, 3, 4, 5

# SFF adds no dialogue of its own: followers use the vanilla follower lines.

# ---------------------------------------------------------------- low level
def zstr(s):
    return s.encode("cp1252") + b"\0"

def sub(typ, data=b""):
    assert len(typ) == 4 and len(data) <= 0xFFFF
    return typ.encode("ascii") + struct.pack("<H", len(data)) + data

def u32(v): return struct.pack("<I", v)
def i32(v): return struct.pack("<i", v)
def f32(v): return struct.pack("<f", v)

class Record:
    def __init__(self, typ, formid, subs, flags=0, version=FORM_VERSION):
        self.typ, self.formid, self.subs, self.flags, self.version = typ, formid, subs, flags, version
    def count(self): return 1
    def pack(self):
        data = b"".join(self.subs)
        hdr = self.typ.encode("ascii") + struct.pack("<IIIHHHH", len(data), self.flags, self.formid,
                                                      0, 0, self.version, 0)
        return hdr + data

class Group:
    """label: 4-char string (top-level, gtype 0) or int formID (gtype 7 etc.)."""
    def __init__(self, label, gtype, children):
        self.label, self.gtype, self.children = label, gtype, children
    def count(self): return sum(c.count() for c in self.children)
    def pack(self):
        body = b"".join(c.pack() for c in self.children)
        lab = self.label.encode("ascii") if isinstance(self.label, str) else u32(self.label)
        return b"GRUP" + struct.pack("<I", 24 + len(body)) + lab + struct.pack("<IHHHH", self.gtype, 0, 0, 0, 0) + body

# ---------------------------------------------------------------- record builders
def ctda(func, p1, cmp_op, value, flags=""):
    opbyte = (cmp_op << 5)
    if "OR" in flags: opbyte |= 0x01
    if "GLOBAL" in flags: opbyte |= 0x04
    d = struct.pack("<B3x", opbyte) + f32(value) + struct.pack("<H2x", func) + u32(p1) + u32(0) \
        + u32(0) + u32(0) + i32(-1)        # param2, runOn=Subject, reference, param3=-1
    assert len(d) == 32
    return sub("CTDA", d)

def glob(edid, fid, value):
    return Record("GLOB", fid, [sub("EDID", zstr(edid)), sub("FNAM", b"f"), sub("FLTV", f32(value))])

def fact(edid, fid, name, flags):
    return Record("FACT", fid, [sub("EDID", zstr(edid)), sub("FULL", zstr(name)), sub("DATA", u32(flags))])

def qust(edid, fid, name):
    # DNAM 12 bytes: u16 flags, u8 priority, u8 formVersion(?), u32 zero, u32 type
    dnam = struct.pack("<HBBII", 0x0001, 60, FORM_VERSION, 0, 0)
    assert len(dnam) == 12
    return Record("QUST", fid, [sub("EDID", zstr(edid)), sub("FULL", zstr(name)), sub("DNAM", dnam),
                                sub("NEXT"), sub("ANAM", u32(0))])

def dlbr(edid, fid, quest, dial):
    return Record("DLBR", fid, [sub("EDID", zstr(edid)), sub("QNAM", u32(quest)), sub("TNAM", u32(0)),
                                sub("DNAM", u32(1)), sub("SNAM", u32(dial))])

def dial(edid, fid, prompt, branch, quest, info_count):
    return Record("DIAL", fid, [sub("EDID", zstr(edid)), sub("FULL", zstr(prompt)), sub("PNAM", f32(50.0)),
                                sub("BNAM", u32(branch)), sub("QNAM", u32(quest)),
                                sub("DATA", struct.pack("<BBH", 0, 0, 0)),
                                sub("SNAM", b"CUST"), sub("TIFC", u32(info_count))])

def info(edid, fid, response, prompt, conds):
    trdt = struct.pack("<IIIB3sIB3s", 0, 50, 0, 1, b"\0\0\0", 0, 0, b"\0\0\0")
    assert len(trdt) == 24
    subs = [sub("EDID", zstr(edid)), sub("ENAM", struct.pack("<HH", 0, 0)), sub("CNAM", b"\x00"),
            sub("TRDT", trdt), sub("NAM1", zstr(response)), sub("NAM2", zstr("")), sub("NAM3", zstr(""))]
    for c in conds:
        func, p1, op, val = c[:4]
        subs.append(ctda(func, p1, op, val, c[4] if len(c) > 4 else ""))
    subs.append(sub("RNAM", zstr(prompt)))
    return Record("INFO", fid, subs)

def otft(edid, fid):
    subs = [sub("EDID", zstr(edid))]
    if INCLUDE_EMPTY_OTFT_INAM: subs.append(sub("INAM"))
    return Record("OTFT", fid, subs)

def mgef(edid, fid, name, desc, skill=-1, base_cost=0.0, skill_mult=0.0, delivery=DELIVERY_SELF):
    NO_DURATION, NO_MAGNITUDE, NO_AREA, PAINLESS, NO_HIT_EFFECT = 1 << 9, 1 << 10, 1 << 11, 1 << 26, 1 << 27
    flags = NO_DURATION | NO_MAGNITUDE | NO_AREA | PAINLESS | NO_HIT_EFFECT
    fields = [  # (fmt, value) in xEdit/UESP order; total must be 152 bytes
        ("I", flags), ("f", base_cost), ("I", 0), ("i", skill), ("i", -1), # flags, base cost, assoc item, skill, resist
        ("H", 0), ("H", 0), ("I", 0), ("f", 0.0), ("I", 0), ("I", 0),      # counter cnt, unk, light, taper wt, hit/ench shader
        ("I", 0), ("I", 0), ("f", 0.0), ("f", 0.0), ("f", 0.0), ("f", 0.0),  # min skill, area, cast time, curve, duration, 2nd AV weight
        ("I", 1), ("i", -1), ("I", 0), ("I", 0),                           # archetype=Script, actor value, projectile, explosion
        ("I", 1), ("I", delivery), ("i", -1),                              # cast type=Fire&Forget, delivery, 2nd AV
        ("I", 0), ("I", 0), ("I", 0), ("f", skill_mult),                   # casting art, hit art, impact data, skill usage mult
        ("I", 0), ("f", 1.0), ("I", 0), ("I", 0), ("I", 0),                # dual art, dual scale, ench art, unk, unk
        ("I", 0), ("I", 0), ("I", 0), ("I", 0), ("f", 0.0), ("f", 0.0),    # equip ability, imagespace, perk, sound level, AI score, AI delay
    ]
    data = b"".join(struct.pack("<" + f, v) for f, v in fields)
    assert len(data) == 152, len(data)
    return Record("MGEF", fid, [sub("EDID", zstr(edid)), sub("FULL", zstr(name)), sub("DATA", data),
                                sub("DNAM", zstr(desc))])

def cont(edid, fid, name):
    # No model: SFF places one invisible reference and opens it from its menus.
    # DATA: flags (0 = no respawn), weight.
    return Record("CONT", fid, [sub("EDID", zstr(edid)), sub("OBND", b"\0" * 12), sub("FULL", zstr(name)),
                                sub("DATA", struct.pack("<Bf", 0, 0.0))])

def spel(edid, fid, name, desc, effect, spell_type=3, cost=0, charge=0.0, equip=None, delivery=DELIVERY_SELF):
    # SPIT: cost, flags (0x1 = not auto-calc), type (0 spell, 3 lesser power), charge time,
    # cast type (1 fire and forget), delivery (0 self), cast duration, range, half-cost perk
    spit = struct.pack("<IIIfIIffI", cost, 0x1, spell_type, charge, 1, delivery, 0.0, 0.0, 0)
    assert len(spit) == 36
    return Record("SPEL", fid, [sub("EDID", zstr(edid)), sub("OBND", b"\0" * 12), sub("FULL", zstr(name)),
                                sub("ETYP", u32(equip if equip is not None else EQUIP_VOICE)), sub("DESC", zstr(desc)), sub("SPIT", spit),
                                sub("EFID", u32(effect)), sub("EFIT", struct.pack("<fII", 0.0, 0, 0))])


# Copy of Skyrim.esm PlayerFollowerPackage (0005C84B, template FollowerPackageTemplate
# 000D530D) with its "Ride Horse?" input (uid 06) set to true. Used by SFF only while
# follower horses are enabled, so the vanilla record stays untouched. Subrecords after
# EDID, as read from Skyrim.esm with tools/esm_read.py.
FOLLOW_RIDING_SUBS = bytes.fromhex(
    "504b44540c0000000408120002ffe0fc0000505344540c00ffff00ffff00000000000000504b43550c00080000000d530d000a000000414e414d0a0053696e676c6552656600505444410c00000000001400000000000000414e414d0600466c6f617400434e414d040000008043414e414d0600466c6f617400434e414d04000000c043414e414d0500426f6f6c00434e414d010001414e414d09004c6f636174696f6e00504c44540c000c0000000000000000000000414e414d0500426f6f6c00434e414d010000414e414d0a0053696e676c6552656600505444410c00000000001400000000000000414e414d0600466c6f617400434e414d040000000000554e414d010000554e414d010001554e414d010002554e414d010006554e414d010009554e414d01000b554e414d01001a554e414d01001c584e414d01001b504f42410000494e414d0400000000005044544f08000000000000000000504f45410000494e414d0400000000005044544f08000000000000000000504f43410000494e414d0400000000005044544f08000000000000000000")

def pack_follow_riding():
    return Record("PACK", ID["PACK_FollowRiding"], [sub("EDID", zstr("SFF_FollowPlayerRiding")), FOLLOW_RIDING_SUBS])

# ---------------------------------------------------------------- assemble
def build():
    q = ID["QUST_Dialogue"]
    fact_recs = [fact("SFF_ManagedFaction", ID["FACT_Managed"], "SFF Followers", 0x1)]
    qust_recs = [qust("SFF_DialogueQuest", q, "SFF Dialogue")]
    otft_recs = [otft("SFF_EmptyOutfit", ID["OTFT_Empty"])]
    mgef_recs = [mgef("SFF_SummonEffect", ID["MGEF_Summon"], "Call Followers",
                      "Summons all of your followers to your side."),
                 mgef("SFF_SummonEffectSpell", ID["MGEF_SummonSpell"], "Call Followers",
                      "Summons your followers to your side.", skill=AV_CONJURATION, base_cost=50.0, skill_mult=1.0),
                 mgef("SFF_RecruitEffect", ID["MGEF_Recruit"], "Recruit",
                      "Asks the person you're looking at to follow you.", delivery=DELIVERY_TARGET_ACTOR)]
    spel_recs = [spel("SFF_SummonPower", ID["SPEL_Summon"], "Call Followers",
                      "Summons all of your followers to your side.", ID["MGEF_Summon"]),
                 spel("SFF_SummonSpell", ID["SPEL_SummonSpell"], "Call Followers",
                      "Summons your followers to your side.", ID["MGEF_SummonSpell"],
                      spell_type=0, cost=60, charge=0.5, equip=EQUIP_EITHER_HAND),
                 spel("SFF_RecruitPower", ID["SPEL_Recruit"], "Recruit",
                      "Asks the person you're looking at to follow you.", ID["MGEF_Recruit"],
                      delivery=DELIVERY_TARGET_ACTOR)]
    cont_recs = [cont("SFF_SaleChest", ID["CONT_Sale"], "Loot to sell"),
                 cont("SFF_UniformChest", ID["CONT_Uniform"], "Party uniform")]
    # canonical TES5 top-level order (xEdit wbRecordsOrder): FACT MGEF SPEL CONT QUST PACK OTFT
    # The (now empty) quest is kept so existing saves and the SEQ file stay consistent.
    return [Group("FACT", 0, fact_recs), Group("MGEF", 0, mgef_recs),
            Group("SPEL", 0, spel_recs), Group("CONT", 0, cont_recs), Group("QUST", 0, qust_recs), Group("PACK", 0, [pack_follow_riding()]),
            Group("OTFT", 0, otft_recs)]

def main():
    groups = build()
    nrec = sum(g.count() for g in groups)
    tes4 = Record("TES4", 0, [
        sub("HEDR", struct.pack("<fiI", 1.71, nrec, NEXT_OBJECT_ID)),   # numRecords excludes TES4 and GRUPs (per spec)
        sub("CNAM", zstr("SFF")), sub("SNAM", zstr("Slop Follower Framework")),
        sub("MAST", zstr("Skyrim.esm")), sub("DATA", struct.pack("<Q", 0))], flags=TES4_FLAGS)
    blob = tes4.pack() + b"".join(g.pack() for g in groups)
    os.makedirs(os.path.dirname(SEQ_PATH), exist_ok=True)
    with open(ESP_PATH, "wb") as f: f.write(blob)
    with open(SEQ_PATH, "wb") as f: f.write(u32(ID["QUST_Dialogue"]))
    print("wrote %s (%d bytes), %d records in %d top-level groups" % (ESP_PATH, len(blob), nrec, len(groups)))
    for g in groups: print("  GRUP %-4s %d records" % (g.label, g.count()))
    print("wrote %s (4 bytes: 0x%08X)" % (SEQ_PATH, ID["QUST_Dialogue"]))

if __name__ == "__main__":
    main()
