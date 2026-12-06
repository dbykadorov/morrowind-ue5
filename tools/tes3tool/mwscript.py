#!/usr/bin/env python3
"""MWScript: the SCPT record, the tokenizer and a parser for the statement subset of stage 5.

# What this module is

Roadmap stage 5 (ai/plans/160-roadmap-first-playable.md) gives the game an interpreter for the MWScript
subset the Seyda Neen scene needs: variables, if/else, Journal, GetJournalIndex, AddItem, RemoveItem,
AddTopic, MessageBox, ModDisposition and OnActivate. Before writing an interpreter we need to know how
big that subset really is, and the interpreter needs something to be checked against. This module is
the reader of the script records and the front end of the language: a tokenizer and a parser that build
a tree instead of bytecode.

# The OpenMW sources it follows

The language rules are carried over from OpenMW 0.48 (ADR 0002), the files of components/compiler that
are kept in vendor/OpenMW-src/:

- `scanner.cpp`, `scanner.hpp`: the tokens. The keyword list (begin end short long float if endif else
  elseif while endwhile return messagebox set to), ';' comments, ':' treated as whitespace, `[` and `]`
  as `(` and `)`, `=` `=>` `=<` all as `==`, `<>` `<<` as `<`, `><` `>>` as `>`, `<==` and `>==` as `<=`
  and `>=`, `->` as the explicit-reference arrow, `.` as member access or the start of a float, names
  made of letters digits `_ ` `` ` `` and `'`, names in double quotes, names that start with a digit
  ("workaround that allows names to begin with digits"), and the tolerant names that also take `.` and
  `-` while a name is expected.
- `lineparser.cpp`: the statements - set .. to (local, global, or the member of an explicit reference),
  messagebox with its buttons, return, the declarations, an explicit reference `id->`, and a whole
  expression standing on its own line.
- `declarationparser.cpp`: `short`, `long`, `float` and one name; a keyword or an integer is allowed as
  the name ("allow keywords to be used as local variable names. MW script compiler, you suck!").
- `controlparser.cpp`: if / elseif / else / endif and while / endwhile, nested, with the stray
  keywords of the real files reported as warnings.
- `exprparser.cpp`: the precedence, which is the order of `getPriority` - `(` 0, the comparisons 1,
  `+` and `-` 2, `*` and `/` 3, unary minus 4 - and the way arguments are read: positional, the comma
  is only whitespace, one expression per argument, and at parenthesis depth 0 that expression ends at
  `+`, `-` or a comparison operator while only `*` and `/` continue it (exprparser.cpp:540-571,
  "Thank you Morrowind for this rotten syntax :(").
- `stringparser.cpp`, `junkparser.cpp`, `discardparser.cpp`, `skipparser.cpp`: what one argument of
  each kind accepts.
- `extensions0.cpp`: every function and instruction name and its argument kinds. The table below is
  that file read out, plus the families the C++ builds in loops (the attributes, dynamics, skills and
  magic effects of the Stats namespace, the seven controls of the Control namespace).
- `parser.cpp`: the wording of the errors, which is what the failure causes of a survey are named after.

The record side is `components/esm3/loadscpt.hpp` and `loadscpt.cpp`: a script is a SCHD subrecord (the
32 byte id, then the counts of shorts, longs, floats, the size of the compiled data and the size of the
variable name table), a SCVR subrecord with the NUL separated local variable names, a SCDT subrecord
with the bytecode of the editor (ignored: "Do not use them. OpenCS currently does not precompile
scripts.") and a SCTX subrecord with the source text. An object does not hold a text of its own:
`loadnpc.cpp` and the other loaders read a SCRI subrecord that names the SCPT record of the file, and
the same SCRI names the script of one placed reference in the FRMR chain of a CELL record.

# What is not the same

The parser builds a tree, not bytecode, and it does not run the generator. It does not know the ids of
the game unless a caller hands it the id and global tables (the survey does), so a bare name it cannot
place is kept as a name node instead of being rejected; with a context it reports the same
"Unexpected name" OpenMW reports. Warnings OpenMW only logs (a stray explicit reference, an extra
token after a declaration, an invalid operator, a name read as a number) are collected too, so a
survey can tell "parses" from "parses with warnings". Two places where OpenMW makes something up and
the tree does not: a name that is neither a local, a global nor an id becomes the number 0.0 in an
expression (`Parsing a non-variable string as a number`), and a name that is a plain number - the
scanner reads it as a name when a string argument came before it - is taken as a literal by the
argument parser. A result script gets the locals of the script of its actor through `locals_`, which is
what `DialogueManager::compile` does.

Usage (from repo root): the survey of every script of the ESMs is tools/tes3tool/mwscript_survey.py.
"""
from __future__ import annotations

import json
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm_reader import iter_subrecords  # noqa: E402


# --------------------------------------------------------------------------- the record

# The subrecords of a script, of loadscpt.cpp: SCHD (id + counts), SCVR (local variable names),
# SCDT (the bytecode of the editor, ignored), SCTX (the source text).
SCRIPT_SUBRECORDS = ("SCHD", "SCVR", "SCDT", "SCTX")
# SCHD is a 32 byte id followed by five int32: numShorts, numLongs, numFloats, scriptDataSize,
# stringTableSize (ESM::Script::SCHDstruct of loadscpt.hpp).
SCHD_ID_SIZE = 32
SCHD_INTS = 5


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def parse_script(data: bytes) -> dict:
    """Parse the body of a script: a SCPT record, or the SCPT subrecord of an object or a reference.

    Returns {"id", "num_shorts", "num_longs", "num_floats", "data_size", "string_table_size",
    "locals": [names], "text": the source, "compiled_size": the size of the SCDT that is ignored}.
    The local variable names come from SCVR, the NUL separated table whose size SCHD gives; the
    counts of SCHD say how many names to expect. A script of the ESMs of Morrowind carries both the
    table and the source, and the two agree: the counts are the ones the editor compiled with.
    """
    rec = {"id": "", "num_shorts": 0, "num_longs": 0, "num_floats": 0, "data_size": 0,
           "string_table_size": 0, "locals": [], "text": "", "compiled_size": 0}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "SCHD" and len(payload) >= SCHD_ID_SIZE + 4 * SCHD_INTS:
            rec["id"] = payload[:SCHD_ID_SIZE].split(b"\x00")[0].decode("latin-1", errors="replace")
            (rec["num_shorts"], rec["num_longs"], rec["num_floats"], rec["data_size"],
             rec["string_table_size"]) = struct.unpack(
                f"<{SCHD_INTS}i", payload[SCHD_ID_SIZE:SCHD_ID_SIZE + 4 * SCHD_INTS])
        elif sub_type == "SCVR":
            # The table is NUL separated; the editor also ends a name with '\r' ("Support '\r'
            # terminated strings like vanilla. See Bug #1324").
            names = [n.decode("latin-1", errors="replace")
                     for n in payload[:rec["string_table_size"]].split(b"\x00") if n]
            rec["locals"] = [n for n in names if n.strip("\r")]
        elif sub_type == "SCDT":
            rec["compiled_size"] = len(payload)
        elif sub_type == "SCTX":
            rec["text"] = payload.split(b"\x00")[0].decode("latin-1", errors="replace")
    return rec


def object_script_names(data: bytes) -> list:
    """The names of the scripts a record uses: its SCRI subrecords.

    loadnpc.cpp, loadacti.cpp and the other loaders of vendor/OpenMW-src read a SCRI subrecord as a
    string: an object does not carry the text of its script, it names a SCPT record of the file that
    holds it. The same subrecord appears in the FRMR chain of a CELL record, for the script of one
    placed reference.
    """
    return [_string(payload) for sub_type, payload in iter_subrecords(data) if sub_type == "SCRI"]


def script_of_record(rec_type: str, data: bytes) -> list:
    """Every script a record carries itself: the one of a SCPT record, or an inline SCPT subrecord.

    The ESMs of Morrowind keep the text of every script - global or attached to an object - in a SCPT
    record, so for an object record this returns nothing and object_script_names is what answers the
    question. The inline form is kept because a SCPT subrecord inside another record is the same
    SCHD/SCVR/SCDT/SCTX group.
    """
    if rec_type == "SCPT":
        return [parse_script(data)]
    return [parse_script(payload) for sub_type, payload in iter_subrecords(data) if sub_type == "SCPT"]


# --------------------------------------------------------------------------- the keywords

# The keywords of scanner.cpp: sKeywords[], in the order of the enum of scanner.hpp.
CORE_KEYWORDS = (
    "begin", "end", "short", "long", "float", "if", "endif", "else", "elseif", "while", "endwhile",
    "return", "messagebox", "set", "to",
)

