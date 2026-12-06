"""The MWScript front end of tools/tes3tool/mwscript.py: the record, the tokens, the statements.

The rules are those of OpenMW 0.48 (vendor/OpenMW-src/scanner.cpp, lineparser.cpp, controlparser.cpp,
declarationparser.cpp, exprparser.cpp, extensions0.cpp); the scripts the parser is checked against are
the ones of Morrowind.esm, including the result script of the dialogue that ends the ring quest of
Fargoth - the quest the first playable scene is about (ai/plans/160-roadmap-first-playable.md).
"""
import json
import struct

import pytest

import mwscript


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def scpt(name, text, shorts=0, longs=0, floats=0, var_names=(), compiled=b""):
    """A script body: SCHD (id + counts), SCVR (the names), SCDT (the bytecode), SCTX (the source)."""
    table = b"".join(n.encode("latin-1") + b"\x00" for n in var_names)
    header = name.encode("latin-1").ljust(32, b"\x00") + struct.pack(
        "<5i", shorts, longs, floats, len(compiled), len(table))
    data = sub("SCHD", header)
    if table:
        data += sub("SCVR", table)
    data += sub("SCDT", compiled) + sub("SCTX", text.encode("latin-1"))
    return data


def kinds(nodes):
    """The kinds of the top level statements of a parsed script."""
    return [node["kind"] for node in nodes]


def arg_value(arg):
    """The value of one argument of an instruction, with the unary minus folded in."""
    if arg["kind"] == "neg":
        return -arg_value(arg["expr"])
    return arg.get("value", arg.get("name"))


# --------------------------------------------------------------------------- the record


def test_parse_script_reads_the_id_the_counts_the_names_and_the_source():
    data = scpt("FargothRing", "Begin FargothRing\r\nEnd FargothRing", shorts=2, floats=1,
                var_names=("state", "timer", "NoLore"), compiled=b"\x01\x02\x03")
    rec = mwscript.parse_script(data)
    assert rec["id"] == "FargothRing"
    assert (rec["num_shorts"], rec["num_longs"], rec["num_floats"]) == (2, 0, 1)
    assert rec["locals"] == ["state", "timer", "NoLore"]
    assert rec["text"] == "Begin FargothRing\r\nEnd FargothRing"
    # the compiled bytecode of the editor is only counted, never read (loadscpt.hpp: "Do not use them")
    assert rec["compiled_size"] == 3
    assert rec["data_size"] == 3


def test_parse_script_of_an_object_names_the_script_it_uses():
    """An object record carries a SCRI name, not a text: loadnpc.cpp reads SCRI as a string."""
    data = sub("NAME", b"fargoth\x00") + sub("SCRI", b"LocalState\x00")
    assert mwscript.object_script_names(data) == ["LocalState"]


# --------------------------------------------------------------------------- the tokens


def tokens(text):
    scanner = mwscript.Scanner(text)
    out = []
    while True:
        tok = scanner.next()
        if tok is None:
            return out
        out.append((tok.kind, tok.value))


def test_the_keyword_list_of_scanner_cpp():
    assert mwscript.CORE_KEYWORDS == ("begin", "end", "short", "long", "float", "if", "endif",
                                      "else", "elseif", "while", "endwhile", "return", "messagebox",
                                      "set", "to")
    assert tokens("Begin End Short Long Float If EndIf Else ElseIf While EndWhile Return "
                  "MessageBox Set To") == [("keyword", k) for k in mwscript.CORE_KEYWORDS]


def test_the_extension_keywords_come_from_extensions0_cpp():
    for name in ("journal", "getjournalindex", "additem", "removeitem", "addtopic", "moddisposition",
                 "onactivate", "gethealth", "enable", "setpos"):
        assert name in mwscript.EXTENSIONS, name
    assert mwscript.EXTENSIONS["journal"] == ("i", "", "cl", False)
    assert mwscript.EXTENSIONS["additem"] == ("i", "", "clX", False)
    assert mwscript.EXTENSIONS["onactivate"] == ("f", "l", "", False)
    assert mwscript.EXTENSIONS["gethealth"] == ("f", "f", "x", False)


