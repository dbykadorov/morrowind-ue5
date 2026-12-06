"""The topic links of dialogue and journal text (roadmap stages 4 and 6).

The KeywordSearch is the one of keywordsearch.hpp, the @...# markup is the loop of dialogue.cpp and
journalviewmodel.cpp, and the % variables are those of components/interpreter/defines.cpp. The data tests walk
Morrowind.esm and check the numbers of runtime/cache/reports/hypertext_survey.json: what Fargoth says to a
fresh player, and what the two MS_FargothRing journal entries look like once the topics are linked.
"""
import pytest

import dialogue
import hypertext
from hypertext import PSEUDO_ASTERISK, KeywordError, KeywordSearch, TextVariables


def search(*keywords):
    """A search over the given keywords, seeded in the order given (the C++ seeds them sorted)."""
    out = KeywordSearch()
    out.seed_all(keywords)
    return out


def topics_of(search_, text):
    return [text[m.begin:m.end] for m in search_.highlight(text)]


def runs_of(runs):
    """The runs as (kind, text) pairs, the way a test reads them."""
    return [(run.kind, run.text) for run in runs]


# --------------------------------------------------------------------------- KeywordSearch


def test_a_topic_is_found_wherever_it_appears():
    found = search("ring").highlight("my ring.")
    assert [(m.begin, m.end) for m in found] == [(3, 7)]


def test_the_longer_topic_wins_an_overlap():
    """Two keywords share the text "door handle": the whole one is the link."""
    search_ = search(*sorted(["door", "door handle"]))
    text = "open the door handle"
    assert topics_of(search_, text) == ["door handle"]


def test_the_longer_topic_wins_even_when_it_starts_later():
    """The overlap loop takes the longest match of a cluster, not the first one."""
    search_ = search(*sorted(["ate", "gate"]))
    assert topics_of(search_, "the gate") == ["gate"]


def test_a_topic_inside_a_word_is_a_match_too():
    """KeywordSearch knows no word boundary; the windows decide what a topic looks like."""
    assert topics_of(search("ring"), "wringing") == ["ring"]


def test_the_compare_ignores_case_but_only_for_a_to_z():
    assert topics_of(search("Ring"), "a RING and a ring") == ["RING", "ring"]
    # Misc::StringUtils::toLower leaves anything outside A-Z alone.
    assert topics_of(search("élf"), "an Élf") == []


def test_a_keyword_that_is_a_prefix_of_another_is_still_found():
    """seed_impl pushes the shorter keyword deeper; both stay in the trie."""
    search_ = search("argonian", "argonians")
    text = "the argonian and the argonians"
    assert topics_of(search_, text) == ["argonian", "argonians"]


def test_seeding_the_same_keyword_twice_raises():
    search_ = search("ring")
    with pytest.raises(KeywordError):
        search_.seed("ring", "ring")


def test_normalized_duplicate_keeps_first_value_and_matches_at_end():
    """Seeding a keyword that normalizes to one already registered raises; the first value stays."""
    search_ = KeywordSearch()
    search_.seed('x', 'first')
    with pytest.raises(KeywordError):
        search_.seed('X', 'second')
    assert search_.contains_keyword('X') == (True, 'first')
    assert [(m.begin, m.end, m.value) for m in search_.highlight('before x')] == [(7, 8, 'first')]


def test_contains_keyword_matches_ascii_case_insensitively():
    search_ = search("ring")
    assert search_.contains_keyword("RING") == (True, "ring")
    assert search_.contains_keyword("rin") == (False, None)
    assert search_.contains_keyword("rings") == (False, None)
    assert search_.contains_keyword("") == (False, None)


def test_contains_keyword_finds_a_keyword_pushed_deeper():
    search_ = search("argonian", "argonians")
    assert search_.contains_keyword("Argonian")[0]
    assert search_.contains_keyword("Argonians")[0]


def test_the_store_search_holds_every_dialogue_id_lower_cased():
    """Store<ESM::Dialogue>::getDialogIdKeywordSearch seeds the ids of the store, not their case."""
    store = dialogue.DialogueStore()
    store.dialogues["ring"] = {"id": "Ring", "type": 0, "type_name": "topic", "deleted": False, "infos": []}
    store.order.append("ring")
    search_ = hypertext.store_keyword_search(store)
    assert search_.contains_keyword("ring") == (True, 0)
    assert search_.highlight("my RING")[0].value == 0


# --------------------------------------------------------------------------- the @...# markup


def test_strip_topic_markup_removes_the_markers():
    text, spans_ = hypertext.strip_topic_markup("take @ring# please")
    assert text == "take ring please"
    assert [(s.display, s.begin, s.end, s.topic) for s in spans_] == [("ring", 5, 9, "ring")]


