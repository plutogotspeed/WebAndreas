#!/usr/bin/env python3
"""Writes src/Game/Control/CheatKeys.h, the hash of every cheat's text, for CCheat::m_aCheatHashKeys.

usage: cheat-keys.py [--check]

A cheat's key is CKeyGen::GetKey of its text reversed: a CRC-32 without the final inversion (JAMCRC).
CCheat::AddToCheatString keeps the typed keys newest first and hashes them from there, so the text it looks for is
the cheat's backwards. The texts are Android's CCheat::m_aCheatStrings (../gtasa-android/src/Code/Control/cheat.cpp),
in its order, and the names are Android's eCheat names (cheat.h) without _CHEAT. PC's exe has no strings array, only
the keys, so the texts live here and not in the game's source.

PC's table is Android's m_aCheatHashKeys, not quite its m_aCheatStrings: the strings have THEGAMBLER (Android's
THE_GAMBLER_CHEAT) where the keys, and PC's eCheat, don't, so every cheat after it is one slot earlier in the table
than in the strings. Android's empty strings are the slots the table leaves 0.

The header is committed, so building never needs this tool: run it again only if what it writes should change, and
--check (which writes nothing, and fails if the committed header isn't what it would write) to see that it's up to
date.
"""
import argparse
import difflib
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "src", "Game", "Control", "CheatKeys.h")
NUM_CHEATS = 92

# Android's cheat.cpp, CCheat::m_aCheatStrings, in its order, with Android's cheat.h eCheat name for each (without
# _CHEAT; the strings start at WEAPON1, and WEAPON4 and the debug cheats from TIMETRAVEL to SHOWTARGETING have none).
# An empty text is a slot PC's table leaves 0. False marks the one string PC's table has no slot for.
CHEATS = [
    ("WEAPON1", "THUGSARMOURY"),
    ("WEAPON2", "PROFESSIONALSKIT"),
    ("WEAPON3", "NUTTERSTOYS"),
    ("MONEYARMOURHEALTH", "INEEDSOMEHELP"),
    ("WANTEDLEVELUP", "TURNUPTHEHEAT"),
    ("WANTEDLEVELDOWN", "TURNDOWNTHEHEAT"),
    ("SUNNYWEATHER", "PLEASANTLYWARM"),
    ("EXTRASUNNYWEATHER", "TOODAMNHOT"),
    ("CLOUDYWEATHER", "DULLDULLDAY"),
    ("RAINYWEATHER", "STAYINANDWATCHTV"),
    ("FOGGYWEATHER", "CANTSEEWHEREIMGOING"),
    ("FASTWEATHER", "TIMEJUSTFLIESBY"),
    ("FASTTIME", "SPEEDITUP"),
    ("SLOWTIME", "SLOWITDOWN"),
    ("MAYHEM", "ROUGHNEIGHBOURHOOD"),
    ("EVERYBODYATTACKSPLAYER", "STOPPICKINGONME"),
    ("WEAPONSFORALL", "SURROUNDEDBYNUTTERS"),
    ("TANK", "TIMETOKICKASS"),
    ("STOCKCAR", "OLDSPEEDDEMON"),
    ("STOCKCAR2", ""),
    ("STOCKCAR3", "NOTFORPUBLICROADS"),
    ("STOCKCAR4", "JUSTTRYANDSTOPME"),
    ("HEARSE", "WHERESTHEFUNERAL"),
    ("LOVEFIST", "CELEBRITYSTATUS"),
    ("TRASHMASTER", "TRUEGRIME"),
    ("GOLFCART", "18HOLES"),
    ("BLOWUPCARS", "ALLCARSGOBOOM"),
    ("ONLYRENDERWHEELS", "WHEELSONLYPLEASE"),
    ("STRONGGRIP", "STICKLIKEGLUE"),
    ("SUICIDE", "GOODBYECRUELWORLD"),
    ("TRAFFICLIGHTS", "DONTTRYANDSTOPME"),
    ("MADDRIVERS", "ALLDRIVERSARECRIMINALS"),
    ("PINKCARS", "PINKISTHENEWCOOL"),
    ("BLACKCARS", "SOLONGASITSBLACK"),
    ("BACKTOTHEFUTURE", ""),
    ("FLYINGFISH", "FLYINGFISH"),
    ("FAT", "WHOATEALLTHEPIES"),
    ("MUSCLE", "BUFFMEUP"),
    ("THE_GAMBLER", "THEGAMBLER", False),
    ("SKINNY", "LEANANDMEAN"),
    ("ELVISLIVES", "BLUESUEDESHOES"),
    ("VILLAGEPEOPLE", "ATTACKOFTHEVILLAGEPEOPLE"),
    ("BEACHPARTY", "LIFESABEACH"),
    ("GANGS", "ONLYHOMIESALLOWED"),
    ("GANGLAND", "BETTERSTAYINDOORS"),
    ("NINJA", "NINJATOWN"),
    ("LOVECONQUERSALL", "LOVECONQUERSALL"),
    ("ALLCARSARESHIT", "EVERYONEISPOOR"),
    ("ALLCARSAREGREAT", "EVERYONEISRICH"),
    ("FLYINGCARS", "CHITTYCHITTYBANGBANG"),
    ("CJPHONEHOME", "CJPHONEHOME"),
    ("FLYBOY", "JUMPJET"),
    ("VORTEX", "IWANTTOHOVER"),
    ("VEHICLEOFDEATH", "TOUCHMYCARYOUDIE"),
    ("NITRO", "SPEEDFREAK"),
    ("SUPERPOWERCAR", "BUBBLECARS"),
    ("MIDNIGHT", "NIGHTPROWLER"),
    ("DUSK", "DONTBRINGONTHENIGHT"),
    ("STORM", "SCOTTISHSUMMER"),
    ("SANDSTORM", "SANDINMYEARS"),
    ("PREDATOR", ""),
    ("HIGHJUMP", "KANGAROO"),
    ("BULLETPROOF", "NOONECANHURTME"),
    ("SCUBA", "MANFROMATLANTIS"),
    ("PARACHUTE", "LETSGOBASEJUMPING"),
    ("JETPACK", "ROCKETMAN"),
    ("NOTWANTED", "IDOASIPLEASE"),
    ("WANTED", "BRINGITON"),
    ("SUPERPUNCH", "STINGLIKEABEE"),
    ("NOFOOD", "IAMNEVERHUNGRY"),
    ("RIOT", "STATEOFEMERGENCY"),
    ("FUNHOUSE", "CRAZYTOWN"),
    ("ADRENALINE", "TAKEACHILLPILL"),
    ("AMMO", "FULLCLIP"),
    ("DRIVEBY", "IWANNADRIVEBY"),
    ("WASTELAND", "GHOSTTOWN"),
    ("COUNTRYSIDEINVASION", "HICKSVILLE"),
    ("RECRUITME", "WANNABEINMYGANG"),
    ("RECRUITME_AK47", "NOONECANSTOPUS"),
    ("RECRUITME_ROCKET", "ROCKETMAYHEM"),
    ("RESPECT", "WORSHIPME"),
    ("SEXAPPEAL", "HELLOLADIES"),
    ("STAMINA", "ICANGOALLNIGHT"),
    ("WEAPONSKILLS", "PROFESSIONALKILLER"),
    ("VEHICLESKILLS", "NATURALTALENT"),
    ("APACHE", "OHDUDE"),
    ("QUAD", "FOURWHEELFUN"),
    ("TANKER", "HITTHEROADJACK"),
    ("DOZER", "ITSALLBULL"),
    ("STUNTPLANE", "FLYINGTOSTUNT"),
    ("MONSTERTRUCK", "MONSTERMASH"),
    ("PIMP", ""),
    ("TAXINITRO", ""),
]