def test_comma_and_colon_are_whitespace_and_a_comment_ends_at_the_newline():
    """MultiChar::isWhitespace takes ' ', '\\t' and ','; ':' is whitespace too (scanner.cpp)."""
    assert tokens("AddItem, \"ring\" 1") == tokens("AddItem \"ring\" 1")
    assert tokens("set x to 1 ; note\n") == [("keyword", "set"), ("name", "x"), ("keyword", "to"),
                                             ("int", 1), ("newline", "newline")]


def test_the_sloppy_operators_of_the_real_files():
    def op(text):
        out = [v for kind, v in tokens(text) if kind == "special"]
        return out

    assert op("a == b") == op("a = b") == op("a =  b") == ["cmp_eq"]
    assert op("a => b") == op("a =< b") == ["cmp_eq"]
    assert op("a <= b") == op("a <== b") == ["cmp_le"]
    assert op("a <> b") == op("a << b") == ["cmp_lt"]
    assert op("a >< b") == op("a >> b") == ["cmp_gt"]
    assert op("a ! = b") == ["cmp_ne"]
    assert op("id->func") == ["ref"]
    assert op("[ a ]") == ["open", "close"]


def test_names_quoted_names_and_names_that_start_with_a_digit():
    assert tokens('"Fargoth, Ring"') == [("name", "Fargoth, Ring")]
    assert tokens('"Ring"') == [("name", "Ring")]
    # a keyword in quotes is still a keyword, until the strict keywords of the messagebox line
    assert tokens('"if"') == [("keyword", "if")]
    scanner = mwscript.Scanner('"if"')
    scanner.strict_keywords = True
    assert [(t.kind, t.value) for t in iter(scanner.next, None)] == [("name", "if")]
    assert tokens("3d_item") == [("name", "3d_item")]  # "names to begin with digits"
    assert tokens("a`b") == [("name", "a`b")]  # a backtick inside a name, as the ids of the files have


def test_a_dot_starts_a_float_or_a_member_and_a_bad_character_is_a_syntax_error():
    assert tokens("0.5 .5") == [("float", 0.5), ("float", 0.5)]
    assert tokens("a.b") == [("name", "a"), ("special", "member"), ("name", "b")]
    with pytest.raises(mwscript.ScanError) as e:
        tokens("a & b")
    assert e.value.cause == "syntax_error"
    with pytest.raises(mwscript.ScanError) as e:
        tokens('set x to "abc')
    assert e.value.cause == "incomplete_string"
    # after the messagebox keyword a newline inside a string is allowed (the multiline messageboxes)
    assert tokens('MessageBox "a\nb" "Ok"')[0] == ("keyword", "messagebox")


@pytest.mark.parametrize(("source", "operator"), [("-", "minus"), (".", "member"), ("<=", "cmp_le"), (">=", "cmp_ge")])
def test_operator_at_end_of_input_is_consumed_once(source, operator):
    lexer = mwscript.Scanner(source)
    assert lexer.next().value == operator
    assert lexer.next() is None


# --------------------------------------------------------------------------- the statements


def test_a_script_is_begin_the_body_and_end_and_nothing_after_it():
    r = mwscript.parse_script_source("Begin T\n short x\n set x to 1\nEnd T\n garbage after")
    assert r.ok, r.errors
    assert r.name == "T"
    assert kinds(r.body) == ["declare", "set"]
    assert r.locals == ["x"]


def test_the_script_name_may_hold_a_dash_or_be_a_keyword():
    """FileParser reads the name with tolerant names: "keywords can be used as script names too"."""
    assert mwscript.parse_script_source("Begin BILL_TT_Bulfim_gra-Shugharz\nEnd").ok
    assert mwscript.parse_script_source("Begin if\n short x\nEnd").name == "if"


