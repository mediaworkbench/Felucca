#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
"""FM6 factory patches (src/eng_fm6.c) -> a C header of packed 128-byte voices.

  tools/gen_fm6_patches.py OUT.h

Felucca's own patches, made for it (no factory ROM data of any instrument): written here as readable
operator settings, packed in the generic 128-byte 6-operator voice layout (the 32-voice bank's record).
Operators are listed as OP1..OP6; the packed record starts with OP6, as the format does.

This fork: 24 more after the first eight (F9..F32, SLOT 41..64: eng_fm6.c), patches other FM-1 firmwares made for
themselves, GPL-3.0 as this file: 16 from Melodee (Kerem Kilic, Ellic Studio; firmware/src/eng_fm6_rom.h at 73b54d4,
https://github.com/keremimo/melodee) and 8 from sloopDX (Sven Trogus; tools/gen_dx7_bank.py SYNTH at f4cca03,
https://github.com/zvenson/dxsloop), their values as they are, renamed where a name was taken. Append only: a
preset's place in PATCHES is its F number.
"""
import sys
from pathlib import Path


def op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0, fc=1, ff=0, det=7, mode=0, kvs=0, ams=0, rs=0,
       bp=39, ld=0, rd=0, lc=0, rc=0):
    return dict(r=r, l=l, ol=ol, fc=fc, ff=ff, det=det, mode=mode, kvs=kvs, ams=ams, rs=rs, bp=bp, ld=ld, rd=rd,
                lc=lc, rc=rc)


def voice(name, alg, ops, fb=0, oks=1, pr=(99, 99, 99, 99), pl=(50, 50, 50, 50), lfs=35, lfd=0, lpmd=0, lamd=0,
          lks=1, lfw=0, lpms=3, trnsp=24):
    """the 155-byte single-voice layout (OP6 first); alg 1..32"""
    assert len(ops) == 6 and 1 <= alg <= 32 and len(name) <= 10
    v = []
    for o in reversed(ops):                        # OP6 .. OP1
        v += list(o["r"]) + list(o["l"]) + [o["bp"], o["ld"], o["rd"], o["lc"], o["rc"], o["rs"], o["ams"],
                                            o["kvs"], o["ol"], o["mode"], o["fc"], o["ff"], o["det"]]
    v += list(pr) + list(pl) + [alg - 1, fb, oks, lfs, lfd, lpmd, lamd, lks, lfw, lpms, trnsp]
    v += [ord(c) for c in name.ljust(10)]
    assert len(v) == 155
    return v


def pack(v):
    """155 -> the 128-byte record (the C side: eng_fm6.c fm6_pack)"""
    b = []
    for k in range(6):
        o = v[k * 21:k * 21 + 21]
        b += o[0:11]
        b += [(o[11] & 3) | (o[12] & 3) << 2, (o[13] & 7) | (o[20] & 15) << 3, (o[14] & 3) | (o[15] & 7) << 2,
              o[16], (o[17] & 1) | (o[18] & 31) << 1, o[19]]
    b += v[126:135]
    b += [(v[135] & 7) | (v[136] & 1) << 3]
    b += v[137:141]
    b += [(v[141] & 1) | (v[142] & 7) << 1 | (v[143] & 7) << 4, v[144]]
    b += v[145:155]
    assert len(b) == 128 and all(0 <= x < 128 for x in b)
    return b


INIT = voice("INIT VOICE", 1, [op(ol=99)] + [op() for _ in range(5)], lpms=3)