# Every function and instruction of extensions0.cpp: lower-cased name -> (kind, return type,
# argument kinds). kind is "f" for a function (registerFunction, usable in an expression) or "i" for
# an instruction (registerInstruction, a statement). The argument kinds are the string OpenMW hands to
# ExprParser::parseArguments: 'l' long and 'f' float are expressions, 'S' a string, 'c' a case
# sensitive id, 'x' an optional string, 'X' an optional expression, 'z' a discarded token, 'j' junk,
# and '/' starts the arguments that may be left out. The last field marks the keywords of the
# Console and User namespaces, which OpenMW registers only for the console.
EXTENSIONS: dict[str, tuple[str, str, str, bool]] = {
# 504 keywords, read out of vendor/OpenMW-src/extensions0.cpp: every registerFunction and
# registerInstruction call, plus the families the C++ builds in loops (the attributes, dynamics,
# skills and magic effects of Stats, the seven controls of Control). The tuple is (kind, return
# type, argument kinds, console only): kind f is a function that an expression can use, i an
# instruction that is a statement of its own.
    "activate": ("i", "", "x", False),
    "additem": ("i", "", "clX", False),
    "addsoulgem": ("i", "", "ccX", False),
    "addspell": ("i", "", "cz", False),
    "addtolevcreature": ("i", "", "ccl", False),
    "addtolevitem": ("i", "", "ccl", False),
    "addtopic": ("i", "", "S", False),
    "aiactivate": ("i", "", "c/l", False),
    "aiescort": ("i", "", "cffff/l", False),
    "aiescortcell": ("i", "", "ccffff/l", False),
    "aifollow": ("i", "", "cffff/llllllll", False),
    "aifollowcell": ("i", "", "ccffff/l", False),
    "aitravel": ("i", "", "fff/lx", False),
    "aiwander": ("i", "", "fff/llllllllll", False),
    "bc": ("i", "", "/S", False),
    "becomewerewolf": ("i", "", "", False),
    "betacomment": ("i", "", "/S", False),
    "cast": ("i", "", "SS", False),
    "cellchanged": ("f", "l", "", False),
    "centeroncell": ("i", "", "S", False),
    "centeronexterior": ("i", "", "ll", False),
    "changeweather": ("i", "", "Sl", False),
    "choice": ("i", "", "j/SlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSl", False),
    "clearforcejump": ("i", "", "", False),
    "clearforcemovejump": ("i", "", "", False),
    "clearforcerun": ("i", "", "", False),
    "clearforcesneak": ("i", "", "", False),
    "clearinfoactor": ("i", "", "", False),
    "coc": ("i", "", "S", False),
    "coe": ("i", "", "ll", False),
    "disable": ("i", "", "x", False),
    "disablelevitation": ("i", "", "", False),
    "disableplayercontrols": ("i", "", "", False),
    "disableplayerfighting": ("i", "", "", False),
    "disableplayerjumping": ("i", "", "", False),
    "disableplayerlooking": ("i", "", "", False),
    "disableplayermagic": ("i", "", "", False),
    "disableplayerviewswitch": ("i", "", "", False),
    "disableteleporting": ("i", "", "", False),
    "disablevanitymode": ("i", "", "", False),
    "dontsaveobject": ("i", "", "", False),
    "drop": ("i", "", "cl", False),
    "dropsoulgem": ("i", "", "c", False),
    "enable": ("i", "", "x", False),
    "enablebirthmenu": ("i", "", "", False),
    "enableclassmenu": ("i", "", "", False),
    "enableinventorymenu": ("i", "", "", False),
    "enablelevelupmenu": ("i", "", "", False),
    "enablelevitation": ("i", "", "", False),
    "enablemagicmenu": ("i", "", "", False),
    "enablemapmenu": ("i", "", "", False),
    "enablenamemenu": ("i", "", "", False),
    "enableplayercontrols": ("i", "", "", False),
    "enableplayerfighting": ("i", "", "", False),
    "enableplayerjumping": ("i", "", "", False),
    "enableplayerlooking": ("i", "", "", False),
    "enableplayermagic": ("i", "", "", False),
    "enableplayerviewswitch": ("i", "", "", False),
    "enableracemenu": ("i", "", "", False),
    "enablerest": ("i", "", "", False),
    "enablestatreviewmenu": ("i", "", "", False),
    "enablestatsmenu": ("i", "", "", False),
    "enableteleporting": ("i", "", "", False),
    "enablevanitymode": ("i", "", "", False),
    "equip": ("i", "", "cX", False),
    "explodespell": ("i", "", "S", False),
    "face": ("i", "", "ffX", False),
    "fadein": ("i", "", "f", False),
    "fadeout": ("i", "", "f", False),
    "fadeto": ("i", "", "ff", False),
    "fall": ("i", "", "", False),
    "fillmap": ("i", "", "", False),
    "fixme": ("i", "", "", False),
    "forcegreeting": ("i", "", "z", False),
    "forcejump": ("i", "", "", False),
    "forcemovejump": ("i", "", "", False),
    "forcerun": ("i", "", "", False),
    "forcesneak": ("i", "", "", False),
    "getacrobatics": ("f", "f", "", False),
    "getagility": ("f", "f", "", False),
    "getaipackagedone": ("f", "l", "", False),
    "getalarm": ("f", "l", "", False),
    "getalchemy": ("f", "f", "", False),
    "getalteration": ("f", "f", "", False),
    "getangle": ("f", "f", "c", False),
    "getarmorbonus": ("f", "l", "", False),
    "getarmorer": ("f", "f", "", False),
    "getarmortype": ("f", "l", "l", False),
    "getathletics": ("f", "f", "", False),
    "getattackbonus": ("f", "l", "", False),
    "getattacked": ("f", "l", "", False),
    "getaxe": ("f", "f", "", False),
    "getblightdisease": ("f", "l", "", False),
    "getblindness": ("f", "l", "", False),
    "getblock": ("f", "f", "", False),
    "getbluntweapon": ("f", "f", "", False),
    "getbuttonpressed": ("f", "l", "", False),
    "getcastpenalty": ("f", "l", "", False),
    "getchameleon": ("f", "l", "", False),
    "getcollidingactor": ("f", "l", "", False),
    "getcollidingpc": ("f", "l", "", False),
    "getcommondisease": ("f", "l", "", False),
    "getconjuration": ("f", "f", "", False),
    "getcurrentaipackage": ("f", "l", "", False),
    "getcurrenttime": ("f", "f", "", False),
    "getcurrentweather": ("f", "l", "", False),
    "getdeadcount": ("f", "l", "c", False),
    "getdefendbonus": ("f", "l", "", False),
    "getdestruction": ("f", "f", "", False),
    "getdetected": ("f", "l", "c", False),
    "getdisabled": ("f", "l", "x", False),
    "getdisposition": ("f", "l", "", False),
    "getdistance": ("f", "f", "c", False),
    "geteffect": ("f", "l", "S", False),
    "getenchant": ("f", "f", "", False),
    "getendurance": ("f", "f", "", False),
    "getfactionreaction": ("f", "l", "ccX", False),
    "getfatigue": ("f", "f", "x", False),
    "getfatiguegetratio": ("f", "f", "", False),
    "getfight": ("f", "l", "", False),
    "getflee": ("f", "l", "", False),
    "getflying": ("f", "l", "", False),
    "getforcejump": ("f", "l", "", False),
    "getforcemovejump": ("f", "l", "", False),
    "getforcerun": ("f", "l", "", False),
    "getforcesneak": ("f", "l", "", False),
    "gethandtohand": ("f", "f", "", False),
    "gethealth": ("f", "f", "x", False),
    "gethealthgetratio": ("f", "f", "", False),
    "getheavyarmor": ("f", "f", "", False),
    "gethello": ("f", "l", "", False),
    "getillusion": ("f", "f", "", False),
    "getintelligence": ("f", "f", "", False),
    "getinterior": ("f", "l", "", False),
    "getinvisible": ("f", "l", "", False),
    "getitemcount": ("f", "l", "cX", False),
    "getjournalindex": ("f", "l", "c", False),
    "getlevel": ("f", "l", "", False),
    "getlightarmor": ("f", "f", "", False),
    "getlineofsight": ("f", "l", "c", False),
    "getlocked": ("f", "l", "", False),
    "getlongblade": ("f", "f", "", False),
    "getlos": ("f", "l", "c", False),
    "getluck": ("f", "f", "", False),
    "getmagicka": ("f", "f", "x", False),
    "getmagickagetratio": ("f", "f", "", False),
    "getmarksman": ("f", "f", "", False),
    "getmasserphase": ("f", "l", "", False),
    "getmediumarmor": ("f", "f", "", False),
    "getmercantile": ("f", "f", "", False),
    "getmysticism": ("f", "f", "", False),
    "getparalysis": ("f", "l", "", False),
    "getpccell": ("f", "l", "c", False),
    "getpccrimelevel": ("f", "f", "", False),
    "getpcfacrep": ("f", "l", "/c", False),
    "getpcinjail": ("f", "l", "", False),
    "getpcjumping": ("f", "l", "", False),
    "getpcrank": ("f", "l", "/S", False),
    "getpcrunning": ("f", "l", "", False),
    "getpcsleep": ("f", "l", "", False),
    "getpcsneaking": ("f", "l", "", False),
    "getpctraveling": ("f", "l", "", False),
    "getpersonality": ("f", "f", "", False),
    "getplayercontrolsdisabled": ("f", "l", "", False),
    "getplayerfightingdisabled": ("f", "l", "", False),
    "getplayerjumpingdisabled": ("f", "l", "", False),
    "getplayerlookingdisabled": ("f", "l", "", False),
    "getplayermagicdisabled": ("f", "l", "", False),
    "getplayerviewswitchdisabled": ("f", "l", "", False),
    "getpos": ("f", "f", "c", False),
    "getrace": ("f", "l", "c", False),
    "getreputation": ("f", "l", "", False),
    "getresistblight": ("f", "l", "", False),
    "getresistcorprus": ("f", "l", "", False),
    "getresistdisease": ("f", "l", "", False),
    "getresistfire": ("f", "l", "", False),
    "getresistfrost": ("f", "l", "", False),
    "getresistmagicka": ("f", "l", "", False),
    "getresistnormalweapons": ("f", "l", "", False),
    "getresistparalysis": ("f", "l", "", False),
    "getresistpoison": ("f", "l", "", False),
    "getresistshock": ("f", "l", "", False),
    "getrestoration": ("f", "f", "", False),
    "getscale": ("f", "f", "", False),
    "getsecondspassed": ("f", "f", "", False),
    "getsecundaphase": ("f", "l", "", False),
    "getsecurity": ("f", "f", "", False),
    "getshortblade": ("f", "f", "", False),
    "getsilence": ("f", "l", "", False),
    "getsneak": ("f", "f", "", False),
    "getsoundplaying": ("f", "l", "c", False),
    "getspear": ("f", "f", "", False),
    "getspeechcraft": ("f", "f", "", False),
    "getspeed": ("f", "f", "", False),
    "getspell": ("f", "l", "c", False),
    "getspelleffects": ("f", "l", "c", False),
    "getspellreadied": ("f", "l", "", False),
    "getsquareroot": ("f", "f", "f", False),
    "getstandingactor": ("f", "l", "", False),
    "getstandingpc": ("f", "l", "", False),
    "getstartingangle": ("f", "f", "c", False),
    "getstartingpos": ("f", "f", "c", False),
    "getstat": ("f", "l", "c", False),
    "getstrength": ("f", "f", "", False),
    "getsuperjump": ("f", "l", "", False),
    "getswimspeed": ("f", "l", "", False),
    "gettarget": ("f", "l", "c", False),
    "getunarmored": ("f", "f", "", False),
    "getvanitymodedisabled": ("f", "l", "", False),
    "getwaterbreathing": ("f", "l", "", False),
    "getwaterlevel": ("f", "f", "", False),
    "getwaterwalking": ("f", "l", "", False),
    "getweapondrawn": ("f", "l", "", False),
    "getweapontype": ("f", "l", "", False),
    "getwerewolfkills": ("f", "l", "", False),
    "getwillpower": ("f", "f", "", False),
    "getwindspeed": ("f", "f", "", False),
    "goodbye": ("i", "", "", False),
    "gotojail": ("i", "", "", False),
    "hasitemequipped": ("f", "l", "c", False),
    "hassoulgem": ("f", "l", "c", False),
    "help": ("i", "", "", False),
    "hitattemptonme": ("f", "l", "S", False),
    "hitonme": ("f", "l", "S", False),
    "hurtcollidingactor": ("i", "", "f", False),
    "hurtstandingactor": ("i", "", "f", False),
    "iswerewolf": ("f", "l", "", False),
    "journal": ("i", "", "cl", False),
    "lock": ("i", "", "/l", False),
    "loopgroup": ("i", "", "cl/l", False),
    "lowerrank": ("i", "", "x", False),
    "menumode": ("f", "l", "", False),
    "menutest": ("i", "", "/l", False),
    "modacrobatics": ("i", "", "f", False),
    "modagility": ("i", "", "f", False),
    "modalarm": ("i", "", "l", False),
    "modalchemy": ("i", "", "f", False),
    "modalteration": ("i", "", "f", False),
    "modarmorbonus": ("i", "", "l", False),
    "modarmorer": ("i", "", "f", False),
    "modathletics": ("i", "", "f", False),
    "modattackbonus": ("i", "", "l", False),
    "modaxe": ("i", "", "f", False),
    "modblindness": ("i", "", "l", False),
    "modblock": ("i", "", "f", False),
    "modbluntweapon": ("i", "", "f", False),
    "modcastpenalty": ("i", "", "l", False),
    "modchameleon": ("i", "", "l", False),
    "modconjuration": ("i", "", "f", False),
    "modcurrentfatigue": ("i", "", "f", False),
    "modcurrenthealth": ("i", "", "f", False),
    "modcurrentmagicka": ("i", "", "f", False),
    "moddefendbonus": ("i", "", "l", False),
    "moddestruction": ("i", "", "f", False),
    "moddisposition": ("i", "", "l", False),
    "modenchant": ("i", "", "f", False),
    "modendurance": ("i", "", "f", False),
    "modfactionreaction": ("i", "", "ccl", False),
    "modfatigue": ("i", "", "f", False),
    "modfight": ("i", "", "l", False),
    "modflee": ("i", "", "l", False),
    "modflying": ("i", "", "l", False),
    "modhandtohand": ("i", "", "f", False),
    "modhealth": ("i", "", "f", False),
    "modheavyarmor": ("i", "", "f", False),
    "modhello": ("i", "", "l", False),
    "modillusion": ("i", "", "f", False),
    "modintelligence": ("i", "", "f", False),
    "modinvisible": ("i", "", "l", False),
    "modlightarmor": ("i", "", "f", False),
    "modlongblade": ("i", "", "f", False),
    "modluck": ("i", "", "f", False),
    "modmagicka": ("i", "", "f", False),
    "modmarksman": ("i", "", "f", False),
    "modmediumarmor": ("i", "", "f", False),
    "modmercantile": ("i", "", "f", False),
    "modmysticism": ("i", "", "f", False),
    "modparalysis": ("i", "", "l", False),
    "modpccrimelevel": ("i", "", "f", False),
    "modpcfacrep": ("i", "", "l/c", False),
    "modpersonality": ("i", "", "f", False),
    "modregion": ("i", "", "S/llllllllllX", False),
    "modreputation": ("i", "", "l", False),
    "modresistblight": ("i", "", "l", False),
    "modresistcorprus": ("i", "", "l", False),
    "modresistdisease": ("i", "", "l", False),
    "modresistfire": ("i", "", "l", False),
    "modresistfrost": ("i", "", "l", False),
    "modresistmagicka": ("i", "", "l", False),
    "modresistnormalweapons": ("i", "", "l", False),
    "modresistparalysis": ("i", "", "l", False),
    "modresistpoison": ("i", "", "l", False),
    "modresistshock": ("i", "", "l", False),
    "modrestoration": ("i", "", "f", False),
    "modscale": ("i", "", "f", False),
    "modsecurity": ("i", "", "f", False),
    "modshortblade": ("i", "", "f", False),
    "modsilence": ("i", "", "l", False),
    "modsneak": ("i", "", "f", False),
    "modspear": ("i", "", "f", False),
    "modspeechcraft": ("i", "", "f", False),
    "modspeed": ("i", "", "f", False),
    "modstrength": ("i", "", "f", False),
    "modsuperjump": ("i", "", "l", False),
    "modswimspeed": ("i", "", "l", False),
    "modunarmored": ("i", "", "f", False),
    "modwaterbreathing": ("i", "", "l", False),
    "modwaterlevel": ("i", "", "f", False),
    "modwaterwalking": ("i", "", "l", False),
    "modwillpower": ("i", "", "f", False),
    "move": ("i", "", "cf", False),
    "moveworld": ("i", "", "cf", False),
    "onactivate": ("f", "l", "", False),
    "ondeath": ("f", "l", "", False),
    "onknockout": ("f", "l", "", False),
    "onmurder": ("f", "l", "", False),
    "ori": ("i", "", "/S", False),
    "payfine": ("i", "", "", False),
    "payfinethief": ("i", "", "", False),
    "pcclearexpelled": ("i", "", "/S", False),
    "pcexpell": ("i", "", "/S", False),
    "pcexpelled": ("f", "l", "/S", False),
    "pcforce1stperson": ("i", "", "", False),
    "pcforce3rdperson": ("i", "", "", False),
    "pcget3rdperson": ("f", "l", "", False),
    "pcjoinfaction": ("i", "", "/S", False),
    "pclowerrank": ("i", "", "/S", False),
    "pcraiserank": ("i", "", "/S", False),
    "placeatme": ("i", "", "clflX", False),
    "placeatpc": ("i", "", "clflX", False),
    "placeitem": ("i", "", "cffffX", False),
    "placeitemcell": ("i", "", "ccffffX", False),
    "playbink": ("i", "", "Sl", False),
    "playgroup": ("i", "", "c/l", False),
    "playloopsound3d": ("i", "", "cXX", False),
    "playloopsound3dvp": ("i", "", "cff", False),
    "playsound": ("i", "", "cXX", False),
    "playsound3d": ("i", "", "cXX", False),
    "playsound3dvp": ("i", "", "cff", False),
    "playsoundvp": ("i", "", "cff", False),
    "position": ("i", "", "ffffz", False),
    "positioncell": ("i", "", "ffffczz", False),
    "ra": ("i", "", "", False),
    "raiserank": ("i", "", "x", False),
    "random": ("f", "f", "l", False),
    "reloadlua": ("i", "", "", False),
    "removeeffects": ("i", "", "l", False),
    "removefromlevcreature": ("i", "", "ccl", False),
    "removefromlevitem": ("i", "", "ccl", False),
    "removeitem": ("i", "", "clX", False),
    "removesoulgem": ("i", "", "c/l", False),
    "removespell": ("i", "", "cz", False),
    "removespelleffects": ("i", "", "c", False),
    "repairedonme": ("f", "l", "S", False),
    "resetactors": ("i", "", "", False),
    "resurrect": ("i", "", "", False),
    "rotate": ("i", "", "cf", False),
    "rotateworld": ("i", "", "cf", False),
    "samefaction": ("f", "l", "", False),
    "say": ("i", "", "SS", False),
    "saydone": ("f", "l", "", False),
    "scriptrunning": ("f", "l", "c", False),
    "setacrobatics": ("i", "", "f", False),
    "setagility": ("i", "", "f", False),
    "setalarm": ("i", "", "l", False),
    "setalchemy": ("i", "", "f", False),
    "setalteration": ("i", "", "f", False),
    "setangle": ("i", "", "cf", False),
    "setarmorbonus": ("i", "", "l", False),
    "setarmorer": ("i", "", "f", False),
    "setathletics": ("i", "", "f", False),
    "setatstart": ("i", "", "", False),
    "setattackbonus": ("i", "", "l", False),
    "setaxe": ("i", "", "f", False),
    "setblindness": ("i", "", "l", False),
    "setblock": ("i", "", "f", False),
    "setbluntweapon": ("i", "", "f", False),
    "setcastpenalty": ("i", "", "l", False),
    "setchameleon": ("i", "", "l", False),
    "setconjuration": ("i", "", "f", False),
    "setdefendbonus": ("i", "", "l", False),
    "setdelete": ("i", "", "l", False),
    "setdestruction": ("i", "", "f", False),
    "setdisposition": ("i", "", "l", False),
    "setenchant": ("i", "", "f", False),
    "setendurance": ("i", "", "f", False),
    "setfactionreaction": ("i", "", "ccl", False),
    "setfatigue": ("i", "", "f", False),
    "setfight": ("i", "", "l", False),
    "setflee": ("i", "", "l", False),
    "setflying": ("i", "", "l", False),
    "sethandtohand": ("i", "", "f", False),
    "sethealth": ("i", "", "f", False),
    "setheavyarmor": ("i", "", "f", False),
    "sethello": ("i", "", "l", False),
    "setillusion": ("i", "", "f", False),
    "setintelligence": ("i", "", "f", False),
    "setinvisible": ("i", "", "l", False),
    "setjournalindex": ("i", "", "cl", False),
    "setlevel": ("i", "", "l", False),
    "setlightarmor": ("i", "", "f", False),
    "setlongblade": ("i", "", "f", False),
    "setluck": ("i", "", "f", False),
    "setmagicka": ("i", "", "f", False),
    "setmarksman": ("i", "", "f", False),
    "setmediumarmor": ("i", "", "f", False),
    "setmercantile": ("i", "", "f", False),
    "setmysticism": ("i", "", "f", False),
    "setnavmeshnumber": ("i", "", "l", False),
    "setparalysis": ("i", "", "l", False),
    "setpccrimelevel": ("i", "", "f", False),
    "setpcfacrep": ("i", "", "l/c", False),
    "setpersonality": ("i", "", "f", False),
    "setpos": ("i", "", "cf", False),
    "setreputation": ("i", "", "l", False),
    "setresistblight": ("i", "", "l", False),
    "setresistcorprus": ("i", "", "l", False),
    "setresistdisease": ("i", "", "l", False),
    "setresistfire": ("i", "", "l", False),
    "setresistfrost": ("i", "", "l", False),
    "setresistmagicka": ("i", "", "l", False),
    "setresistnormalweapons": ("i", "", "l", False),
    "setresistparalysis": ("i", "", "l", False),
    "setresistpoison": ("i", "", "l", False),
    "setresistshock": ("i", "", "l", False),
    "setrestoration": ("i", "", "f", False),
    "setscale": ("i", "", "f", False),
    "setsecurity": ("i", "", "f", False),
    "setshortblade": ("i", "", "f", False),
    "setsilence": ("i", "", "l", False),
    "setsneak": ("i", "", "f", False),
    "setspear": ("i", "", "f", False),
    "setspeechcraft": ("i", "", "f", False),
    "setspeed": ("i", "", "f", False),
    "setstrength": ("i", "", "f", False),
    "setsuperjump": ("i", "", "l", False),
    "setswimspeed": ("i", "", "l", False),
    "setunarmored": ("i", "", "f", False),
    "setwaterbreathing": ("i", "", "l", False),
    "setwaterlevel": ("i", "", "f", False),
    "setwaterwalking": ("i", "", "l", False),
    "setwerewolfacrobatics": ("i", "", "", False),
    "setwillpower": ("i", "", "f", False),
    "show": ("i", "", "c", False),
    "showmap": ("i", "", "Sxxxx", False),
    "showrestmenu": ("i", "", "", False),
    "showscenegraph": ("i", "", "/l", False),
    "showvars": ("i", "", "", False),
    "skipanim": ("i", "", "", False),
    "ssg": ("i", "", "/l", False),
    "startcombat": ("i", "", "c", False),
    "startscript": ("i", "", "c", False),
    "stopcombat": ("i", "", "x", False),
    "stopscript": ("i", "", "c", False),
    "stopsound": ("i", "", "cXX", False),
    "streammusic": ("i", "", "S", False),
    "sv": ("i", "", "", False),
    "tai": ("i", "", "", False),
    "tap": ("i", "", "", False),
    "tb": ("i", "", "", False),
    "tcb": ("i", "", "", False),
    "tcg": ("i", "", "", False),
    "tcl": ("i", "", "", False),
    "testcells": ("i", "", "", False),
    "testinteriorcells": ("i", "", "", False),
    "tfh": ("i", "", "", False),
    "tfow": ("i", "", "", False),
    "tgm": ("i", "", "", False),
    "tm": ("i", "", "", False),
    "toggleactorspaths": ("i", "", "", False),
    "toggleai": ("i", "", "", False),
    "toggleborders": ("i", "", "", False),
    "togglecollision": ("i", "", "", False),
    "togglecollisionboxes": ("i", "", "", False),
    "togglecollisiongrid": ("i", "", "", False),
    "togglefogofwar": ("i", "", "", False),
    "togglefullhelp": ("i", "", "", False),
    "togglegodmode": ("i", "", "", False),
    "togglemenus": ("i", "", "", False),
    "togglenavmesh": ("i", "", "", False),
    "togglepathgrid": ("i", "", "", False),
    "togglerecastmesh": ("i", "", "", False),
    "togglescripts": ("i", "", "", False),
    "togglesky": ("i", "", "", False),
    "togglevanitymode": ("i", "", "", False),
    "togglewater": ("i", "", "", False),
    "togglewireframe": ("i", "", "", False),
    "toggleworld": ("i", "", "", False),
    "tpg": ("i", "", "", False),
    "ts": ("i", "", "", False),
    "turnmoonred": ("i", "", "", False),
    "turnmoonwhite": ("i", "", "", False),
    "tvm": ("i", "", "", False),
    "tw": ("i", "", "", False),
    "twa": ("i", "", "", False),
    "twf": ("i", "", "", False),
    "undowerewolf": ("i", "", "", False),
    "unlock": ("i", "", "", False),
    "user1": ("i", "", "", True),
    "user2": ("i", "", "", True),
    "user3": ("i", "", "", True),
    "user4": ("i", "", "", True),
    "wakeuppc": ("i", "", "", False),
    "xbox": ("f", "l", "", False),
}