def test_if_elseif_else_endif_and_while_endwhile_nest():
    r = mwscript.parse_script_source(
        "Begin T\n"
        " short i\n"
        " if (i == 0)\n"
        "  Journal Ring 10\n"
        " elseif (i == 1)\n"
        "  AddTopic \"Ring\"\n"
        " else\n"
        "  set i to 0\n"
        " endif\n"
        " while (i < 3)\n"
        "  set i to i + 1\n"
        " endwhile\n"
        "End T")
    assert r.ok, r.errors
    assert kinds(r.body) == ["declare", "if", "while"]
    node = r.body[1]
    assert len(node["clauses"]) == 2 and node["else"] is not None
    assert r.body[2]["kind"] == "while"
    assert r.functions == ["journal", "addtopic"]


def test_set_takes_a_local_a_global_and_the_member_of_an_explicit_reference():
    r = mwscript.parse_script_source(
        'Begin T\n short x\n set x to x + 1\n set CharGenState to 10\n'
        ' set "Carnius Magius".picks to 6\n set Fargoth->GetDisposition to 50\nEnd T',
        context=mwscript.Context(ids={"carnius magius", "fargoth"}, globals_={"chargenstate"}))
    assert r.ok, r.errors
    targets = [s["target"]["kind"] for s in r.body if s["kind"] == "set"]
    assert targets == ["variable", "variable", "member", "variable"]


def test_an_explicit_reference_takes_an_instruction_a_function_or_a_group():
    r = mwscript.parse_script_source(
        'Begin T\n Player->ModDisposition 10\n if "id"->( OnDeath == 1 )\n endif\n'
        ' set v to "id"->GetHealth\nEnd T')
    assert r.ok, r.errors
    assert r.body[0]["kind"] == "instruction" and r.body[0]["explicit"] == "Player"
    assert r.functions == ["moddisposition", "ondeath", "gethealth"]


def test_arguments_are_positional_and_read_by_their_kind():
    """ExprParser::parseArguments: one value per character, no commas, '/' starts the optional ones."""
    r = mwscript.parse_script_source('Begin T\n aiwander 4 3 6 8 0 0 0 0 0 0 0 0\nEnd T')
    assert r.ok, r.errors
    assert len(r.body[0]["args"]) == 12
    r = mwscript.parse_script_source('Begin T\n Journal "MS_FargothRing" 100\nEnd T')
    assert r.body[0]["args"][0]["kind"] == "id" and r.body[0]["args"][0]["value"] == "MS_FargothRing"
    assert r.body[0]["args"][1]["value"] == 100


def test_an_argument_expression_ends_at_a_comparison():
    """The "rotten syntax" of exprparser.cpp: inside an argument list a comparison ends the argument."""
    r = mwscript.parse_script_source("Begin T\n AddItem \"ring\" 1 == 2\nEnd T")
    assert r.ok, r.errors
    args = r.body[0]["args"]
    assert args[1]["kind"] == "int" and args[1]["value"] == 1
    assert r.body[0]["line"] == 2


def test_the_precedence_of_exprparser_cpp():
    def tree(text):
        r = mwscript.parse_script_source("Begin T\n set x to " + text + "\nEnd T")
        return r.body[0]["value"]

    assert tree("1 + 2 * 3")["op"] == "plus"
    assert tree("1 * 2 + 3")["op"] == "plus"
    assert tree("1 == 2 + 3")["op"] == "cmp_eq"
    assert tree("(1 + 2) * 3")["op"] == "mult"
    assert tree("-1 + 2")["op"] == "plus" and tree("-1 + 2")["left"]["kind"] == "neg"


def test_messagebox_takes_a_message_and_its_buttons():
    r = mwscript.parse_script_source('Begin T\n MessageBox "Take this" "Yes" "No"\nEnd T')
    assert r.ok, r.errors
    assert r.body[0] == {"kind": "messagebox", "message": "Take this", "buttons": ["Yes", "No"],
                         "line": 2}


def test_keywords_are_allowed_as_names_where_openmw_allows_them():
    """DeclarationParser: "allow keywords to be used as local variable names. MW script compiler,
    you suck!"; LineParser does the same on the left of a set."""
    r = mwscript.parse_script_source("Begin T\n short end\n float if\n set end to 1\n set to to 2\nEnd T")
    assert r.ok, r.errors
    assert r.locals == ["end", "if"]
    assert [s["target"]["name"] for s in r.body if s["kind"] == "set"] == ["end", "to"]
    assert all(w["cause"] == "keyword_as_variable_name" for w in r.warnings)