# OP1..OP6. Algorithm 5 = three pairs (1<-2, 3<-4, 5<-6 with the feedback), 32 = six carriers.
PATCHES = [
    ("TINE EP", voice("TINE EP", 5, [
        op(r=(96, 25, 25, 67), l=(99, 75, 0, 0), ol=98, kvs=2, rs=3),
        op(r=(95, 50, 35, 78), l=(99, 75, 0, 0), ol=58, kvs=7, rs=3),
        op(r=(95, 20, 20, 50), l=(99, 95, 0, 0), ol=90, kvs=2, det=8, rs=2),
        op(r=(97, 62, 40, 60), l=(99, 60, 0, 0), ol=68, fc=14, kvs=6, rs=3),
        op(r=(95, 30, 20, 60), l=(99, 90, 0, 0), ol=78, det=6, kvs=1),
        op(r=(95, 40, 30, 60), l=(99, 80, 0, 0), ol=52, kvs=3)],
        fb=3, lfs=34, lfd=33, lfw=4, lpms=2)),
    ("BELL", voice("GLASS BELL", 5, [
        op(r=(99, 40, 25, 35), l=(99, 80, 0, 0), ol=96, kvs=1),
        op(r=(99, 35, 25, 35), l=(99, 70, 0, 0), ol=78, fc=3, ff=50, kvs=3),
        op(r=(99, 45, 30, 40), l=(99, 70, 0, 0), ol=84, fc=2, ff=38, det=9, kvs=1),
        op(r=(99, 50, 30, 40), l=(99, 60, 0, 0), ol=70, fc=5, kvs=3),
        op(r=(99, 60, 40, 45), l=(99, 50, 0, 0), ol=78, fc=5, ff=40, det=5),
        op(r=(99, 60, 40, 45), l=(99, 50, 0, 0), ol=60)],
        fb=0, lpms=0)),
    ("FM BASS", voice("ROUND BASS", 5, [
        op(r=(99, 40, 30, 75), l=(99, 85, 70, 0), ol=99, kvs=2),
        op(r=(99, 60, 40, 75), l=(99, 72, 55, 0), ol=80, kvs=5),
        op(r=(99, 55, 40, 75), l=(99, 70, 50, 0), ol=80, det=8, kvs=1),
        op(r=(99, 72, 50, 75), l=(99, 65, 40, 0), ol=78, fc=2, kvs=6),
        op(ol=0),
        op(ol=0)],
        fb=0, lpms=0)),
    ("BRASS", voice("BRASS SECT", 5, [
        op(r=(65, 50, 40, 60), l=(99, 92, 90, 0), ol=98, kvs=1),
        op(r=(55, 50, 40, 60), l=(99, 88, 85, 0), ol=80, kvs=3),
        op(r=(62, 50, 40, 60), l=(99, 92, 90, 0), ol=92, det=9, kvs=1),
        op(r=(50, 50, 40, 60), l=(99, 88, 85, 0), ol=78, kvs=3),
        op(r=(62, 50, 40, 60), l=(99, 92, 90, 0), ol=88, det=5, kvs=1),
        op(r=(52, 50, 40, 60), l=(99, 85, 82, 0), ol=72, kvs=2)],
        fb=5, pr=(80, 60, 99, 60), pl=(46, 50, 50, 50), lfs=33, lfd=50, lpmd=6, lfw=4, lpms=3)),
    ("PAD", voice("SOFT PAD", 5, [
        op(r=(40, 30, 40, 40), l=(99, 95, 90, 0), ol=92, det=5),
        op(r=(35, 30, 40, 40), l=(85, 90, 80, 0), ol=60, kvs=1),
        op(r=(40, 30, 40, 40), l=(99, 95, 90, 0), ol=92, det=10),
        op(r=(30, 25, 40, 40), l=(80, 90, 85, 0), ol=55, fc=2, kvs=1),
        op(r=(38, 30, 40, 40), l=(99, 95, 90, 0), ol=80, fc=2),
        op(r=(35, 30, 40, 40), l=(85, 90, 85, 0), ol=50)],
        fb=2, lfs=30, lfd=60, lpmd=4, lfw=4, lpms=2)),
    ("MARIMBA", voice("WOOD BARS", 5, [
        op(r=(99, 52, 40, 55), l=(99, 0, 0, 0), ol=99, kvs=2, rs=2),
        op(r=(99, 75, 50, 60), l=(99, 0, 0, 0), ol=70, fc=4, kvs=5, rs=3),
        op(r=(99, 70, 50, 60), l=(99, 0, 0, 0), ol=72, fc=4, kvs=3, rs=3),
        op(r=(99, 80, 50, 60), l=(99, 0, 0, 0), ol=45, kvs=3, rs=3),
        op(ol=0),
        op(ol=0)],
        fb=0, lpms=0)),
    ("ORGAN", voice("DRAWBARS", 32, [
        op(r=(99, 99, 99, 85), l=(99, 99, 99, 0), ol=90),
        op(r=(99, 99, 99, 85), l=(99, 99, 99, 0), ol=84, fc=0),
        op(r=(99, 99, 99, 85), l=(99, 99, 99, 0), ol=86, fc=2),
        op(r=(99, 99, 99, 85), l=(99, 99, 99, 0), ol=76, fc=3),
        op(r=(99, 99, 99, 85), l=(99, 99, 99, 0), ol=78, fc=4),
        op(r=(99, 99, 99, 85), l=(99, 99, 99, 0), ol=72, fc=1, ff=50)],
        fb=0, lfs=60, lpmd=3, lfw=4, lpms=3)),
    ("PLUCK", voice("NYLON PICK", 5, [
        op(r=(99, 45, 30, 60), l=(99, 60, 0, 0), ol=98, kvs=2, rs=2),
        op(r=(99, 70, 40, 60), l=(99, 40, 0, 0), ol=76, fc=3, kvs=4, rs=2),
        op(r=(99, 60, 40, 60), l=(99, 30, 0, 0), ol=74, fc=2, det=8, kvs=2, rs=2),
        op(r=(99, 75, 40, 60), l=(99, 30, 0, 0), ol=68, kvs=3, rs=2),
        op(ol=0),
        op(ol=0)],
        fb=0, lpms=0)),
    # Melodee's TINE EP: tine electric piano: three pairs; OP4 (x14) is the bell of the tine, gone in 0.2 s
    ("TINE EP 2", voice("TINE EP 2", 5, [
        op(r=(96, 35, 25, 60), l=(99, 0, 0, 0), ol=98, det=8, kvs=2, rs=3),
        op(r=(95, 45, 25, 66), l=(99, 0, 0, 0), ol=70, det=6, kvs=6, rs=3),
        op(r=(96, 33, 25, 58), l=(99, 0, 0, 0), ol=92, kvs=2, rs=3),
        op(r=(99, 70, 40, 60), l=(99, 0, 0, 0), ol=66, fc=14, kvs=7, rs=3, bp=51, rd=34, rc=1),
        op(r=(96, 36, 25, 60), l=(99, 0, 0, 0), ol=82, det=4, kvs=2, rs=3),
        op(r=(95, 50, 25, 66), l=(99, 0, 0, 0), ol=60, det=10, kvs=6, rs=3)],
        fb=2, lpms=0)),
    # sloopDX's EPIANO 2
    ("EPIANO 2", voice("EPIANO 2", 5, [
        op(r=(96, 30, 22, 70), l=(99, 80, 0, 0), ol=99, kvs=3, rs=3),
        op(r=(97, 60, 40, 80), l=(99, 60, 0, 0), ol=66, kvs=7, rs=3),
        op(r=(96, 30, 22, 70), l=(99, 80, 0, 0), ol=90, det=9, kvs=3, rs=3),
        op(r=(98, 70, 40, 80), l=(99, 50, 0, 0), ol=50, fc=17, kvs=7, rs=3),
        op(r=(96, 35, 25, 70), l=(99, 80, 0, 0), ol=80, det=5, kvs=3, rs=3),
        op(r=(97, 50, 30, 80), l=(99, 60, 0, 0), ol=64, kvs=7, rs=3)],
        fb=0, lpms=0)),
    # Melodee's CLAVINET: clavinet: bright, nasal pluck that holds while the key is down
    ("CLAVINET", voice("CLAVINET", 5, [
        op(r=(99, 42, 30, 85), l=(99, 86, 62, 0), ol=99, kvs=2, rs=3),
        op(r=(99, 60, 40, 85), l=(99, 72, 50, 0), ol=78, fc=3, kvs=6, rs=3),
        op(r=(99, 42, 30, 85), l=(99, 86, 62, 0), ol=84, det=9, kvs=2, rs=3),
        op(r=(99, 70, 50, 85), l=(99, 60, 40, 0), ol=80, kvs=6, rs=3),
        op(r=(99, 46, 34, 85), l=(99, 80, 55, 0), ol=70, fc=2, kvs=2, rs=3),
        op(r=(99, 64, 44, 85), l=(99, 66, 46, 0), ol=60, fc=5, kvs=5, rs=3)],
        fb=5, lpms=0)),
    # sloopDX's CLAV
    ("CLAV 2", voice("CLAV 2", 3, [
        op(r=(99, 60, 40, 80), l=(99, 70, 0, 0), ol=96, kvs=3, rs=3),
        op(r=(99, 70, 50, 80), l=(99, 60, 0, 0), ol=80, kvs=6, rs=3),
        op(r=(99, 80, 60, 80), l=(99, 50, 0, 0), ol=72, fc=3, kvs=6),
        op(r=(99, 60, 40, 80), l=(99, 70, 0, 0), ol=90, fc=2, kvs=3, rs=3),
        op(r=(99, 70, 50, 80), l=(99, 60, 0, 0), ol=76, kvs=6),
        op(r=(99, 80, 60, 80), l=(99, 50, 0, 0), ol=66, fc=5, kvs=6)],
        fb=6, lpms=0)),
    # Melodee's DRAWBARS: drawbar organ: six carriers at 16' 8' 5 1/3' 4' 2 2/3' 2', a little vibrato
    ("DRAWBARS 2", voice("DRAWBARS 2", 32, [
        op(r=(99, 99, 99, 88), l=(99, 99, 99, 0), ol=84, fc=0),
        op(r=(99, 99, 99, 88), l=(99, 99, 99, 0), ol=90),
        op(r=(99, 99, 99, 88), l=(99, 99, 99, 0), ol=78, ff=50),
        op(r=(99, 99, 99, 88), l=(99, 99, 99, 0), ol=82, fc=2),
        op(r=(99, 99, 99, 88), l=(99, 99, 99, 0), ol=72, fc=3),
        op(r=(99, 99, 99, 88), l=(99, 99, 99, 0), ol=70, fc=4)],
        fb=2, lfs=36, lpmd=4, lks=0, lfw=4)),
    # Melodee's STRINGS: strings: three detuned saw-like pairs, slow attack, delayed vibrato
    ("STRINGS", voice("STRINGS", 5, [
        op(r=(42, 30, 50, 40), l=(99, 95, 95, 0), ol=92, det=10, kvs=1, rs=1),
        op(r=(40, 30, 50, 40), l=(86, 80, 80, 0), ol=76, kvs=2, rs=1),
        op(r=(42, 30, 50, 40), l=(99, 95, 95, 0), ol=92, det=4, kvs=1, rs=1),
        op(r=(40, 30, 50, 40), l=(86, 80, 80, 0), ol=76, kvs=2, rs=1),
        op(r=(42, 30, 50, 40), l=(99, 95, 95, 0), ol=84, kvs=1, rs=1),
        op(r=(40, 30, 50, 40), l=(86, 80, 80, 0), ol=70, kvs=2, rs=1)],
        fb=6, oks=0, lfs=30, lfd=50, lpmd=8, lks=0, lfw=4)),
    # Melodee's GLASS PAD: glass pad: x1 / x2 pairs with a x1.41 shimmer, slow both ways
    ("GLASS PAD", voice("GLASS PAD", 5, [
        op(r=(38, 30, 30, 34), l=(99, 92, 90, 0), ol=94, det=9, kvs=1),
        op(r=(32, 26, 30, 34), l=(90, 70, 66, 0), ol=70, ff=41, kvs=2),
        op(r=(38, 30, 30, 34), l=(99, 92, 90, 0), ol=88, fc=2, det=5, kvs=1),
        op(r=(30, 26, 30, 34), l=(88, 70, 66, 0), ol=62, fc=3, kvs=2),
        op(r=(38, 30, 30, 34), l=(99, 92, 90, 0), ol=80, kvs=1),
        op(r=(34, 30, 30, 34), l=(90, 80, 78, 0), ol=58, kvs=2)],
        fb=3, oks=0, lfs=24, lfd=40, lpmd=5, lks=0, lfw=4)),
    # Melodee's BRASS SECT: brass: OP6 with feedback drives three carriers, a slower modulator swell
    ("BRASS 2", voice("BRASS 2", 22, [
        op(r=(70, 60, 50, 70), l=(99, 92, 90, 0), ol=97, kvs=1, rs=2),
        op(r=(55, 50, 40, 70), l=(80, 95, 90, 0), ol=82, kvs=3, rs=2),
        op(r=(72, 60, 50, 70), l=(99, 94, 92, 0), ol=95, det=9, kvs=1, rs=2),
        op(r=(72, 60, 50, 70), l=(99, 94, 92, 0), ol=93, det=5, kvs=1, rs=2),
        op(r=(72, 50, 45, 70), l=(99, 90, 88, 0), ol=80, det=8, kvs=1, rs=2),
        op(r=(48, 60, 40, 66), l=(95, 97, 92, 0), ol=84, kvs=3, rs=2)],
        fb=6, lfs=34, lfd=40, lpmd=4, lks=0, lfw=4)),
    # Melodee's SYNC LEAD: lead: one carrier, three modulator chains, OP6 feedback for a saw edge
    ("SYNC LEAD", voice("SYNC LEAD", 16, [
        op(r=(99, 50, 40, 70), l=(99, 94, 90, 0), ol=99, kvs=1, rs=2),
        op(r=(99, 60, 45, 70), l=(99, 86, 80, 0), ol=76, kvs=4, rs=2),
        op(r=(99, 55, 45, 70), l=(99, 82, 76, 0), ol=66, fc=2, kvs=4, rs=2),
        op(r=(99, 70, 50, 70), l=(99, 60, 40, 0), ol=60, fc=3, kvs=5, rs=2),
        op(r=(99, 60, 45, 70), l=(99, 88, 84, 0), ol=72, det=8, kvs=3, rs=2),
        op(r=(99, 60, 45, 70), l=(99, 88, 84, 0), ol=76, det=6, kvs=3, rs=2)],
        fb=7, lfs=38, lfd=45, lpmd=6, lks=0, lfw=4)),
    # Melodee's FLUTE: flute: a soft x1 pair with a little feedback breath on a quiet third carrier
    ("FLUTE", voice("FLUTE", 5, [
        op(r=(62, 40, 50, 60), l=(99, 96, 96, 0), ol=97, kvs=2, rs=1),
        op(r=(54, 40, 50, 60), l=(80, 66, 64, 0), ol=64, kvs=4, rs=1),
        op(r=(60, 40, 50, 60), l=(99, 90, 90, 0), ol=58, fc=2, kvs=2, rs=1),
        op(r=(56, 40, 50, 60), l=(90, 80, 80, 0), ol=50, kvs=4, rs=1),
        op(r=(70, 50, 50, 60), l=(99, 70, 60, 0), ol=50, kvs=2, rs=1),
        op(r=(70, 50, 50, 60), l=(99, 80, 76, 0), ol=48, fc=9, kvs=2, rs=1)],
        fb=7, oks=0, lfs=33, lfd=60, lpmd=7, lks=0, lfw=4)),
    # sloopDX's SAW LEAD
    ("SAW LEAD", voice("SAW LEAD", 32, [
        op(r=(95, 40, 30, 65), l=(99, 92, 88, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(95, 40, 30, 65), l=(99, 92, 88, 0), ol=90, det=4),
        op(r=(95, 40, 30, 65), l=(99, 92, 88, 0), ol=92, det=10)],
        fb=7, lfs=34, lfd=50, lpmd=5, lks=0, lfw=4, lpms=2)),
    # Melodee's SOLID BASS: solid bass: x0.5 carrier and modulator, a x3 click pair on top
    ("SOLID BASS", voice("SOLID BASS", 1, [
        op(r=(99, 52, 30, 72), l=(99, 88, 78, 0), ol=99, fc=0, kvs=1, rs=2),
        op(r=(99, 64, 40, 72), l=(99, 72, 55, 0), ol=80, fc=0, kvs=5, rs=2),
        op(r=(99, 80, 50, 72), l=(99, 55, 0, 0), ol=72, kvs=2, rs=2),
        op(r=(99, 86, 50, 72), l=(99, 30, 0, 0), ol=70, fc=3, kvs=4, rs=2),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, lpms=0)),
    # Melodee's SAW BASS: synth bass: OP6 feedback saw down a modulator chain, a fast filter-like decay
    ("SAW BASS", voice("SAW BASS", 7, [
        op(r=(99, 56, 40, 74), l=(99, 86, 80, 0), ol=99, kvs=1, rs=2),
        op(r=(99, 70, 50, 74), l=(99, 60, 40, 0), ol=74, kvs=5, rs=2),
        op(r=(99, 56, 40, 74), l=(99, 86, 80, 0), ol=84, fc=0, kvs=1, rs=2),
        op(r=(99, 74, 50, 74), l=(99, 56, 30, 0), ol=78, kvs=5, rs=2),
        op(r=(99, 70, 50, 74), l=(99, 64, 50, 0), ol=70, kvs=5, rs=2),
        op(r=(99, 70, 50, 74), l=(99, 70, 60, 0), ol=72, kvs=4, rs=2)],
        fb=6, lpms=0)),
    # sloopDX's SLAP BASS
    ("SLAP BASS", voice("SLAP BASS", 16, [
        op(r=(99, 45, 30, 75), l=(99, 85, 80, 0), ol=99, fc=0, kvs=2),
        op(r=(99, 70, 45, 75), l=(99, 65, 50, 0), ol=78, fc=0, kvs=6),
        op(r=(99, 85, 60, 75), l=(99, 40, 0, 0), ol=70, fc=2, kvs=7),
        op(r=(99, 90, 60, 75), l=(99, 30, 0, 0), ol=60, fc=5, kvs=7),
        op(r=(99, 80, 50, 75), l=(99, 45, 0, 0), ol=72, kvs=6),
        op(r=(99, 85, 60, 75), l=(99, 40, 0, 0), ol=65, fc=7, kvs=7)],
        fb=5, lpms=0)),
    # sloopDX's SUB BASS
    ("SUB BASS", voice("SUB BASS", 1, [
        op(r=(99, 50, 40, 72), l=(99, 95, 92, 0), ol=99, fc=0, kvs=1),
        op(r=(99, 60, 40, 72), l=(99, 60, 40, 0), ol=62, fc=0, kvs=5),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, lpms=0)),
    # sloopDX's 808 SUB
    ("808 SUB", voice("808 SUB", 1, [
        op(r=(99, 34, 24, 68), l=(99, 86, 0, 0), ol=99, fc=0),
        op(r=(99, 62, 40, 68), l=(99, 40, 0, 0), ol=62, fc=0, kvs=5),
        op(r=(99, 90, 50, 70), l=(99, 0, 0, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, pr=(72, 99, 99, 0), pl=(50, 50, 50, 66), lpms=0)),
    # sloopDX's REESE
    ("REESE", voice("REESE", 5, [
        op(r=(90, 40, 30, 66), l=(99, 94, 92, 0), ol=90, fc=0),
        op(r=(90, 40, 30, 66), l=(99, 90, 88, 0), ol=80, fc=0),
        op(r=(90, 40, 30, 66), l=(99, 94, 92, 0), ol=90, fc=0, ff=1),
        op(r=(90, 40, 30, 66), l=(99, 90, 88, 0), ol=80, fc=0, ff=1),
        op(r=(90, 40, 30, 66), l=(99, 96, 94, 0), ol=86, fc=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, lfs=20, lpms=0)),
    # Melodee's MARIMBA: marimba: a x4 mallet on the body, overtone pair at x4 / x10
    ("MARIMBA 2", voice("MARIMBA 2", 5, [
        op(r=(99, 56, 40, 56), l=(99, 0, 0, 0), ol=99, kvs=3, rs=3),
        op(r=(99, 80, 50, 60), l=(99, 0, 0, 0), ol=70, fc=4, kvs=5, rs=3),
        op(r=(99, 68, 50, 60), l=(99, 0, 0, 0), ol=68, fc=4, kvs=3, rs=3),
        op(r=(99, 84, 60, 60), l=(99, 0, 0, 0), ol=50, fc=10, kvs=5, rs=3),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, lpms=0)),
    # Melodee's HARP: harp: plucked, about two seconds, a x2 pair for the string
    ("HARP", voice("HARP", 5, [
        op(r=(99, 38, 28, 50), l=(99, 0, 0, 0), ol=98, kvs=2, rs=4),
        op(r=(99, 56, 35, 50), l=(99, 0, 0, 0), ol=70, kvs=5, rs=4),
        op(r=(99, 40, 28, 50), l=(99, 0, 0, 0), ol=82, fc=2, det=9, kvs=2, rs=4),
        op(r=(99, 64, 40, 50), l=(99, 0, 0, 0), ol=56, fc=2, kvs=5, rs=4),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, lpms=0)),
    # Melodee's KALIMBA: kalimba: a x5 tine over a short body, quick to fade
    ("KALIMBA", voice("KALIMBA", 5, [
        op(r=(99, 52, 40, 54), l=(99, 0, 0, 0), ol=99, kvs=3, rs=3),
        op(r=(99, 76, 50, 56), l=(99, 0, 0, 0), ol=64, fc=5, kvs=6, rs=3),
        op(r=(99, 62, 46, 54), l=(99, 0, 0, 0), ol=74, fc=3, kvs=3, rs=3),
        op(r=(99, 84, 60, 56), l=(99, 0, 0, 0), ol=54, fc=9, kvs=6, rs=3),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, lpms=0)),
    # sloopDX's KOTO
    ("KOTO", voice("KOTO", 5, [
        op(r=(99, 45, 30, 60), l=(99, 65, 0, 0), ol=98, kvs=3, rs=3),
        op(r=(99, 75, 50, 65), l=(99, 40, 0, 0), ol=78, fc=3, kvs=7, rs=3),
        op(r=(99, 55, 35, 60), l=(99, 60, 0, 0), ol=80, det=9, kvs=3, rs=3),
        op(r=(99, 80, 55, 65), l=(99, 35, 0, 0), ol=70, fc=9, kvs=7, rs=3),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=3, lpms=0)),
    # Melodee's BELLS: bells: three inharmonic pairs (x3.5, x5.4, x7) over long decays
    ("BELLS", voice("BELLS", 5, [
        op(r=(99, 30, 20, 34), l=(99, 72, 0, 0), ol=96, kvs=2, rs=1),
        op(r=(99, 40, 25, 34), l=(99, 60, 0, 0), ol=72, fc=3, ff=17, kvs=4, rs=1),
        op(r=(99, 34, 22, 34), l=(99, 66, 0, 0), ol=84, fc=2, det=10, kvs=2, rs=1),
        op(r=(99, 46, 25, 34), l=(99, 50, 0, 0), ol=64, fc=5, ff=8, kvs=4, rs=1),
        op(r=(99, 28, 20, 34), l=(99, 70, 0, 0), ol=80, det=4, kvs=2, rs=1),
        op(r=(99, 50, 30, 34), l=(99, 40, 0, 0), ol=56, fc=7, kvs=4, rs=1)],
        fb=0, lpms=0)),
    # Melodee's TUBULAR: tubular bells: x1 against x3.5, struck, a long ring
    ("TUBULAR", voice("TUBULAR", 5, [
        op(r=(99, 26, 20, 34), l=(99, 80, 0, 0), ol=96, kvs=2, rs=1),
        op(r=(99, 34, 22, 34), l=(99, 70, 0, 0), ol=74, fc=3, ff=17, kvs=4, rs=1),
        op(r=(99, 26, 20, 34), l=(99, 80, 0, 0), ol=82, det=11, kvs=2, rs=1),
        op(r=(99, 38, 24, 34), l=(99, 60, 0, 0), ol=66, fc=3, ff=17, kvs=4, rs=1),
        op(r=(99, 30, 22, 34), l=(99, 70, 0, 0), ol=60, fc=2, kvs=2, rs=1),
        op(r=(99, 50, 30, 34), l=(99, 30, 0, 0), ol=48, ff=41, kvs=4, rs=1)],
        fb=0, lpms=0)),
    # Melodee's STEEL DRUM: steel drum: x1 carrier against a x3.4 modulator, a short pitch dip
    ("STEEL DRUM", voice("STEEL DRUM", 5, [
        op(r=(99, 46, 34, 50), l=(99, 30, 0, 0), ol=98, kvs=3, rs=3),
        op(r=(99, 60, 40, 52), l=(99, 20, 0, 0), ol=72, fc=3, ff=13, kvs=5, rs=3),
        op(r=(99, 50, 36, 50), l=(99, 25, 0, 0), ol=80, fc=2, kvs=3, rs=3),
        op(r=(99, 70, 46, 52), l=(99, 10, 0, 0), ol=58, fc=6, kvs=5, rs=3),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0),
        op(r=(99, 99, 99, 99), l=(99, 99, 99, 0), ol=0)],
        fb=0, pr=(99, 70, 99, 99), pl=(44, 50, 50, 50), lpms=0)),
]


def c_rows(b):
    return ",\n".join("     " + ", ".join(f"{x:3d}" for x in b[i:i + 16]) for i in range(0, len(b), 16))


def main(path):
    L = ["/* generated by tools/gen_fm6_patches.py: FM6's own factory patches, packed (128 bytes) */",
         "#pragma once", "#include <stdint.h>", f"#define FM6_NFACTORY {len(PATCHES)}",
         "static const uint8_t FM6_INIT[128] = {", c_rows(pack(INIT)), "};",
         f"static const uint8_t FM6_FACTORY[{len(PATCHES)}][128] = {{"]
    for name, v in PATCHES:
        L += [f"    {{/* {name} */", c_rows(pack(v)) + "},"]
    L += ["};"]
    Path(path).write_text("\n".join(L) + "\n")
    print(f"fm6 patches: {len(PATCHES)} -> {path}")


def js():
    """the same patches as the web editor's mock device holds them (web/editor.html FM6 INIT_PK, FACTORY_PK)"""
    a = lambda b: "[" + ",".join(str(x) for x in b) + "]"
    print("  const INIT_PK = " + a(pack(INIT)) + ";")
    print("  const FACTORY_PK = [")
    for name, v in PATCHES:
        print("    " + a(pack(v)) + ",   /* " + name + " */")
    print("  ];")


if __name__ == "__main__":
    js() if sys.argv[1] == "--js" else main(sys.argv[1])