# --------------------------------------------------------------------------- the tokenizer

# The specials of scanner.hpp: S_newline, S_open, S_close, S_member, S_ref, S_cmpEQ, S_cmpNE,
# S_cmpLT, S_cmpLE, S_cmpGT, S_cmpGE, S_minus, S_plus, S_mult, S_div.
SPECIALS = ("newline", "open", "close", "member", "ref", "cmp_eq", "cmp_ne", "cmp_lt", "cmp_le",
            "cmp_gt", "cmp_ge", "minus", "plus", "mult", "div")


@dataclass
class Token:
    """One token: kind ("newline", "int", "float", "name", "keyword", "special"), value, place."""
    kind: str
    value: object
    line: int
    col: int
    literal: str = ""

    def is_newline(self) -> bool:
        return self.kind == "newline"

    def is_special(self, name: str) -> bool:
        return self.kind == "special" and self.value == name

    def is_keyword(self, name: str) -> bool:
        return self.kind == "keyword" and self.value == name


class ScanError(Exception):
    """A token the scanner of scanner.cpp would stop on: "Syntax error" or an incomplete string."""

    def __init__(self, cause: str, line: int, text: str):
        super().__init__(f"{cause} at line {line}")
        self.cause = cause
        self.line = line
        self.text = text


def _is_alpha(ch: str) -> bool:
    """MultiChar::isAlpha: the letters of the file, which is not UTF-8 but a single byte code page."""
    return ch.isalpha() or ord(ch) >= 0x80