def test_a_comma_between_arguments_is_whitespace_that_splits_them():
    """CharGen line 15 of Morrowind.esm. ',' is whitespace (scanner.hpp:64-67, scanner.cpp:109-113),
    so the line is five separate arguments; the '-' of -135 is the unary minus of exprparser.cpp:497."""
    r = mwscript.parse_script_source('Begin CharGen\n Player->PositionCell 61,-135, 24, 340, '
                                     '"Imperial Prison Ship"\nEnd CharGen')
    assert r.ok, r.errors
    assert r.body[0]["name"] == "positioncell" and r.body[0]["explicit"] == "Player"
    assert [arg_value(a) for a in r.body[0]["args"]] == [61, -135, 24, 340, "Imperial Prison Ship"]


def test_a_comma_after_the_instruction_name_is_whitespace_too():
    """amuletQuarraScript line 41 of Morrowind.esm: `Player->PositionCell, 2077.101, ...` - the comma
    behind the name is dropped, so the four floats are the four 'f' of "ffffczz"."""
    r = mwscript.parse_script_source('Begin T\n Player->PositionCell, 2077.101, -785.586, -752, 270, '
                                     '"Druscashti, Upper Level"\nEnd T')
    assert r.ok, r.errors
    assert [arg_value(a) for a in r.body[0]["args"]] == [2077.101, -785.586, -752, 270,
                                                         "Druscashti, Upper Level"]


def test_a_comma_inside_a_cell_name_stays_inside_the_string():
    """StrongholdWifeTeleport line 4 of Morrowind.esm: the commas of the cell name are inside the
    quotes, so they belong to the name token of scanner.cpp:319-388, not to the argument list."""
    r = mwscript.parse_script_source('Begin T\n "aryni orethi"->PositionCell 100 310 -940 260 '
                                     '"Indarys Manor, Raram\'s House"\nEnd T')
    assert r.ok, r.errors
    args = r.body[0]["args"]
    assert [arg_value(a) for a in args[:4]] == [100, 310, -940, 260]
    assert args[4]["kind"] == "id" and args[4]["value"] == "Indarys Manor, Raram's House"


def test_a_minus_between_two_numbers_starts_the_next_argument():
    """CharGenWalkNPC line 40 and GlobalFixNPCs line 4 of Morrowind.esm. exprparser.cpp:559-567 ends
    an argument at '+' and '-' when no '(' is open, so `AITravel -26 -660 -750 0` is four arguments -
    not `-26 - 660` as one."""
    r = mwscript.parse_script_source("Begin T\n AITravel -26 -660 -750 0\nEnd T")
    assert r.ok, r.errors
    assert [arg_value(a) for a in r.body[0]["args"]] == [-26, -660, -750, 0]
    r = mwscript.parse_script_source('Begin T\n "sharn gra-muzgob"->position 488 -1676 -727 0\nEnd T')
    assert r.ok, r.errors
    assert [arg_value(a) for a in r.body[0]["args"]] == [488, -1676, -727, 0]


def test_a_comma_separated_travel_line_is_three_arguments():
    """lookoutScript line 51 of Morrowind.esm: `Fargoth->AiTravel -11468.595,-71511.531,173.728`;
    aitravel is "fff/lx", so the optional float and the optional discarded name stay empty."""
    r = mwscript.parse_script_source("Begin T\n Fargoth->AiTravel -11468.595,-71511.531,173.728\nEnd T")
    assert r.ok, r.errors
    assert r.body[0]["explicit"] == "Fargoth"
    assert [arg_value(a) for a in r.body[0]["args"]] == [-11468.595, -71511.531, 173.728]