def test_strip_topic_markup_cuts_the_trailing_asterisks_from_the_display_only():
    text, spans_ = hypertext.strip_topic_markup("@ring" + PSEUDO_ASTERISK + "#")
    assert text == "ring"
    assert spans_[0].display == "ring"
    assert spans_[0].topic == "ring*"


def test_strip_topic_markup_keeps_the_asterisks_that_are_not_at_the_end():
    text, spans_ = hypertext.strip_topic_markup("@a*b#")
    assert text == "a*b"
    assert spans_[0].display == "a*b"


def test_strip_topic_markup_leaves_an_at_without_a_hash_behind_it_alone():
    text, spans_ = hypertext.strip_topic_markup("a @b c")
    assert (text, spans_) == ("a @b c", [])


def test_strip_topic_markup_leaves_a_hash_before_the_first_at_alone():
    text, spans_ = hypertext.strip_topic_markup("a#b@c#")
    assert text == "a#bc"
    assert [(s.begin, s.end) for s in spans_] == [(3, 4)]


def test_strip_topic_markup_keeps_an_at_inside_the_topic():
    text, spans_ = hypertext.strip_topic_markup('@a@b# tail#')
    assert text == 'a@b tail#'
    assert [(s.display, s.begin, s.end, s.topic) for s in spans_] == [('a@b', 0, 3, 'a@b')]


def test_strip_topic_markup_preserves_adjacent_spans():
    text, spans_ = hypertext.strip_topic_markup("@a#@b#")
    assert text == "ab"
    assert [(s.begin, s.end) for s in spans_] == [(0, 1), (1, 2)]


# --------------------------------------------------------------------------- the runs of a reply


def test_dialogue_runs_links_only_the_offered_topics():
    runs = hypertext.dialogue_runs("my ring and my sword", ["ring"])
    assert runs_of(runs) == [("plain", "my "), ("keyword", "ring"), ("plain", " and my sword")]
    assert runs[1].topic == "ring"


def test_the_link_keeps_the_case_the_topic_was_offered_with():
    runs = hypertext.dialogue_runs("my RING", ["Ring"])
    assert runs_of(runs) == [("plain", "my "), ("keyword", "RING")]
    assert runs[1].topic == "Ring"


def test_a_reply_with_nothing_to_link_is_one_plain_run():
    assert runs_of(hypertext.dialogue_runs("hello there", ["ring"])) == [("plain", "hello there")]


def test_the_markup_of_a_reply_is_taken_out_even_when_the_topic_is_not_offered():
    runs = hypertext.dialogue_runs("take @secret# please", ["ring"])
    assert runs_of(runs) == [("plain", "take secret please")]


def test_the_text_of_a_markup_span_is_searched_for_topics_again():
    """Without a translation the window throws the @ and # away and highlights the result."""
    runs = hypertext.dialogue_runs("take @my ring# please", ["ring"])
    assert runs_of(runs) == [("plain", "take my "), ("keyword", "ring"), ("plain", " please")]


def test_an_explicit_span_is_a_link_only_with_a_translation_loaded():
    runs = hypertext.dialogue_runs("take @ring# please", ["ring"], has_translation=True)
    assert runs_of(runs) == [("plain", "take "), ("explicit", "ring"), ("plain", " please")]
    assert runs[1].topic == "ring"


def test_an_explicit_span_of_an_unoffered_topic_is_no_link_with_a_translation():
    runs = hypertext.dialogue_runs("take @secret# please", ["ring"], has_translation=True)
    assert runs_of(runs) == [("plain", "take secret please")]


def test_the_pseudo_asterisks_of_a_span_become_asterisks_and_then_go_away():
    """The span names the starred form of the topic; its text is shown without the stars."""
    runs = hypertext.dialogue_runs("@ring" + PSEUDO_ASTERISK + PSEUDO_ASTERISK + "#", ["ring**"],
                                   has_translation=True)
    assert runs_of(runs) == [("explicit", "ring")]
    assert runs[0].topic == "ring**"
    # Offer the plain name instead and the starred span is no explicit link; the stripped text is searched.
    assert runs_of(hypertext.dialogue_runs("@ring" + PSEUDO_ASTERISK + "#", ["ring"],
                                           has_translation=True)) == [("keyword", "ring")]


# --------------------------------------------------------------------------- the runs of a journal entry


def test_the_journal_links_a_logged_topic_it_finds_in_the_markup():
    runs = hypertext.journal_runs("found @Ring# today", ["ring"], has_translation=True)
    assert runs_of(runs) == [("plain", "found "), ("explicit", "Ring"), ("plain", " today")]
    assert runs[1].topic == "ring"