def _is_string_char(ch: str) -> bool:
    """Scanner::isStringCharacter: letters, digits, '_', '`' and '\''."""
    return _is_alpha(ch) or ch.isdigit() or ch in "_`\'"


def _is_minus_sign(ch: str) -> bool:
    """MultiChar::isMinusSign: '-' and the 0x96 of the Windows code page."""
    return ch == "-" or ch == "\x96"


def _number(text: str):
    """A name that is really a number: ("int", v) or ("float", v), or None."""
    if not text or not all(c.isdigit() or c in ".-+" for c in text):
        return None
    try:
        return "int", int(text)
    except ValueError:
        pass
    try:
        return "float", float(text)
    except ValueError:
        return None


class Scanner:
    """Read one MWScript token at a time with one token of parser pushback.

    `enable_expect_name` and `enable_ignore_newlines` are the two modes the parser switches on: while
    a name is expected a token may start with a digit and a '.' or a '-' starts a tolerant name, and
    after the messagebox keyword a quoted string may run over a newline ("Russian localization and
    some mods use a quirk ... to implement multiline messageboxes").
    """

    def __init__(self, text: str):
        self.text = text.replace("\r\n", "\n").replace("\r", "\n")
        self.pos = 0
        self.line = 1
        self.col = 0
        self.putback: Optional[Token] = None
        self.expect_name = False
        self.tolerant_names = False
        self.ignore_newline = False
        self.strict_keywords = False
        self.warnings: list[dict] = []

    # -- characters

    def _get(self) -> str:
        if self.pos >= len(self.text):
            return ""
        ch = self.text[self.pos]
        self.pos += 1
        if ch == "\n":
            self.line += 1
            self.col = 0
        else:
            self.col += 1
        return ch

    def _putback(self) -> None:
        if self.pos:
            self.pos -= 1
            ch = self.text[self.pos]
            if ch == "\n":
                self.line -= 1
                self.col = 0
            else:
                self.col = max(0, self.col - 1)

    def _peek(self) -> str:
        """Look at the next character without consuming it; '' at EOF."""
        return self.text[self.pos] if self.pos < len(self.text) else ''

    def _warn(self, cause: str, text: str = "") -> None:
        self.warnings.append({"line": self.line, "cause": cause, "text": text})

    # -- tokens

    def enable_expect_name(self) -> None:
        self.expect_name = True

    def end_argument(self) -> None:
        """The tail of `Scanner::scan` (scanner.cpp:590-594): `while (scanToken (parser)); mExpectName = false;`.

        Every argument of an instruction is read by one `scan` call (`exprparser.cpp:642` for a 'c', `:702`
        for an expression), so the expect-name mode of a 'c' argument does **not** outlive it: the `0.4` and
        the `1.0` of `PlayLoopSound3DVP "Boat Creak" 0.4, 1.0` ("cff", extensions0.cpp:376) reach
        `scanInt`/`scanFloat` (scanner.cpp:131-139 and 172-174) and are the volume and the pitch."""
        self.expect_name = False

    def enable_ignore_newlines(self) -> None:
        self.ignore_newline = True

    def next(self) -> Optional[Token]:
        """The next token, or None at the end of the text."""
        if self.putback is not None:
            return self._take_putback()
        while True:
            ch = self._get()
            if ch == "":
                return None
            if ch == ";":
                self._comment()
                continue
            if ch in " \t:,":  # ':' is whitespace, "treat : as a whitespace :("
                # and so is ',': MultiChar::isWhitespace of scanner.hpp takes ' ', '\t' and ','
                continue
            if ch == "\n":
                # the newline goes through scanSpecial in scanner.cpp, which clears mExpectName
                self.expect_name = False
                return self._token("newline", "newline")
            if _is_alpha(ch) or ch == "_" or ch == '"':
                return self._scan_name(ch)
            if ch.isdigit():
                return self._scan_name(ch) if self.expect_name else self._scan_number(ch)
            tok = self._scan_special(ch)
            if tok is not None:
                return tok

    def unget(self, tok: Token) -> None:
        """Put the last token back: OpenMW's scanner puts back exactly one token."""
        assert self.putback is None
        self.putback = tok

    def _take_putback(self) -> Token:
        tok, self.putback = self.putback, None
        return tok

    def _token(self, kind: str, value: object, literal: str = "") -> Token:
        return Token(kind, value, self.line, self.col, literal or str(value))

    def _comment(self) -> None:
        """A ';' comment up to the newline, which is put back: the newline still ends the line."""
        while True:
            ch = self._get()
            if ch == "":
                return
            if ch == "\n":
                self._putback()
                return

    # -- names and numbers

    def _scan_name(self, ch: str, start: str = "", tolerant: bool = False) -> Token:
        if not ch:
            return self._name_token(start)
        allow_extra = tolerant or self.tolerant_names
        name = start + ch
        if ch == '"':
            return self._scan_quoted_name(name)
        while True:
            c = self._peek()
            if not c:
                break  # EOF terminates even in tolerant mode
            if _is_string_char(c) or (allow_extra and (c == "." or _is_minus_sign(c))):
                name += self._get()
            else:
                break  # leave the offending character for the next token
        return self._name_token(name)

    def _scan_quoted_name(self, lexeme: str) -> Token:
        """Read the body of a quoted name; lexeme already holds start + quote."""
        body = []
        while True:
            c = self._peek()
            if c == '"':
                self._get()
                body.append(c)
                return self._name_token(lexeme + "".join(body))
            if c == "\n":
                self._get()  # the newline is consumed in either case
                if not self.ignore_newline:
                    raise ScanError("incomplete_string", self.line, lexeme)
                self._warn("string_contains_newline")
                body.append(c)
                continue
            if not c:
                raise ScanError("incomplete_string", self.line, lexeme)
            body.append(self._get())

    def _name_token(self, lexeme: str) -> Token:
        """Classify a (possibly quoted) name lexeme; the single classification
        path for both plain and quoted names."""
        quoted = len(lexeme) >= 2 and lexeme[0] == '"' and lexeme[-1] == '"'
        if quoted and self.strict_keywords:
            return self._token("name", lexeme[1:-1], lexeme)
        inner = lexeme[1:-1] if quoted else lexeme
        lowered = inner.lower()
        if lowered in CORE_KEYWORDS:
            self.ignore_newline = lowered == "messagebox"
            return self._token("keyword", lowered, inner)
        if lowered in EXTENSIONS:
            return self._token("keyword", lowered, inner)
        return self._token("name", inner, inner)

    def _scan_number(self, ch: str) -> Token:
        """An int, a float, or - when letters follow - a name that starts with digits."""
        value = ch
        while True:
            c = self._get()
            if c == "":
                break
            if c.isdigit():
                value += c
            elif not _is_minus_sign(c) and _is_string_char(c):
                # "workaround that allows names to begin with digits"
                return self._scan_name(c, start=value)
            elif c == ".":
                return self._scan_float(value)
            else:
                self._putback()
                break
        return self._token("int", int(value))

    def _scan_float(self, int_part: str) -> Token:
        value = int_part + "."
        while True:
            c = self._get()
            if c == "":
                break
            if c.isdigit():
                value += c
            elif _is_alpha(c) or c == "_":
                raise ScanError("syntax_error", self.line, value + c)
            else:
                self._putback()
                break
        if value == ".":
            raise ScanError("syntax_error", self.line, value)
        return self._token("float", float(value))

    # -- specials

    _FIXED_OPERATORS = {
        '(': 'open',
        '[': 'open',
        ')': 'close',
        ']': 'close',
        '+': 'plus',
        '*': 'mult',
        '/': 'div',
    }

    def _scan_special(self, ch: str) -> Token:
        expect_name = self.expect_name
        self.expect_name = False
        if ch == '\n':
            return self._token('newline', 'newline', '<newline>')
        if ch in self._FIXED_OPERATORS:
            return self._token('special', self._FIXED_OPERATORS[ch], ch)
        if ch == '.':
            if self._peek().isdigit():
                return self._scan_float('')
            return self._tolerant_or(expect_name, ch, 'member')
        if _is_minus_sign(ch):
            if self._peek() == '>':
                self._get()
                return self._token('special', 'ref', '->')
            return self._tolerant_or(expect_name, ch, 'minus')
        if ch == '=':
            return self._scan_eq()
        if ch == '!':
            return self._scan_ne()
        if ch == '<' or ch == '>':
            return self._scan_compare(ch)
        raise ScanError('syntax_error', self.line, ch)

    def _scan_eq(self) -> Token:
        ch = '='
        nxt = self._peek()
        if not nxt:
            raise ScanError('syntax_error', self.line, ch)
        if nxt == '=':
            self._get()
            return self._token('special', 'cmp_eq', '==')
        if nxt == ' ':
            self._get()
            if self._peek() == '':
                return self._token('special', 'cmp_eq', '=')
            return self._token('special', 'cmp_eq', '= ')
        if nxt == '<' or nxt == '>':
            self._get()
            pair = ch + nxt
            self._warn('invalid_operator', pair)
            return self._token('special', 'cmp_eq', pair)
        return self._token('special', 'cmp_eq', '=')

    def _scan_ne(self) -> Token:
        ch = '!'
        nxt = self._peek()
        if nxt == ' ':
            self._get()
            nxt = self._peek()
        if nxt != '=':
            raise ScanError('syntax_error', self.line, ch)
        self._get()
        return self._token('special', 'cmp_ne', '!=')

    def _scan_compare(self, ch: str) -> Token:
        if ch == '<':
            lt_value, le_value = 'cmp_lt', 'cmp_le'
        else:
            lt_value, le_value = 'cmp_gt', 'cmp_ge'
        nxt = self._peek()
        if nxt == '=':
            self._get()
            if self._peek() == '=':
                self._get()
            le_ge = ch + '='
            return self._token('special', le_value, le_ge)
        if nxt == ' ':
            self._get()
            return self._token('special', lt_value, ch + ' ')
        if nxt == '<' or nxt == '>':
            self._get()
            pair = ch + nxt
            self._warn('invalid_operator', pair)
            return self._token('special', lt_value, pair)
        return self._token('special', lt_value, ch)

    def _tolerant_or(self, expect_name: bool, ch: str, value: str) -> Token:
        if expect_name:
            return self._scan_name(ch, tolerant=True)
        return self._token('special', value, ch)