def test_mult_and_div_continue_an_argument_but_plus_and_minus_do_not():
    """exprparser.cpp:549-550 pushes '*' and '/' before the end-of-argument check of 561-567."""
    r = mwscript.parse_script_source("Begin T\n Position 1 * 2 3 4 5\nEnd T")
    assert r.ok, r.errors
    args = r.body[0]["args"]
    assert args[0]["kind"] == "binary" and args[0]["op"] == "mult"
    assert [arg_value(a) for a in args[1:]] == [3, 4, 5]
    r = mwscript.parse_script_source("Begin T\n Position 1 + 2 3 4 5\nEnd T")
    assert r.ok, r.errors
    args = r.body[0]["args"]
    assert [arg_value(a) for a in args[:4]] == [1, 2, 3, 4]
    assert args[4]["kind"] == "discarded"  # the 'z' of "ffffz"


def test_three_numbers_and_a_cell_name_is_still_an_error():
    """`PositionCell 61,-135,8 "cell"` gives positioncell ("ffffczz", extensions0.cpp:556) only three
    of its four floats: the quoted name becomes the fourth via the number fallback of
    exprparser.cpp:322-334 and the 'c' argument then hits the newline, which OpenMW's StringParser
    rejects too (no parseSpecial in stringparser.cpp, so parser.cpp:129-137 "Unexpected special
    token"). Vanilla never writes this form; the CharGen line above has four numbers."""
    r = mwscript.parse_script_source('Begin T\n PositionCell 61,-135,8 "cell"\nEnd T')
    assert not r.ok
    assert r.errors[0]["cause"] == "missing_argument"


def test_the_failures_are_named_the_way_openmw_words_them():
    assert mwscript.parse_script_source('Begin T\n Choice "a\' 1 "b" 2\nEnd T'
                                        ).errors[0]["cause"] == "incomplete_string"
    assert mwscript.parse_script_source("Begin T\n set x 1\nEnd T").errors[0]["cause"] == "missing_to"
    assert mwscript.parse_script_source("Begin T\n if ( a )\nEnd T").errors[0]["cause"] in (
        "unterminated_if", "end_of_file")
    # a name that is neither a local, a global nor an id, where a statement is expected
    r = mwscript.parse_script_source("Begin T\n frobnicate 1\nEnd T",
                                     context=mwscript.Context(ids=set(), globals_=set()))
    assert r.errors[0]["cause"] == "unexpected_name"


def test_the_warnings_openmw_only_logs():
    r = mwscript.parse_script_source("Begin T\n short x\n short x\n set unknown_thing to 1\nEnd T",
                                     context=mwscript.Context(ids=set(), globals_=set()))
    causes = {w["cause"] for w in r.warnings}
    assert "unknown_variable" in causes
    assert r.ok


# --------------------------------------------------------------------------- the tree dump


def test_the_dump_is_one_line_per_node_with_the_children_indented():
    """The canonical text Data/MwScript.cpp writes too (MwScript::DumpTree): the whole-ESM check of
    Tests/MwScriptTest.cpp compares the two parsers with it."""
    r = mwscript.parse_script_source(
        "Begin T\n short i\n if (i == 0)\n  Journal \"MS_FargothRing\" 100\n elseif i == 1\n"
        "  AddTopic \"Ring\"\n else\n  set i to i + 1\n endif\nEnd T")
    assert r.ok, r.errors
    assert mwscript.dump_tree(r.body) == (
        "declare type=short name=i line=2\n"
        "if line=3\n"
        "  clause implied=0\n"
        "    test group explicit=\"\" line=3\n"
        "      expr binary op=cmp_eq line=3\n"
        "        left variable name=i line=3\n"
        "        right int value=0 line=3\n"
        "    body instruction name=journal explicit=\"\" line=4\n"
        "      arg id value=MS_FargothRing\n"
        "      arg int value=100 line=4\n"
        "  clause implied=0\n"
        "    test binary op=cmp_eq line=5\n"
        "      left variable name=i line=5\n"
        "      right int value=1 line=5\n"
        "    body instruction name=addtopic explicit=\"\" line=6\n"
        "      arg string value=Ring\n"
        "  else set line=8\n"
        "    target variable name=i\n"
        "    value binary op=plus line=8\n"
        "      left variable name=i line=8\n"
        "      right int value=1 line=8")
    # a float keeps the shortest text that reads back as the same double, and a name with a space is quoted
    assert mwscript.dump_tree(mwscript.parse_script_source(
        "Begin T\n set x to 2.50\n Move \"a b\" 1\nEnd T").body) == (
        "set line=2\n"
        "  target variable name=x\n"
        "  value float value=2.5 line=2\n"
        "instruction name=move explicit=\"\" line=3\n"
        "  arg id value=\"a b\"\n"
        "  arg int value=1 line=3")
    assert mwscript.dump_tree([]) == ""
    assert len(mwscript.dump_hash(r.body)) == 40