def crc_table():
    table = []
    for n in range(256):
        c = n
        for _ in range(8):
            c = (c >> 1) ^ 0xEDB88320 if c & 1 else c >> 1
        table.append(c)
    return table


TABLE = crc_table()


def get_key(text):
    """CKeyGen::GetKey: a CRC-32 that starts at 0xffffffff and isn't inverted at the end."""
    crc = 0xFFFFFFFF
    for byte in text.encode("ascii"):
        crc = TABLE[(crc ^ byte) & 0xFF] ^ (crc >> 8)
    return crc


def generate():
    slots = [entry for entry in CHEATS if len(entry) == 2]
    if len(slots) != NUM_CHEATS:
        sys.exit(f"{len(slots)} cheats in PC's table, not {NUM_CHEATS}")
    empty = [str(index) for index, (name, text) in enumerate(slots) if not text]
    out = [
        "// Generated by tools/cheat-keys.py from the cheats' texts: don't edit, run the tool again instead.",
        "//",
        "// CCheat::m_aCheatHashKeys's keys: CKeyGen::GetKey of each cheat's text reversed, as AddToCheatString hashes",
        "// the typed keys newest first. CHEAT_KEY_ and Android's eCheat name; the comment is the text and the slot. The",
        "// texts are Android's m_aCheatStrings, which PC's exe doesn't have. Slots "
        + ", ".join(empty[:-1])
        + f" and {empty[-1]} have no",
        "// text, and the table has 0 there.",
        "// Only macros, so including it adds no symbols; include it only where it's used.",
        "#pragma once",
        "",
    ]
    count = 0
    for index, (name, text) in enumerate(slots):
        if not text:
            continue
        out.append(f'#define CHEAT_KEY_{name} 0x{get_key(text[::-1]):08x}u  // "{text}", {index}')
        count += 1
    out.append("")
    return "\n".join(out), count


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="compare with the committed header and write nothing")
    args = parser.parse_args()
    text, count = generate()
    relative = os.path.relpath(HEADER, ROOT)
    if args.check:
        try:
            with open(HEADER, "r", encoding="ascii", newline="") as f:
                committed = f.read()
        except OSError:
            committed = ""
        if committed != text:
            diff = difflib.unified_diff(committed.splitlines(), text.splitlines(), relative, "generated", lineterm="")
            for number, line in enumerate(diff):
                if number == 40:
                    print("...")
                    break
                print(line)
            sys.exit(f"{relative} isn't what cheat-keys.py writes: run it again")
        print(f"{relative}: up to date, {count} cheats")
        return
    with open(HEADER, "w", encoding="ascii", newline="") as f:
        f.write(text)
    print(f"{relative}: {count} cheats")


if __name__ == "__main__":
    main()