def test_the_journal_leaves_markup_that_names_no_logged_topic_as_text():
    runs = hypertext.journal_runs("found @secret# today", ["ring"], has_translation=True)
    assert runs_of(runs) == [("plain", "found secret today")]


def test_the_journal_links_a_logged_topic_it_finds_in_the_text():
    runs = hypertext.journal_runs("I want my ring back", ["ring"])
    assert runs_of(runs) == [("plain", "I want my "), ("keyword", "ring"), ("plain", " back")]


# --------------------------------------------------------------------------- the tokens of a text


def test_parse_hyper_text_cuts_the_text_at_the_spans_it_finds():
    search_ = search("ring")
    assert hypertext.parse_hyper_text("my @ring# and a ring", search_) == [("ring", "explicit"),
                                                                          ("ring", "keyword")]


def test_parse_hyper_text_keeps_the_plain_text_of_a_run_it_finds_nothing_in():
    assert hypertext.parse_hyper_text("nothing here", search("ring")) == []


def test_topic_ids_from_text_turns_pseudo_asterisks_into_asterisks():
    text = "@ring" + PSEUDO_ASTERISK + "#"
    assert hypertext.topic_ids_from_text(text, search("ring")) == ["ring*"]


def test_topic_ids_from_text_lower_cases_every_token():
    assert hypertext.topic_ids_from_text("@RING# and a Ring", search("ring")) == ["ring", "ring"]


def test_topic_ids_from_text_keeps_an_at_that_has_no_hash_in_the_plain_text():
    """parseHyperText only cuts at a `@` that has a `#` behind it; the rest goes to the keyword search."""
    assert hypertext.topic_ids_from_text("a @ring and a ring", search("ring")) == ["ring", "ring"]


# --------------------------------------------------------------------------- the text variables


def test_fix_defines_replaces_the_player_variables():
    assert hypertext.fix_defines("Hello %PCName") == "Hello Terun Marbrus"
    assert hypertext.fix_defines("%PCRace from %Cell") == "Dark Elf from Seyda Neen, Census Office"
    assert hypertext.fix_defines("%PcCrimeLevel gold") == "0 gold"


def test_fix_defines_replaces_the_actor_variables_in_a_reply():
    assert hypertext.fix_defines("%name the %race %class") == "Fargoth the Wood Elf Commoner"


def test_outside_a_reply_the_actor_variables_become_the_players_or_nothing():
    """The else branch of fixDefinesReal: class, race and name name the player; the ranks name nothing."""
    assert hypertext.fix_defines("%name the %race %class", dialogue_text=False) == ("Terun Marbrus the "
                                                                                    "Dark Elf Rogue")
    assert hypertext.fix_defines("rank %Rank and %PCRank", dialogue_text=False) == "rank  and "


def test_a_variable_whose_getter_throws_is_dropped_from_the_text():
    """Fargoth is in no faction: getNPCRank and getPCRank throw after the name was already matched."""
    assert hypertext.fix_defines("rank %Rank of %PCRank here") == "rank  of  here"


def test_an_unknown_variable_is_left_in_the_text():
    assert hypertext.fix_defines("100% done") == "100% done"
    assert hypertext.fix_defines("%foo bar") == "%foo bar"


def test_a_variable_name_matches_by_prefix():
    assert hypertext.fix_defines("%racecar") == "Wood Elfcar"


def test_the_longer_variable_name_wins():
    values = TextVariables(pcrank="Initiate", pcnextrank="Adept")
    assert hypertext.fix_defines("%NextPcRank", values) == "Adept"
    assert hypertext.fix_defines("%PcRank", values) == "Initiate"
    assert hypertext.fix_defines("%PcRanks", values) == "Initiates"


def test_a_double_percent_is_not_a_variable():
    """The character behind an unmatched % is not looked at: fixDefinesReal moves past it."""
    assert hypertext.fix_defines("%%pcname") == "%%pcname"


def test_a_caret_escapes_a_variable_too():
    assert hypertext.fix_defines("^pcname") == "Terun Marbrus"


def test_a_global_variable_name_is_matched_against_the_lower_cased_text():
    """check() compares the global name as it is with the lower-cased text, so only lower names match."""
    assert hypertext.fix_defines("%myglob here", globals_={"myglob": "42"}) == "42 here"
    assert hypertext.fix_defines("%MyGlob here", globals_={"MyGlob": "42"}) == "%MyGlob here"