@pytest.mark.data
def test_the_parse_report_of_the_esm_is_written(data_dir):
    """runtime/cache/reports/mwscript_parse.json: the number of result scripts of Morrowind.esm, the one
    that fails and the hash of every dump. Tests/MwScriptTest.cpp reads this file and parses the same
    scripts in C++; the ue check of scripts/checks.py writes it before the UE tests run."""
    out = mwscript.REPO_REPORT / "mwscript_parse.json"
    report = mwscript.write_parse_report(data_dir / "Morrowind.esm", out)
    assert report["esm"] == "Morrowind.esm"
    assert report["scripts"] == 12799 and report["parsed"] == 12798
    assert len(report["rows"]) == report["scripts"]
    # the INAM index of an INFO is only unique inside its topic, so the row key adds the topic and the repeat
    assert len({row["key"] for row in report["rows"]}) == report["scripts"]
    failed = [row for row in report["rows"] if not row["parsed"]]
    assert [row["cause"] for row in failed] == ["incomplete_string"]
    assert all(len(row["hash"]) == 40 for row in report["rows"])
    # the dump of a script that failed is empty, and the ring quest's reply is one of the parsed ones
    assert out.is_file()
    assert json.loads(out.read_text(encoding="utf-8"))["parsed"] == 12798


# --------------------------------------------------------------------------- real scripts


@pytest.mark.data
def test_a_local_object_script_with_onactivate_parses(data_dir):
    """Bed_Standard: the script of an activable bed in the cells of Seyda Neen."""
    from mwscript_survey import collect_file

    collected = collect_file(data_dir / "Morrowind.esm")
    script = collected["scripts"]["bed_standard"]
    assert "OnActivate" in script["text"]
    result = mwscript.parse_script_source(script["text"], name=script["id"])
    assert result.ok, result.errors
    assert result.name == "Bed_Standard"
    assert kinds(result.body) == ["if"]
    assert result.functions == ["menumode", "onactivate", "showrestmenu"]


@pytest.mark.data
def test_a_bigger_local_script_of_the_scene_parses(data_dir):
    """CharGenClassNPC: the class-maker on the dock of Seyda Neen - elseif chain, MessageBox,
    Say, an explicit reference to another object and a member of one."""
    from mwscript_survey import collect_file

    collected = collect_file(data_dir / "Morrowind.esm")
    script = collected["scripts"]["chargenclassnpc"]
    result = mwscript.parse_script_source(script["text"], name=script["id"])
    assert result.ok, result.errors[:2]
    assert result.locals == ["state", "nolore", "timer"]
    assert "onactivate" in result.functions
    assert any(node.get("kind") == "messagebox" for node in mwscript.walk(result.body))
    assert "activate" in result.functions and "startscript" in result.functions
    members = [node for node in mwscript.walk(result.body) if node.get("kind") == "member"]
    assert any(node["id"] == "CharGen Captain" for node in members)