# --------------------------------------------------------------------------- the tree


@dataclass
class ParseResult:
    """What a script became: the tree, the local variables, the errors and the warnings."""
    name: str = ""
    locals: list = field(default_factory=list)
    body: list = field(default_factory=list)
    errors: list = field(default_factory=list)
    warnings: list = field(default_factory=list)
    functions: list = field(default_factory=list)  # every function and instruction name used, in order

    @property
    def ok(self) -> bool:
        return not self.errors

    def as_dict(self) -> dict:
        return {"name": self.name, "locals": self.locals, "body": self.body, "errors": self.errors,
                "warnings": self.warnings, "functions": self.functions, "ok": self.ok}


class ParseError(Exception):
    """One error of the parser: the cause OpenMW words in parser.cpp, and the line it happened on."""

    def __init__(self, cause: str, line: int, text: str = ""):
        super().__init__(f"{cause} at line {line}")
        self.cause = cause
        self.line = line
        self.text = text


class Context:
    """What the parser knows about names outside the script: the ids and the globals of the file.

    OpenMW asks its game context (components/compiler/context.hpp) whether a name is an id, a global
    or a member. A survey has no game, so it hands over the id index and the GLOB records of the ESM;
    without them a name that is not a local of the script is kept without a complaint.
    """

    def __init__(self, ids: Optional[set] = None, globals_: Optional[set] = None):
        self.ids = ids
        self.globals = globals_

    def is_id(self, name: str) -> bool:
        return self.ids is None or name.lower() in self.ids

    def is_global(self, name: str) -> bool:
        return self.globals is not None and name.lower() in self.globals


# The precedence of ExprParser::getPriority: '(' 0, the comparisons 1, + - 2, * / 3, unary minus 4.
PRECEDENCE = {"cmp_eq": 1, "cmp_ne": 1, "cmp_lt": 1, "cmp_le": 1, "cmp_gt": 1, "cmp_ge": 1,
              "plus": 2, "minus": 2, "mult": 3, "div": 3}
COMPARISONS = ("cmp_eq", "cmp_ne", "cmp_lt", "cmp_le", "cmp_gt", "cmp_ge")
# Of the operators ExprParser::parseSpecial turns into a binary operator (vendor/OpenMW-src/
# exprparser.cpp:545-557) only '*' and '/' are pushed before the end-of-argument check of
# exprparser.cpp:561-567; inside an argument list, at parenthesis depth 0, '+' , '-' and the
# comparisons end the current argument instead. See `_op_loop`.
ARGUMENT_CONTINUES = ("mult", "div")