def test_a_builtin_wins_over_a_global_of_the_same_name():
    assert hypertext.fix_defines("%cell", globals_={"cell": "elsewhere"}) == "Seyda Neen, Census Office"


def test_the_variable_names_are_the_order_of_the_if_chain():
    """The chain tries the longer name first; the same chain runs outside a reply."""
    names = list(hypertext.VARIABLE_NAMES)
    assert names.index("nextpcrank") < names.index("pcrank")
    assert names.index("pcnextrank") < names.index("pcrank")
    assert names.index("pcclass") < names.index("class")
    assert names.index("pcrace") < names.index("race")
    assert names.index("pcname") < names.index("name")
    assert hypertext.variable_names() == tuple(names)
    assert set(hypertext.VARIABLES_MESSAGEBOX) == {"faction", "nextpcrank", "pcnextrank", "pcrank", "rank",
                                                   "class", "race", "name"}


def test_scan_variables_names_every_variable_of_a_text():
    assert hypertext.scan_variables("%PCName and %Rank and %foo") == [("pcname", "%PCName"),
                                                                     ("rank", "%Rank"), (None, "%")]


# --------------------------------------------------------------------------- the data of Morrowind.esm


@pytest.fixture(scope="module")
def morrowind(data_dir):
    return dialogue.DialogueStore.from_esm(data_dir / "Morrowind.esm")


@pytest.fixture(scope="module")
def scene(data_dir):
    store = dialogue.DialogueStore.from_esm(data_dir / "Morrowind.esm")
    return hypertext.first_scene(store, data_dir, ["Morrowind.esm"])


@pytest.mark.data
def test_no_info_text_of_morrowind_uses_the_at_markup(morrowind):
    """The @...# markup is what a translation writes; the English INFOs hold plain topic names."""
    infos = [row for key in morrowind.order for row in morrowind.dialogues[key]["infos"]]
    row = hypertext.text_counts(infos)
    assert row["infos"] == 23693
    assert row["with_at"] == 0
    assert row["with_hash"] == 0
    assert row["with_markup"] == 0
    assert row["with_caret"] == 0
    assert row["with_pseudo_asterisk"] == 0


@pytest.mark.data
def test_the_variable_counts_of_morrowind_match_the_report(morrowind):
    infos = [row for key in morrowind.order for row in morrowind.dialogues[key]["infos"]]
    row = hypertext.text_counts(infos)
    assert row["with_variable"] == 2090
    assert row["variable_uses"] == 2506
    assert row["variables"] == {"pcname": 1475, "pcrank": 334, "name": 303, "faction": 118, "pcrace": 114,
                                "nextpcrank": 85, "rank": 24, "class": 21, "unknown": 13,
                                "pccrimelevel": 8, "pcnextrank": 4, "race": 4, "pcclass": 3}


@pytest.mark.data
def test_a_fresh_player_knows_only_the_ring_topic_after_the_greetings(scene):
    """Fargoth answers two topics; only "ring" is mentioned in what he says when the talk starts."""
    assert scene["first_greeting"] == "Greeting 5"
    assert scene["actor_topics"] == ["Bitter Coast region", "ring"]
    assert scene["known_topics"] == ["ring"]


@pytest.mark.data
def test_the_first_greeting_of_fargoth_links_the_ring_topic(scene):
    row = scene["greetings"][0]
    assert row["text"].endswith("I swear they took my ring.")
    assert row["mentioned"] == ["imperial", "ring"]
    runs = row["runs"]
    assert runs[-2] == {"text": "ring", "kind": "keyword", "topic": "ring"}
    assert runs[-1]["text"] == "."
    assert sum(1 for run in runs if run["kind"] != "plain") == 1


@pytest.mark.data
def test_the_variables_of_a_reply_are_replaced_before_it_is_laid_out(scene):
    again = [row for row in scene["greetings"] if "again" in row["text"]][0]
    assert again["text"] == "Hello again, %PCName. How can I help you?"
    assert again["substituted"] == "Hello again, Terun Marbrus. How can I help you?"


@pytest.mark.data
def test_the_two_fargoth_ring_journal_entries_link_the_ring_topic(scene):
    entries = scene["journal"]["entries"]
    assert [entry["index"] for entry in entries] == [10, 100]
    for entry in entries:
        # Nothing is logged as a topic yet, so the journal window alone would link nothing.
        assert all(run["kind"] == "plain" for run in entry["runs_no_logged_topic"])
        linked = [run for run in entry["runs_known_topics"] if run["kind"] != "plain"]
        assert [run["topic"] for run in linked] == ["ring"]
    assert [run["text"] for run in
            [r for r in entries[1]["runs_known_topics"] if r["kind"] != "plain"]] == ["Ring"]