@pytest.mark.data
def test_the_result_script_that_ends_the_ring_quest(data_dir):
    """The reply of Fargoth when the ring is brought back: Journal, AddItem, RemoveItem and
    ModDisposition - the whole of stage 5 in five lines."""
    from mwscript_survey import collect_file

    collected = collect_file(data_dir / "Morrowind.esm")
    infos = [i for i in collected["infos"]
             if i["topic"].lower() == "ring" and i["speaker"].lower() == "fargoth"
             and "MS_FargothRing 100" in i["script"]]
    assert len(infos) == 1, infos
    text = infos[0]["script"]
    result = mwscript.parse_script_source(text, name="ring", end=False)
    assert result.ok, result.errors
    assert kinds(result.body) == ["instruction", "instruction", "instruction", "set",
                                  "instruction", "instruction"]
    assert result.functions == ["journal", "additem", "removeitem", "moddisposition",
                                "moddisposition"]
    journal = result.body[0]
    assert journal["args"][0]["value"] == "MS_FargothRing" and journal["args"][1]["value"] == 100
    assert result.body[2]["explicit"] == "player"
    assert result.body[5]["explicit"] == "arrille"
    # the Set writes a local of the script of Fargoth himself (LocalState, attached to the NPC_):
    # without it the name is not a variable, which is what DialogueManager::compile avoids by handing
    # the locals of the actor to the parser of a result script
    assert {"cause": "unknown_variable", "line": 4, "text": "state"} in \
        mwscript.parse_script_source(text, name="ring", end=False,
                                     context=mwscript.Context(ids=set(), globals_=set())).warnings
    local_state = collected["scripts"]["localstate"]
    assert local_state["locals"] == ["state"]
    strict = mwscript.Context(ids=set(), globals_=set())
    result = mwscript.parse_script_source(text, name="ring", end=False, context=strict,
                                          locals_=local_state["locals"])
    assert result.ok and not [w for w in result.warnings if w["cause"] == "unknown_variable"]


@pytest.mark.data
def test_the_parser_takes_the_scripts_of_the_files(data_dir):
    """The number the stage 5 spec is sized against: nearly every script of the three ESMs parses."""
    from mwscript_survey import survey

    out = survey(["Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"], data_dir)
    totals = out["all"]["totals"]
    assert totals["scripts"] > 18000
    assert totals["parsed"] > 0.99 * totals["scripts"]
    stage5 = out["all"]["stage5_functions"]
    for name in ("journal", "getjournalindex", "additem", "removeitem", "addtopic",
                 "moddisposition", "onactivate"):
        assert stage5[name] > 0, name
    scene = out["scene"]
    assert scene["scripts"] > 100 and scene["parsed"] >= scene["scripts"] - 5


@pytest.mark.data
def test_the_scene_subset_of_the_survey(data_dir):
    """The scripts of the scene: the objects placed in the cells of Seyda Neen and the replies that
    write the journal of the ring quest of Fargoth."""
    from mwscript_survey import collect_file, scene_report

    collected = collect_file(data_dir / "Morrowind.esm")
    scene = scene_report(collected, mwscript.Context(ids=set()))
    assert scene["cells"]["exterior"] == {"seyda neen": [-2, -10]}  # the one exterior cell of the scene
    assert any(name.startswith("seyda neen, ") for name in scene["cells"]["interiors"])
    assert scene["objects"]["refs_in_scene_cells"] > 400
    assert scene["objects"]["missing_names"] == []
    assert scene["scripts"] > 100 and scene["parsed"] > 90
    assert scene["quest_journal"]["topic"] == "MS_FargothRing"
    assert scene["quest_journal"]["journal_indexes"] == [10, 100]
    assert "journal" in scene["functions"] and "onactivate" in scene["functions"]


@pytest.mark.data
def test_the_reports_are_written(tmp_path, data_dir):
    """The two report files of the survey: the JSON with the numbers and the text with the same."""
    from mwscript_survey import survey, write_text

    out = survey(["Morrowind.esm"], data_dir)
    (tmp_path / "mwscript_survey.json").write_text(json.dumps(out, default=sorted), encoding="utf-8")
    write_text(out, tmp_path / "mwscript_survey.txt")
    text = (tmp_path / "mwscript_survey.txt").read_text(encoding="utf-8")
    assert "MWScript survey" in text and "Seyda Neen" in text
    assert json.loads((tmp_path / "mwscript_survey.json").read_text(
        encoding="utf-8"))["all"]["totals"]["scripts"] > 13000