class Parser:
    """The statements and the expressions of one script, as a tree.

    parse(text) returns a ParseResult. The shape follows the parsers of components/compiler: a script
    is a list of statements, a statement is a declaration, a set, a control block, a messagebox, a
    return, an instruction (with or without an explicit reference in front of it) or an expression
    standing on its own line.
    """

    def __init__(self, context: Optional[Context] = None, locals_=None):
        """`locals_` are the locals that are already there before the script starts: the locals of the
        script of the actor, which `DialogueManager::compile` hands to the parser of a result script.
        Either a mapping name -> type ("short" / "long" / "float") or a plain iterable of names."""
        self.context = context or Context()
        self.scanner: Optional[Scanner] = None
        if isinstance(locals_, dict):
            self.initial_locals = {str(name).lower(): type_ or "short" for name, type_ in
                                   locals_.items()}
        else:
            self.initial_locals = {str(name).lower(): "short" for name in (locals_ or ())}
        self.locals: dict = {}
        self.result = ParseResult()

    # -- token helpers

    def _peek(self) -> Optional[Token]:
        tok = self.scanner.next()
        if tok is not None:
            self.scanner.unget(tok)
        return tok

    def _next(self) -> Optional[Token]:
        return self.scanner.next()

    def _skip_newlines(self) -> Optional[Token]:
        while True:
            tok = self._next()
            if tok is None or not tok.is_newline():
                return tok

    # -- the script

    def parse(self, text: str, name: str = "", end: bool = True) -> ParseResult:
        """One script source. end=False is a script with no "End" at the end: a dialogue result script."""
        self.scanner = Scanner(text)
        self.locals = dict(self.initial_locals)
        self.result = ParseResult(name=name)
        try:
            self._script(end)
        except ScanError as e:
            self.result.errors.append({"line": e.line, "cause": e.cause, "text": e.text})
        except ParseError as e:
            self.result.errors.append({"line": e.line, "cause": e.cause, "text": e.text})
        self.result.locals = [n for n in self.locals]
        self.result.warnings = self.scanner.warnings + self.result.warnings
        return self.result

    def _script(self, end: bool) -> None:
        """FileParser: the begin line, the body, the end line; after the end line nothing is read.

        The name of the script is read with tolerant names and may be a keyword - `begin
        BILL_TT_Bulfim_gra-Shugharz` and `Begin Pub_RavenRock` both come out of the ESMs.
        """
        tok = self._skip_newlines()
        if tok is not None and tok.is_keyword("begin"):
            self.scanner.tolerant_names = True
            begin = self._next()
            self.scanner.tolerant_names = False
            if begin is None or begin.kind not in ("name", "keyword"):
                self._warn("stray_special", (begin or tok).line, (begin or tok).literal)
            else:
                self.result.name = begin.literal or str(begin.value)
            tok = self._next()  # the newline that ends the begin line
        elif tok is not None:
            self.scanner.unget(tok)
        statements, stop = self._block([], end=end, top=True)
        self.result.body = statements
        if stop is not None and stop.is_keyword("end"):
            # "we are done here -> ignore the rest of the script": the end line may hold garbage
            self._skip_line()
            self.result.body = statements

    def _block(self, stop: list, end: bool = False, top: bool = False) -> tuple:
        """The statements of a block, up to one of the stop keywords, the "End" of the script or EOF.

        Returns (the statements, the keyword that stopped the block or None).
        """
        statements = []
        while True:
            tok = self._skip_newlines()
            if tok is None:
                if not top and stop:
                    cause = "unterminated_if" if "endif" in stop else "unterminated_while"
                    self.result.errors.append({"line": self.scanner.line, "cause": cause, "text": ""})
                return statements, None
            if tok.kind == "keyword":
                if tok.value in stop:
                    return statements, tok
                if tok.value == "end":
                    if end or top:
                        return statements, tok
                    self._warn("stray_end", tok.line)
                    continue
                if tok.value in ("endif", "else", "elseif", "endwhile") and top:
                    # "stray endif", "stray else": a warning in OpenMW, the line is dropped.
                    self._warn(f"stray_{tok.value}", tok.line)
                    self._skip_line()
                    continue
            statement = self._statement(tok, top=top)
            if statement is not None:
                statements.append(statement)

    def _warn(self, cause: str, line: int, text: str = "") -> None:
        self.result.warnings.append({"line": line, "cause": cause, "text": text})

    def _skip_line(self) -> None:
        """Skip to the end of the line, the way SkipParser does."""
        while True:
            tok = self._next()
            if tok is None or tok.is_newline():
                return

    # -- the statements

    def _statement(self, tok: Token, top: bool = False):
        if tok.kind == "keyword":
            keyword = tok.value
            if keyword in ("short", "long", "float"):
                return self._declaration(tok)
            if keyword == "set":
                return self._set(tok)
            if keyword == "if":
                return self._if(tok)
            if keyword == "while":
                return self._while(tok)
            if keyword == "return":
                self._rest_of_line_ok(tok)
                return {"kind": "return", "line": tok.line}
            if keyword == "messagebox":
                return self._messagebox(tok)
            if keyword in ("endif", "else", "elseif", "endwhile", "begin", "end", "to"):
                raise ParseError("unexpected_keyword", tok.line, tok.literal)
            return self._call_or_expression(tok)
        if tok.kind == "special" and tok.value == "open":
            # ScriptParser: a line that starts with '(' is an if without the if.
            return self._if(tok, implied=True)
        return self._call_or_expression(tok)

    def _declaration(self, tok: Token) -> dict:
        """DeclarationParser: a type and one name; a keyword or an integer is a name too."""
        name_tok = self._next()
        if name_tok is None or name_tok.is_newline():
            raise ParseError("unexpected_special", tok.line, "local variable name")
        if name_tok.kind == "keyword":
            # DeclarationParser: "allow keywords to be used as local variable names"
            self._warn("keyword_as_variable_name", name_tok.line, name_tok.literal)
        elif name_tok.kind not in ("name", "int", "float"):
            raise ParseError("unexpected_" + name_tok.kind, name_tok.line, name_tok.literal)
        var = str(name_tok.value if name_tok.kind == "name" else name_tok.literal)
        self.locals[var.lower()] = tok.value
        rest = self._next()
        if rest is not None and not rest.is_newline():
            self._warn("extra_text_after_declaration", rest.line, rest.literal)
            self._skip_line()
        return {"kind": "declare", "type": tok.value, "name": var, "line": tok.line}

    def _set(self, tok: Token) -> dict:
        """LineParser: set <name> to <expr>, or set <id>.<member> to <expr>."""
        name_tok = self._next()
        if name_tok is None or name_tok.is_newline():
            raise ParseError("unexpected_special", tok.line, "set")
        if name_tok.kind == "keyword" and name_tok.value != "to":
            # "allow keywords to be used as variable names when assigning a value to a variable"
            self._warn("keyword_as_variable_name", name_tok.line, name_tok.literal)
        if name_tok.kind not in ("name", "keyword", "int", "float"):
            raise ParseError("unexpected_" + name_tok.kind, name_tok.line, name_tok.literal)
        target = {"kind": "variable", "name": str(name_tok.value if name_tok.kind == "name"
                                                  else name_tok.literal), "explicit": None}
        if self.context.ids is not None and target["name"].lower() not in self.locals \
                and not self.context.is_global(target["name"]) \
                and not self.context.is_id(target["name"]):
            # LineParser: "Unknown variable", and the line is skipped
            self._warn("unknown_variable", name_tok.line, target["name"])
        nxt = self._peek()
        if nxt is not None and nxt.is_special("member"):
            self._next()
            member = self._next()
            if member is None or member.kind not in ("name", "keyword"):
                raise ParseError("unexpected_" + (member.kind if member else "end_of_file"),
                                 tok.line, "member")
            target = {"kind": "member", "id": target["name"], "member": str(member.value),
                      "line": tok.line}
        elif nxt is not None and nxt.is_special("ref"):
            # "Stray explicit reference" in the middle of a set
            self._next()
            self._warn("stray_explicit_reference", nxt.line)
            return self._set(tok)
        to_tok = self._next()
        if to_tok is None or not to_tok.is_keyword("to"):
            cause = "missing_to" if to_tok is not None else "end_of_file"
            raise ParseError(cause, tok.line, to_tok.literal if to_tok else "")
        expr = self._expression(self._next(), type_hint=None, in_arguments=False)
        self._end_of_line()
        return {"kind": "set", "target": target, "value": expr, "line": tok.line}

    def _if(self, tok: Token, implied: bool = False) -> dict:
        """ControlParser: if, the elseif chain, the else, the endif."""
        node = {"kind": "if", "clauses": [], "else": None, "line": tok.line}
        test = self._expression(self._next(), None, False)
        body, stop = self._block(["endif", "elseif", "else"])
        node["clauses"].append({"test": test, "body": body, "implied": implied})
        while stop is not None and stop.value == "elseif":
            test = self._expression(self._next(), None, False)
            body, stop = self._block(["endif", "elseif", "else"])
            node["clauses"].append({"test": test, "body": body})
        if stop is not None and stop.value == "else":
            junk = self._peek()
            if junk is not None and not junk.is_newline():
                self._warn("extra_text_after_else", junk.line, junk.literal)
                self._skip_line()
            body, stop = self._block(["endif"])
            node["else"] = body
        if stop is None or stop.value != "endif":
            raise ParseError("unterminated_if", tok.line, tok.literal)
        return node

    def _while(self, tok: Token) -> dict:
        test = self._expression(self._next(), None, False)
        body, stop = self._block(["endwhile"])
        if stop is None:
            raise ParseError("unterminated_while", tok.line, tok.literal)
        return {"kind": "while", "test": test, "body": body, "line": tok.line}

    def _messagebox(self, tok: Token) -> dict:
        """LineParser: messagebox <name> <button>... - the strict keywords make the buttons names."""
        self.scanner.strict_keywords = True
        try:
            message = self._next()
            if message is None or message.kind not in ("name", "keyword", "string"):
                raise ParseError("unexpected_" + (message.kind if message else "end_of_file"),
                                 tok.line, "messagebox")
            buttons = []
            while True:
                tok2 = self._next()
                if tok2 is None or tok2.is_newline():
                    break
                if tok2.kind not in ("name", "keyword"):
                    raise ParseError("unexpected_" + tok2.kind, tok2.line, tok2.literal)
                buttons.append(str(tok2.value))
            return {"kind": "messagebox", "message": str(message.value), "buttons": buttons,
                    "line": tok.line}
        finally:
            self.scanner.strict_keywords = False

    def _rest_of_line_ok(self, tok: Token) -> None:
        nxt = self._peek()
        if nxt is not None and not nxt.is_newline():
            self._warn("extra_text_after_return", nxt.line, nxt.literal)
            self._skip_line()

    def _end_of_line(self) -> None:
        tok = self._next()
        if tok is None:
            return
        if not tok.is_newline():
            self._warn("extra_text_after_statement", tok.line, tok.literal)
            self._skip_line()

    # -- instructions, functions and explicit references

    def _call_or_expression(self, tok: Token):
        """A line that is not a keyword statement: an instruction, a function, an id->, an expression."""
        if tok.kind == "keyword" and tok.value in EXTENSIONS:
            kind, _ret, args, _console = EXTENSIONS[tok.value]
            if kind == "i":
                # an instruction is a statement of its own
                return self._instruction(tok, args)
            return self._expression_statement(tok)
        if tok.kind == "name":
            nxt = self._peek()
            if nxt is not None and (nxt.is_special("ref") or nxt.is_special("member")):
                return self._explicit(tok)
            if self.context.ids is not None and str(tok.value).lower() not in self.context.ids \
                    and str(tok.value).lower() not in self.locals \
                    and not self.context.is_global(str(tok.value)):
                # LineParser hands an unknown name to Parser::parseName: "Unexpected name".
                raise ParseError("unexpected_name", tok.line, tok.literal)
        return self._expression_statement(tok)

    def _instruction(self, tok: Token, argtypes: str) -> dict:
        args = self._arguments(argtypes, tok)
        self._end_of_line()
        self.result.functions.append(tok.value)
        return {"kind": "instruction", "name": tok.value, "explicit": None, "args": args,
                "line": tok.line}

    def _explicit(self, tok: Token):
        """An explicit reference: `id->Func args`, `id.Member`, or `id.Member` as an expression line."""
        ref_id = str(tok.value)
        arrow = self._next()
        if arrow.is_special("ref"):
            nxt = self._peek()
            if nxt is not None and nxt.is_special("open"):
                expr = self._explicit_after_arrow(tok, ref_id)
                self._end_of_line()
                return {"kind": "expr", "expr": expr, "line": tok.line}
            name_tok = self._next()
            if name_tok is None or name_tok.kind != "keyword" or name_tok.value not in EXTENSIONS:
                raise ParseError("unknown_explicit_function", tok.line,
                                 str(name_tok.value) if name_tok else "")
            kind, _, args, _console = EXTENSIONS[name_tok.value]
            call_args = self._arguments(args, name_tok)
            self._end_of_line()
            self.result.functions.append(name_tok.value)
            return {"kind": "instruction" if kind == "i" else "call", "name": name_tok.value,
                    "explicit": ref_id, "args": call_args, "line": tok.line}
        # member access as a statement: "id.Member" alone is an expression line
        member = self._next()
        if member is None or member.kind not in ("name", "keyword"):
            raise ParseError("unexpected_" + (member.kind if member else "end_of_file"), tok.line,
                             "member")
        expr = {"kind": "member", "id": ref_id, "member": str(member.value), "line": tok.line}
        expr = self._expression_tail(expr, "f", in_arguments=False, prec=0)
        self._end_of_line()
        return {"kind": "expr", "expr": expr, "line": tok.line}

    # -- the arguments of a function or an instruction

    def _arguments(self, argtypes: str, tok: Token) -> list:
        """ExprParser::parseArguments: one value per character of the argument string, no commas."""
        args = []
        optional = False
        index = 0
        while index < len(argtypes):
            # One `Scanner::scan` call per argument, and its tail clears the expect-name mode the previous
            # argument switched on (scanner.cpp:590-594). Only the messagebox line passes expectNames=true
            # (lineparser.cpp:147), so an expression argument never re-enables it either.
            self.scanner.end_argument()
            ch = argtypes[index]
            index += 1
            if ch == "/":
                optional = True
                continue
            if ch in "Scx":
                self.scanner.enable_expect_name()
                value = self._string_argument(tok, ch, optional)
                if value is None:
                    break
                args.append({"kind": "string" if ch == "S" else "id", "value": value})
                continue
            if ch == "z":
                value = self._discard_argument()
                if value is None:
                    break
                args.append({"kind": "discarded", "value": value})
                continue
            if ch == "j":
                self._junk_argument()
                continue
            if ch == "X":
                value = self._optional_expression_argument()
                if value is None:
                    break
                args.append(value)
                continue
            nxt = self._peek()
            if nxt is None or nxt.is_newline() \
                    or (nxt.kind == "special" and nxt.value not in ("open", "minus", "plus")):
                if optional:
                    break
                raise ParseError("missing_argument", tok.line, f"{tok.value} {argtypes}")
            self._next()
            expr = self._expression(nxt, ch, True)
            if expr is None:
                if optional:
                    break
                raise ParseError("missing_argument", tok.line, f"{tok.value} {argtypes}")
            args.append(expr)
        # The last argument's scan clears the flag too, before the line parser reads what follows.
        self.scanner.end_argument()
        return args

    def _string_argument(self, tok: Token, ch: str, optional: bool) -> Optional[str]:
        """StringParser: one name, quoted string, keyword used as a name, or an integer."""
        nxt = self._peek()
        if nxt is None or nxt.is_newline() or nxt.kind in ("special", "float"):
            if optional or ch == "x":
                return None
            raise ParseError("missing_argument", tok.line,
                             f"{tok.value}: expected a string argument")
        self._next()
        if nxt.kind == "int":
            self._warn("integer_as_string", nxt.line, nxt.literal)
        if nxt.kind == "keyword" and nxt.value in CORE_KEYWORDS:
            # StringParser: "pretend this is not a keyword"
            return nxt.literal
        return nxt.literal if nxt.kind == "int" else str(nxt.value)

    def _discard_argument(self) -> Optional[str]:
        """DiscardParser: one name or number, a '-' in front of it allowed."""
        nxt = self._peek()
        if nxt is None or nxt.is_newline():
            return None
        if nxt.is_special("minus"):
            self._next()
            nxt = self._peek()
            if nxt is None or nxt.kind not in ("int", "float", "name"):
                return None
        if nxt.kind not in ("name", "int", "float"):
            return None
        self._next()
        return nxt.literal

    def _junk_argument(self) -> None:
        """JunkParser: reads nothing unless the junk is really there; the '.' of it is dropped."""
        nxt = self._peek()
        if nxt is not None and nxt.is_special("member"):
            self._next()
            self._warn("ignoring_found_junk", nxt.line, nxt.literal)

    def _optional_expression_argument(self) -> Optional[dict]:
        nxt = self._peek()
        if nxt is None or nxt.is_newline():
            return None
        if nxt.kind == "special" and nxt.value not in ("open", "minus", "plus"):
            return None
        self._next()
        return self._expression(nxt, None, True)

    # -- the expressions

    def _expression_statement(self, first: Token) -> dict:
        expr = self._expression(first, None, False)
        if expr is None:
            raise ParseError("missing_expression", first.line, first.literal)
        self._end_of_line()
        return {"kind": "expr", "expr": expr, "line": first.line}

    def _expression(self, first: Optional[Token], type_hint: Optional[str], in_arguments: bool):
        if first is None:
            return None
        if first.is_newline():
            self.scanner.unget(first)
            return None
        if first.kind == "special" and first.value in ("close", "member"):
            self.scanner.unget(first)
            return None
        return self._binary(first, 0, in_arguments)

    def _binary(self, first: Token, prec: int, in_arguments: bool):
        return self._op_loop(self._unary(first, in_arguments), prec, in_arguments)

    def _op_loop(self, left, prec: int, in_arguments: bool):
        while True:
            tok = self._peek()
            if tok is None or tok.is_newline():
                return left
            if tok.kind != "special" or tok.value not in PRECEDENCE:
                return left
            op_prec = PRECEDENCE[tok.value]
            if op_prec <= prec:
                return left
            if in_arguments and tok.value not in ARGUMENT_CONTINUES:
                # "expression ends here - Thank you Morrowind for this rotten syntax :(": an argument
                # of an instruction or a function is one expression, and '+' , '-' or a comparison
                # starts the next one (exprparser.cpp:540-571 with mArgument true, exprparser.cpp:618).
                # Inside '(' the argument is a normal expression again - isOpen() of exprparser.cpp:73 -
                # which `_primary` models by clearing in_arguments for the group.
                return left
            self._next()
            right = self._binary(self._next(), op_prec, in_arguments)
            if right is None:
                raise ParseError("bad_expression", tok.line, tok.literal)
            left = {"kind": "binary", "op": tok.value, "left": left, "right": right,
                    "line": tok.line}

    def _unary(self, tok: Optional[Token], in_arguments: bool):
        if tok is None:
            raise ParseError("missing_expression", self.scanner.line, "")
        if tok.is_newline():
            self.scanner.unget(tok)
            raise ParseError("missing_expression", tok.line, "")
        if tok.is_special("minus"):
            operand = self._unary(self._next(), in_arguments)
            if operand is None:
                raise ParseError("bad_expression", tok.line, "-")
            return {"kind": "neg", "expr": operand, "line": tok.line}
        if tok.is_special("plus"):
            return self._unary(self._next(), in_arguments)
        return self._primary(tok, in_arguments)

    def _primary(self, tok: Token, in_arguments: bool):
        if tok.kind == "int":
            return self._value_tail({"kind": "int", "value": tok.value, "line": tok.line},
                                    in_arguments)
        if tok.kind == "float":
            return self._value_tail({"kind": "float", "value": tok.value, "line": tok.line},
                                    in_arguments)
        if tok.is_special("open"):
            inner = self._expression(self._next(), None, False)
            if inner is None:
                raise ParseError("bad_expression", tok.line, "(")
            close = self._next()
            if close is None or not close.is_special("close"):
                raise ParseError("unbalanced_paren", tok.line, "(")
            return self._value_tail({"kind": "group", "expr": inner, "line": tok.line},
                                    in_arguments)
        if tok.kind == "name":
            nxt = self._peek()
            if nxt is not None and nxt.is_special("member"):
                self._next()
                member = self._next()
                if member is None or member.kind not in ("name", "keyword"):
                    raise ParseError("unexpected_" + (member.kind if member else "end_of_file"),
                                     tok.line, "member")
                node = {"kind": "member", "id": str(tok.value), "member": str(member.value),
                        "line": tok.line}
                return self._value_tail(node, in_arguments)
            if nxt is not None and nxt.is_special("ref"):
                self._next()
                node = self._explicit_call(tok, str(tok.value))
                return self._value_tail(node, in_arguments)
            if self.context.ids is not None and str(tok.value).lower() in self.context.ids \
                    and nxt is not None and (nxt.is_special("ref") or nxt.is_special("member")):
                self._next()
                node = self._explicit_after_arrow(tok, str(tok.value))
                return self._value_tail(node, in_arguments)
            node = {"kind": "variable", "name": str(tok.value), "line": tok.line}
            number = _number(str(tok.value))
            if number is not None:
                # a name that is a plain number: the scanner made it a name because a string argument
                # came before it (enableExpectName of exprparser.cpp, still set when the next argument
                # of the instruction is read). OpenMW turns it into a literal without a word; the
                # warning is ours, so a survey can see how often the quirk is used.
                self._warn("name_as_number", tok.line, tok.literal)
                kind, value = number
                return self._value_tail({"kind": kind, "value": value, "line": tok.line},
                                        in_arguments)
            if str(tok.value).lower() not in self.locals \
                    and not self.context.is_global(str(tok.value)) \
                    and not self.context.is_id(str(tok.value)):
                # ExprParser: "Parsing a non-variable string as a number" - OpenMW pushes 0.0 for a
                # name that is neither a local, a global nor an id; the tree keeps the name and lets
                # the interpreter decide, but the survey reports the same warning.
                self._warn("name_as_number", tok.line, tok.literal)
            return self._value_tail(node, in_arguments)
        if tok.kind == "keyword":
            if tok.value in EXTENSIONS:
                kind, ret, args, _console = EXTENSIONS[tok.value]
                if kind == "f":
                    self.result.functions.append(tok.value)
                    call_args = self._arguments(args, tok)
                    return self._value_tail({"kind": "call", "name": tok.value, "explicit": None,
                                             "args": call_args, "return": ret, "line": tok.line},
                                            in_arguments)
                # an instruction inside an expression: StringParser and ExprParser pretend it is a name
                self._warn("instruction_as_name", tok.line, tok.literal)
                return self._value_tail({"kind": "variable", "name": tok.value, "line": tok.line},
                                        in_arguments)
            if tok.value in CORE_KEYWORDS:
                # ExprParser: a core keyword in an expression is "pretend this is not a keyword"
                self._warn("keyword_as_name", tok.value and tok.line, tok.literal)
                return self._value_tail({"kind": "variable", "name": tok.literal, "line": tok.line},
                                        in_arguments)
        if tok.kind == "special":
            raise ParseError("unexpected_special", tok.line, tok.literal)
        raise ParseError("unexpected_" + tok.kind, tok.line, tok.literal)

    def _explicit_call(self, tok: Token, ref_id: str):
        return self._explicit_after_arrow(tok, ref_id)

    def _explicit_after_arrow(self, tok: Token, ref_id: str):
        """What follows the arrow of `id->`: a function, a group, or nothing at all (a stray arrow)."""
        nxt = self._peek()
        if nxt is not None and nxt.is_special("open"):
            # ExprParser: "if (mRefOp && code==Scanner::S_open) mOperators.push_back('(')" - the
            # real files use it, e.g. `if "id"->( OnDeath == 1 )`
            self._next()
            inner = self._expression(self._next(), None, False)
            close = self._next()
            if inner is None or close is None or not close.is_special("close"):
                raise ParseError("unbalanced_paren", tok.line, "->(")
            self._warn("explicit_reference_group", tok.line, ref_id)
            return {"kind": "group", "expr": inner, "explicit": ref_id, "line": tok.line}
        if nxt is not None and nxt.kind == "keyword" and nxt.value in EXTENSIONS:
            kind, ret, args, _console = EXTENSIONS[nxt.value]
            if kind == "f":
                self._next()
                self.result.functions.append(nxt.value)
                call_args = self._arguments(args, nxt)
                return {"kind": "call", "name": nxt.value, "explicit": ref_id, "args": call_args,
                        "return": ret, "line": tok.line}
            self._warn("stray_explicit_reference", tok.line, ref_id)
            return {"kind": "variable", "name": ref_id, "line": tok.line}
        if nxt is not None and nxt.kind == "name":
            self._next()
            return {"kind": "member", "id": ref_id, "member": str(nxt.value), "line": tok.line}
        self._warn("stray_explicit_reference", tok.line, ref_id)
        return {"kind": "variable", "name": ref_id, "line": tok.line}

    def _value_tail(self, node: dict, in_arguments: bool):
        """A value can be followed by nothing that belongs to it; the operators are the caller's."""
        return node

    def _expression_tail(self, node: dict, type_hint: Optional[str], in_arguments: bool, prec: int):
        """Continue an expression that was built by hand (a member access in a set, an id.Member)."""
        tok = self._peek()
        if tok is None or tok.is_newline():
            return node
        self._next()
        return self._op_loop(node, prec, in_arguments)


