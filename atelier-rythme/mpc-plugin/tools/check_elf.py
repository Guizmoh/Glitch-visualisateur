#!/usr/bin/env python3
"""check_elf.py - vérifie qu'un .so est chargeable par la MPC.

Contrôle : architecture (ARM 32 hard-float / AArch64), bibliothèques requises (libc, libm, libpthread, libdl,
ld-linux seulement : la libc++ doit être liée en statique), versions glibc demandées (<= 2.39, cible 2.31),
et symboles exportés (VSTPluginMain uniquement).
"""
import struct, sys

ALLOWED = {"libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "ld-linux-armhf.so.3", "ld-linux-aarch64.so.1"}

def check(path):
    d = open(path, "rb").read()
    if d[:4] != b"\x7fELF": return [f"{path}: pas un ELF"]
    is64 = d[4] == 2; E = "<"
    if is64:
        (e_type, e_machine, _, _, _, e_shoff, e_flags, _, _, _, e_shentsize, e_shnum, e_shstrndx) = struct.unpack_from(E + "HHIQQQIHHHHHH", d, 16)
    else:
        (e_type, e_machine, _, _, _, e_shoff, e_flags, _, _, _, e_shentsize, e_shnum, e_shstrndx) = struct.unpack_from(E + "HHIIIIIHHHHHH", d, 16)
    errs, info = [], []
    arch = {40: "ARM 32 bits", 183: "AArch64"}.get(e_machine, f"machine {e_machine}")
    info.append(arch)
    if e_type != 3: errs.append("pas une bibliothèque partagée")
    if e_machine == 40 and not (e_flags & 0x400): errs.append("ARM sans ABI hard-float")
    if e_machine not in (40, 183): errs.append("architecture non MPC")
    secs = []
    for i in range(e_shnum):
        o = e_shoff + i * e_shentsize
        if is64: name, typ, flags, addr, off, size, link, inf, align, ent = struct.unpack_from(E + "IIQQQQIIQQ", d, o)
        else: name, typ, flags, addr, off, size, link, inf, align, ent = struct.unpack_from(E + "IIIIIIIIII", d, o)
        secs.append(dict(name=name, type=typ, off=off, size=size, link=link, ent=ent, info=inf))
    def cstr(off):
        return d[off:d.index(b"\0", off)].decode()
    shstr = secs[e_shstrndx]["off"]
    for s in secs: s["n"] = cstr(shstr + s["name"])
    by = {s["n"]: s for s in secs}
    dynstr = by[".dynstr"]["off"]
    # bibliothèques requises
    needed = []
    dyn = by[".dynamic"]; esz = 16 if is64 else 8
    for o in range(dyn["off"], dyn["off"] + dyn["size"], esz):
        tag, val = struct.unpack_from(E + ("qQ" if is64 else "iI"), d, o)
        if tag == 0: break
        if tag == 1: needed.append(cstr(dynstr + val))
    bad = [n for n in needed if n not in ALLOWED]
    if bad: errs.append("dépendances interdites : " + ", ".join(bad))
    info.append("dépend de " + ", ".join(needed))
    # versions glibc (.gnu.version_r)
    vers = []
    if ".gnu.version_r" in by:
        s = by[".gnu.version_r"]; o = s["off"]
        while True:
            vn_version, vn_cnt, vn_file, vn_aux, vn_next = struct.unpack_from(E + "HHIII", d, o)
            a = o + vn_aux
            for _ in range(vn_cnt):
                vna_hash, vna_flags, vna_other, vna_name, vna_next = struct.unpack_from(E + "IHHII", d, a)
                vers.append(cstr(dynstr + vna_name)); a += vna_next
            if not vn_next: break
            o += vn_next
    g = sorted({tuple(int(x) for x in v.split("_")[1].split(".")) for v in vers if v.startswith("GLIBC_")})
    if g:
        info.append("glibc max " + ".".join(map(str, g[-1])))
        if g[-1] > (2, 39): errs.append("glibc trop récente")
    # symboles exportés
    s = by[".dynsym"]; exported = []
    for o in range(s["off"], s["off"] + s["size"], s["ent"]):
        if is64: st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from(E + "IBBHQQ", d, o)
        else: st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from(E + "IIIBBH", d, o)
        if st_shndx != 0 and (st_info >> 4) in (1, 2) and st_name: exported.append(cstr(dynstr + st_name))
    if exported != ["VSTPluginMain"]: errs.append("symboles exportés : " + ", ".join(exported))
    else: info.append("exporte VSTPluginMain")
    info.append(f"{len(d) // 1024} Ko")
    print(("OK    " if not errs else "ERREUR") + f" {path.split('/')[-1]} : " + " ; ".join(info))
    return [f"{path}: {e}" for e in errs]

if __name__ == "__main__":
    errs = [e for p in sys.argv[1:] for e in check(p)]
    for e in errs: print("  -", e)
    sys.exit(1 if errs else 0)