def parse_script_source(text: str, name: str = "", context: Optional[Context] = None,
                        end: bool = True, locals_=None) -> ParseResult:
    """Parse one script source; the shortcut the survey and the tests use. `locals_` are the locals of
    the actor for the result script of a dialogue (see Parser)."""
    return Parser(context, locals_).parse(text, name=name, end=end)


def script_functions(result: ParseResult) -> list:
    """The function and instruction names a parsed script used, in the order of the tree."""
    return list(result.functions)


def walk(node):
    """Every node of a tree, for a caller that wants to count things in it."""
    if isinstance(node, dict):
        yield node
        for value in node.values():
            yield from walk(value)
    elif isinstance(node, list):
        for item in node:
            yield from walk(item)


# --------------------------------------------------------------------------- the tree dump

# The same text Data/MwScript.cpp writes (MwScript::DumpTree), so the C++ parser can be checked against
# this one over every script of the ESMs: one line per node, the children of a node indented by two more
# spaces and labelled with the field of their parent. The if/elseif chain is dumped as one "clause" node
# per branch, which is what the "clauses" list of an if node holds.
#
# The dump only reads the tree, it never changes it. Two fields are left out because the parser never
# fills them: the "explicit" of the variable a set writes (always None) and the "explicit" of a group,
# which is printed as empty when the node does not hold one.

def _format_float(value: float) -> str:
    """A float the way both sides write it: the shortest text that reads back as the same double, with
    the exponent written without leading zeros (C++ printf writes 1e+030 where Python writes 1e+30)."""
    text = repr(float(value))
    for mark in ("e", "E"):
        if mark in text:
            mantissa, _, exponent = text.partition(mark)
            sign = "-" if exponent.startswith("-") else "+"
            return f"{mantissa}e{sign}{int(exponent)}"
    return text


def _format_value(value) -> str:
    """One field of a node: a number, a bool, or a string quoted when it could not stand alone."""
    if isinstance(value, bool):
        return "1" if value else "0"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        return _format_float(value)
    text = "" if value is None else str(value)
    if text == "" or any(c in text for c in " \t\r\n\"\\"):
        escaped = (text.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t")
                   .replace("\r", "\\r").replace("\n", "\\n"))
        return '"' + escaped + '"'
    return text


def _dump_parts(node: dict, kind: str) -> tuple:
    """One node as (the scalar fields, the child fields): each scalar is (name, value), each child is
    (label, node) or (label, [nodes]). The order is the order of the line and of the children."""
    line = [("line", node["line"])] if "line" in node else []
    if kind == "return":
        return line, []
    if kind == "declare":
        return [("type", node["type"]), ("name", node["name"])] + line, []
    if kind == "set":
        return line, [("target", node["target"]), ("value", node["value"])]
    if kind == "if":
        children = [("clause", clause) for clause in node["clauses"]]
        if node.get("else") is not None:
            children.append(("else", node["else"]))
        return line, children
    if kind == "clause":
        return [("implied", node.get("implied", False))], [("test", node["test"]),
                                                           ("body", node["body"])]
    if kind == "while":
        return line, [("test", node["test"]), ("body", node["body"])]
    if kind == "messagebox":
        scalars = [("message", node["message"])]
        scalars += [("button", button) for button in node["buttons"]] + line
        return scalars, []
    if kind == "instruction":
        return [("name", node["name"]), ("explicit", node.get("explicit"))] + line, [
            ("arg", arg) for arg in node["args"]]
    if kind == "call":
        return ([("name", node["name"]), ("explicit", node.get("explicit")),
                 ("return", node.get("return", ""))] + line, [("arg", arg) for arg in node["args"]])
    if kind == "expr":
        return line, [("expr", node["expr"])]
    if kind in ("int", "float"):
        return [("value", node["value"])] + line, []
    if kind in ("string", "id", "discarded"):
        return [("value", node["value"])], []
    if kind == "group":
        return [("explicit", node.get("explicit"))] + line, [("expr", node["expr"])]
    if kind == "variable":
        return [("name", node["name"])] + line, []
    if kind == "member":
        return [("id", node["id"]), ("member", node["member"])] + line, []
    if kind == "binary":
        return [("op", node["op"])] + line, [("left", node["left"]), ("right", node["right"])]
    if kind == "neg":
        return line, [("expr", node["expr"])]
    return [("unknown", kind)] + line, []


def _dump_node(node, depth: int, label: str, out: list) -> None:
    # A clause of an if has no "kind" of its own: the field of its parent names it.
    kind = node.get("kind") or label or "?"
    scalars, children = _dump_parts(node, kind)
    text = kind + "".join(f" {name}={_format_value(value)}" for name, value in scalars)
    out.append("  " * depth + (f"{label} " if label and label != kind else "") + text)
    for child_label, child in children:
        if isinstance(child, list):
            for item in child:
                _dump_node(item, depth + 1, child_label, out)
        else:
            _dump_node(child, depth + 1, child_label, out)


def dump_tree(body) -> str:
    """The statements of a script as canonical text: one line per node, children indented. The C++
    parser writes the same text (MwScript::DumpTree), which is what lets the two be compared over every
    result script of an ESM (parse_report). A body that is empty gives the empty string."""
    nodes = body.body if isinstance(body, ParseResult) else body
    out: list[str] = []
    for node in nodes:
        _dump_node(node, 0, "", out)
    return "\n".join(out)


def dump_hash(body) -> str:
    """The sha1 of dump_tree, so a whole ESM can be compared without keeping its text."""
    import hashlib

    return hashlib.sha1(dump_tree(body).encode("utf-8")).hexdigest()


# --------------------------------------------------------------------------- the parse report of an ESM

def parse_report(esm_path) -> dict:
    """Every result script of one ESM: its INFO id, whether it parsed, the cause when it did not, and
    the hash of its dump. The scripts and their locals come from mwinterp.result_scripts_of, and the
    parse is the one mwinterp.survey runs: end=False and an empty Context, the way
    DialogueManager::compile reads a result script."""
    from mwinterp import result_scripts_of

    rows = []
    parsed = 0
    seen: dict = {}
    for script in result_scripts_of(Path(esm_path)):
        result = parse_script_source(script["script"], name=script["topic"], context=Context(),
                                     end=False, locals_=script["locals"])
        # The INAM index of an INFO is only unique inside its topic, and the C++ store walks the INFOs of
        # one topic in the order of the file: the key is the topic, the index and which of the repeats this
        # is, which both sides count the same way.
        pair = script["topic"].lower() + "|" + script["id"]
        seen[pair] = seen.get(pair, 0) + 1
        row = {"key": f"{pair}|{seen[pair] - 1}", "id": script["id"], "topic": script["topic"],
               "parsed": bool(result.ok)}
        if result.ok:
            parsed += 1
        else:
            row["cause"] = result.errors[0]["cause"]
            row["line"] = result.errors[0]["line"]
        row["hash"] = dump_hash(result.body)
        rows.append(row)
    return {"esm": Path(esm_path).name, "scripts": len(rows), "parsed": parsed, "rows": rows}


def write_parse_report(esm_path, out_path) -> dict:
    """parse_report as a JSON file: what the C++ parser of Data/MwScript.cpp is checked against."""
    report = parse_report(esm_path)
    out_path = Path(out_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=1, sort_keys=True), encoding="utf-8")
    return report


# Where the reports of the pipeline are: <repo>/runtime/cache/reports.
REPO_REPORT = Path(__file__).resolve().parents[2] / "runtime" / "cache" / "reports"


def main(argv: list) -> int:
    """python tools/tes3tool/mwscript.py --parse-report <esm> [<json>]: the report the UE test reads."""
    if len(argv) < 3 or argv[1] != "--parse-report":
        print("usage: mwscript.py --parse-report <esm.esm> [runtime/cache/reports/mwscript_parse.json]")
        return 2
    esm = Path(argv[2])
    out = Path(argv[3]) if len(argv) > 3 else (REPO_REPORT / "mwscript_parse.json")
    report = write_parse_report(esm, out)
    print(f"mwscript: {report['esm']} {report['parsed']} of {report['scripts']} result scripts "
          f"parsed -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
