#!/usr/bin/env python3
"""Topic links and variable substitutions for dialogue and journal text."""
from __future__ import annotations

import json
import re
import sys
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import dialogue  # noqa: E402

# The character the Construction Set puts in front of a topic id in a translated link to mark the standard form;
# dialogue.cpp and journalviewmodel.cpp call it specialPseudoAsteriskCharacter.
PSEUDO_ASTERISK = "\x7f"


def to_lower(ch: str) -> str:
    """Misc::StringUtils::toLower: A-Z only, everything else (including non-ASCII) unchanged."""
    return ch.lower() if "A" <= ch <= "Z" else ch


def lower_case(text: str) -> str:
    """Misc::StringUtils::lowerCase."""
    return "".join(to_lower(ch) for ch in text)


def ci_equal(left: str, right: str) -> bool:
    """Misc::StringUtils::ciEqual: same length, every character equal after toLower."""
    return len(left) == len(right) and all(to_lower(a) == to_lower(b) for a, b in zip(left, right))


def ci_less(left: str, right: str) -> bool:
    """Misc::StringUtils::ciLess: the compare getAvailableTopics sorts its list with."""
    a, b = lower_case(left), lower_case(right)
    return a < b if a != b else left < right


def topic_standard_form(link: str) -> str:
    """TranslationDataStorage::topicStandardForm with no translation loaded: the link as it is.

    With a translation the Construction Set writes the standard form of a topic id in front of a pseudo
    asterisk; the C++ takes the part before the first such marker. Nothing to do without one.
    """
    return link


def remove_pseudo_asterisks(phrase: str) -> tuple:
    """HyperTextParser::removePseudoAsterisks: cut the trailing 127 characters, return (rest, count)."""
    count = len(phrase) - len(phrase.rstrip(PSEUDO_ASTERISK))
    return phrase[:len(phrase) - count], count


# --------------------------------------------------------------------------- KeywordSearch


class KeywordError(Exception):
    """A duplicate keyword was registered."""


@dataclass
class Match:
    """The half-open range and registered value of a keyword match."""
    begin: int
    end: int
    value: object


class KeywordSearch:
    def __init__(self):
        self._values = {}  # normalized key -> value
        # initial char -> unique keyword lengths, descending
        self._lengths_by_initial = {}

    def seed(self, keyword, value=None):
        key = lower_case(keyword)
        if not key:
            return
        if key in self._values:
            raise KeywordError('duplicate keyword inserted')
        self._values[key] = value
        initial = key[0]
        lengths = self._lengths_by_initial.setdefault(initial, [])
        length = len(key)
        if length not in lengths:
            lengths.append(length)
            lengths.sort(reverse=True)

    def seed_all(self, keywords, value=None):
        for keyword in keywords:
            self.seed(keyword, value if value is not None else keyword)

    def clear(self):
        self._values.clear()
        self._lengths_by_initial.clear()

    def contains_keyword(self, keyword):
        key = lower_case(keyword)
        if key in self._values:
            return True, self._values[key]
        return False, None

    def highlight(self, text):
        folded = lower_case(text)
        n = len(folded)
        occupied = bytearray(n)
        candidates = []
        for start in range(n):
            lengths = self._lengths_by_initial.get(folded[start])
            if not lengths:
                continue
            for length in lengths:  # descending
                end = start + length
                if end > n:
                    continue
                key = folded[start:end]
                if key in self._values:
                    candidates.append((start, end, self._values[key], length))
                    break  # longest key per start
        # accept disjoint ranges: descending length, ascending begin
        candidates.sort(key=lambda c: (-c[3], c[0]))
        accepted = []
        for start, end, value, _length in candidates:
            if any(occupied[i] for i in range(start, end)):
                continue
            for i in range(start, end):
                occupied[i] = 1
            accepted.append(Match(start, end, value))
        accepted.sort(key=lambda m: m.begin)
        return accepted


def store_keyword_search(store: dialogue.DialogueStore) -> KeywordSearch:
    """Store<ESM::Dialogue>::getDialogIdKeywordSearch: every dialogue id, lower-cased, sorted, value 0."""
    search = KeywordSearch()
    ids = sorted(lower_case(store.dialogues[key]["id"]) for key in store.dialogues)
    for keyword in ids:
        search.seed(keyword, 0)
    return search


# --------------------------------------------------------------------------- the @...# markup


@dataclass(frozen=True)
class MarkupSpan:
    """One `@topic#` span after the markup was taken out: where its text went and what it names."""
    display: str      # the span text, pseudo asterisks turned into * and trailing * removed
    begin: int        # index of the span in the text the markup was stripped from
    end: int
    topic: str        # topicStandardForm of the span text with the pseudo asterisks turned into *


def _source_runs(text):
    pos = 0
    n = len(text)
    while pos < n:
        at = text.find('@', pos)
        if at == -1:
            yield (False, text[pos:])
            return
        hash_ = text.find('#', at + 1)
        if hash_ == -1:
            yield (False, text[pos:])
            return
        if at > pos:
            yield (False, text[pos:at])
        yield (True, text[at + 1:hash_])
        pos = hash_ + 1


def strip_topic_markup(text):
    parts = []
    spans = []
    offset = 0
    for is_explicit, source_text in _source_runs(text):
        if is_explicit:
            display = source_text.replace(PSEUDO_ASTERISK, '*')
            topic = topic_standard_form(display)
            display = display.rstrip('*')
            begin = offset
            parts.append(display)
            offset += len(display)
            spans.append(MarkupSpan(display, begin, offset, topic))
        else:
            parts.append(source_text)
            offset += len(source_text)
    return ''.join(parts), spans


def parse_hyper_text(text, all_topics=None):
    result = []
    for is_explicit, source_text in _source_runs(text):
        if is_explicit:
            result.append((source_text, 'explicit'))
        else:
            result.extend(_keyword_tokens(source_text, all_topics))
    return result


# --------------------------------------------------------------------------- plain runs and topic links


@dataclass(frozen=True)
class Run:
    """One piece of the laid out text: plain, or a link to a topic id (None for an unlinked span)."""
    text: str
    kind: str          # "plain", "keyword" or "explicit"
    topic: str | None = None


def _seed_offered(topics) -> tuple:
    """updateTopicsPane: the search and the link map of the topics a window offers."""
    search = KeywordSearch()
    links: dict[str, str] = {}
    for topic in topics:
        key = lower_case(topic)
        if key in links:
            continue
        links[key] = topic
        search.seed(key, topic)
    return search, links


def _runs_from_ranges(text: str, ranges: list, kinds: list) -> list:
    runs = []
    position = 0
    for (begin, end), kind in zip(ranges, kinds):
        if position < begin:
            runs.append(Run(text[position:begin], "plain"))
        runs.append(Run(text[begin:end], kind[0], kind[1]))
        position = end
    if position < len(text):
        runs.append(Run(text[position:], "plain"))
    return runs


def _split(text: str, topics, *, journal: bool, has_translation: bool) -> list:
    """Response::write and visitSpans: strip the markup, then the explicit spans or the keyword matches."""
    search, links = _seed_offered(topics)
    text, spans = strip_topic_markup(text)

    explicit = []
    for span in spans:
        if journal:
            found, value = search.contains_keyword(span.topic)
        else:
            found, value = lower_case(span.topic) in links, links.get(lower_case(span.topic))
        if found:
            explicit.append((span, value))

    if explicit and has_translation:
        ranges = [(span.begin, span.end) for span, _ in explicit]
        kinds = [("explicit", value) for _, value in explicit]
        return _runs_from_ranges(text, ranges, kinds)

    matches = search.highlight(text)
    ranges = [(m.begin, m.end) for m in matches]
    kinds = [("keyword", m.value) for m in matches]
    return _runs_from_ranges(text, ranges, kinds)


def dialogue_runs(text: str, known_topics, has_translation: bool = False) -> list:
    """The reply of an actor: plain runs and topic links over the topics the window offers."""
    return _split(text, known_topics, journal=False, has_translation=has_translation)


def journal_runs(text: str, logged_topics, has_translation: bool = False) -> list:
    """A journal entry: plain runs and topic links over the topics that were logged."""
    return _split(text, logged_topics, journal=True, has_translation=has_translation)


def _keyword_tokens(text: str, all_topics: KeywordSearch | None) -> list:
    """HyperTextParser::tokenizeKeywords: one ImplicitKeyword token per match."""
    if all_topics is None:
        return []
    return [(text[match.begin:match.end], "keyword") for match in all_topics.highlight(text)]


def topic_ids_from_text(text: str, all_topics: KeywordSearch) -> list:
    """DialogueManager::parseTopicIdsFromText: the topic ids a text mentions, in the order of the tokens.

    Every token is lower-cased; an explicit link loses its trailing pseudo asterisks and gains that many `*`,
    then goes through topicStandardForm.
    """
    ids = []
    for raw, kind in parse_hyper_text(text, all_topics):
        topic_id = lower_case(raw)
        if kind == "explicit":
            topic_id, count = remove_pseudo_asterisks(topic_id)
            topic_id += "*" * count
            topic_id = topic_standard_form(topic_id)
        ids.append(topic_id)
    return ids


# --------------------------------------------------------------------------- the text variables

# fixDefinesReal: the names it tries, in the order of the if-chain, with what InterpreterContext puts there.
# scope is "both" (dialogue, message box and book), "dialogue" (only fixDefinesDialog) or "messagebox" (the
# name is matched outside dialogue and replaced by nothing, or by the player's value for class/race/name).
VARIABLES = (
    ("actionslideright", "both", "the key binding of #{sRight}"),
    ("actionreadymagic", "both", "the key binding of #{sReady_Magic}"),
    ("actionprevweapon", "both", "the key binding of #{sPrevWeapon}"),
    ("actionnextweapon", "both", "the key binding of #{sNextWeapon}"),
    ("actiontogglerun", "both", "the key binding of #{sAuto_Run}"),
    ("actionslideleft", "both", "the key binding of #{sLeft}"),
    ("actionreadyitem", "both", "the key binding of #{sReady_Weapon}"),
    ("actionprevspell", "both", "the key binding of #{sPrevSpell}"),
    ("actionnextspell", "both", "the key binding of #{sNextSpell}"),
    ("actionrestmenu", "both", "the key binding of #{sRestKey}"),
    ("actionmenumode", "both", "the key binding of #{sInventory}"),
    ("actionactivate", "both", "the key binding of #{sActivate}"),
    ("actionjournal", "both", "the key binding of #{sJournal}"),
    ("actionforward", "both", "the key binding of #{sForward}"),
    ("pccrimelevel", "both", "the bounty of the player (getPCBounty)"),
    ("actioncrouch", "both", "the key binding of #{sCrouch_Sneak}"),
    ("actionjump", "both", "the key binding of #{sJump}"),
    ("actionback", "both", "the key binding of #{sBack}"),
    ("actionuse", "both", "the key binding of #{sUse}"),
    ("actionrun", "both", "the key binding of #{sRun}"),
    ("pcclass", "both", "the name of the class record of the player (getPCClass)"),
    ("pcrace", "both", "the name of the race record of the player (getPCRace)"),
    ("pcname", "both", "the name field of the player NPC record (getPCName)"),
    ("cell", "both", "the name of the cell the player stands in (getCurrentCellName)"),
    ("faction", "dialogue", "the name of the faction record of the actor (getNPCFaction)"),
    ("nextpcrank", "dialogue", "the next rank of the actor's faction (getPCNextRank)"),
    ("pcnextrank", "dialogue", "the next rank of the actor's faction (getPCNextRank)"),
    ("pcrank", "dialogue", "the rank of the player in the faction of the actor (getPCRank)"),
    ("rank", "dialogue", "the rank of the actor in its faction (getNPCRank)"),
    ("class", "dialogue", "the name of the class record of the actor (getNPCClass)"),
    ("race", "dialogue", "the name of the race record of the actor (getNPCRace)"),
    ("name", "dialogue", "the name field of the actor record (getActorName)"),
)

# The names outside dialogue: matched, and replaced by nothing for the first five, by the player's value for
# the last three (the else branch of fixDefinesReal).
VARIABLES_MESSAGEBOX = {
    "faction": "", "nextpcrank": "", "pcnextrank": "", "pcrank": "", "rank": "",
    "class": "pcclass", "race": "pcrace", "name": "pcname",
}

# The names in the order of the if-chain. The order is the same inside and outside a reply: outside, the five
# rank and faction names are still matched, they are only replaced by nothing - and class, race and name by the
# player's values, which is what VARIABLES_MESSAGEBOX says.
VARIABLE_NAMES = tuple(name for name, _scope, _what in VARIABLES)


def variable_names() -> tuple:
    """The names fixDefinesReal tries, in the order of its if-chain (longer before shorter where they overlap)."""
    return VARIABLE_NAMES


# Fixed sample values for the first scene: the male Dark Elf of dialogue.first_scene_player talking to Fargoth,
# who has no faction. None is what a getter that throws leaves behind: the name is consumed and nothing is put
# in its place.
@dataclass(frozen=True)
class TextVariables:
    pcname: str = "Terun Marbrus"
    pcrace: str = "Dark Elf"
    pcclass: str = "Rogue"
    pccrimelevel: str = "0"
    cell: str = "Seyda Neen, Census Office"
    name: str = "Fargoth"
    race: str = "Wood Elf"
    class_name: str = "Commoner"
    faction: str | None = None      # getNPCFaction: the empty faction id of Fargoth finds no record
    rank: str | None = None         # getNPCRank throws: "NPC is not in a faction"
    pcrank: str | None = None       # getPCRank throws for the same reason
    nextpcrank: str | None = None
    pcnextrank: str | None = None
    actions: dict | None = None     # name -> the key binding the input manager reports

    def value(self, name: str):
        if name.startswith("action"):
            return (self.actions or {}).get(name)
        if name == "class":
            return self.class_name
        if name in ("nextpcrank", "pcnextrank"):
            return self.pcnextrank
        return getattr(self, name, None)


DEFAULT_VARIABLES = TextVariables()

# The longest global name the C++ is willing to look at on the first try (text.substr(i+1, 100)).
def _variable_tokens(text, globals_=None):
    builtins = '|'.join(re.escape(name) for name in sorted(VARIABLE_NAMES, key=len, reverse=True))
    global_keys = '|'.join(
        re.escape(key) for key in sorted((globals_ or {}).keys(), key=len, reverse=True) if key
    )
    if not global_keys:
        global_keys = '(?!)'
    return re.finditer(
        r'[%^](?:(?P<builtin>' + builtins + r')|(?P<global_key>' + global_keys + r')|[\s\S]?)',
        lower_case(text),
    )


def scan_variables(text):
    result = []
    for match in _variable_tokens(text):
        builtin = match.group('builtin')
        if builtin:
            result.append((builtin, text[match.start():match.end()]))
        else:
            result.append((None, text[match.start()]))
    return result


def fix_defines(text: str, values: TextVariables | None = None, dialogue_text: bool = True,
                globals_: dict | None = None) -> str:
    if values is None:
        values = DEFAULT_VARIABLES
    if globals_ is None:
        globals_ = {}
    parts = []
    pos = 0
    for m in _variable_tokens(text, globals_):
        parts.append(text[pos:m.start()])
        builtin = m.group('builtin')
        global_key = m.group('global_key')
        if builtin:
            key = builtin if dialogue_text else VARIABLES_MESSAGEBOX.get(builtin, builtin)
            result = values.value(key) if key else None
            if key and result is not None:
                parts.append(str(result))
        elif global_key:
            parts.append(str(globals_[global_key]))
        else:
            parts.append(text[m.start():m.end()])
        pos = m.end()
    parts.append(text[pos:])
    return ''.join(parts)


# --------------------------------------------------------------------------- the survey


def text_counts(infos: list) -> dict:
    """What the INFO texts of one file hold: markup, variables, pseudo asterisks."""
    variables = Counter()
    row = {
        "infos": len(infos),
        "texts": sum(1 for info in infos if info["text"]),
        "with_at": sum(1 for info in infos if "@" in info["text"]),
        "with_hash": sum(1 for info in infos if "#" in info["text"]),
        "with_markup": sum(1 for info in infos if "@" in info["text"] and "#" in info["text"]),
        "with_caret": sum(1 for info in infos if "^" in info["text"]),
        "with_variable": sum(1 for info in infos if "%" in info["text"] or "^" in info["text"]),
        "with_pseudo_asterisk": sum(1 for info in infos if PSEUDO_ASTERISK in info["text"]),
    }
    for info in infos:
        for name, _raw in scan_variables(info["text"]):
            variables[name if name else "unknown"] += 1
    row["variables"] = dict(variables.most_common())
    row["variable_uses"] = sum(variables.values())
    row["distinct_variables"] = len(variables)
    return row


def runs_rows(runs: list) -> list:
    """The runs of one text as the report writes them."""
    return [{"text": run.text, "kind": run.kind, "topic": run.topic} for run in runs]


def actor_known_topics(store: dialogue.DialogueStore, speaker: dialogue.Speaker,
                       player: dialogue.Player, state: dialogue.State | None = None) -> dict:
    """DialogueManager::updateActorKnownTopics: the topics of type Topic this actor can answer.

    The Python filter of dialogue.py does not model the "Info Refusal" fallback OpenMW uses when only the
    disposition fails, so a topic that fails on disposition alone is missing here.
    """
    state = state or dialogue.State()
    known = {}
    for topic in store.topics_of_type("topic"):
        infos, _skipped = dialogue.list_infos(topic, speaker, player, state,
                                              search_all=False, strict=True)
        if infos:
            known[lower_case(topic["id"])] = topic["id"]
    return known


def first_scene(store: dialogue.DialogueStore, data_dir, esm_names,
                actor_id: str = dialogue.FIRST_SCENE_ACTOR,
                journal_topic: str = dialogue.FIRST_SCENE_JOURNAL_TOPIC) -> dict:
    """The first scene: what a fresh player hears, what it makes known, and how the text is split."""
    brief = dialogue.read_npc_brief([Path(data_dir) / name for name in esm_names], actor_id)
    speaker = dialogue.Speaker.from_npc(brief, cell=dialogue.FIRST_SCENE_CELL)
    player = dialogue.first_scene_player()
    state = dialogue.State()

    all_topics = store_keyword_search(store)
    actor_known = actor_known_topics(store, speaker, player, state)

    rows = dialogue.greeting_rows(store, speaker, player, state, search_all=True, strict=True)
    heard = rows[0] if rows else None

    known: dict[str, str] = {}
    mentioned = {}
    for row in rows:
        # addTopicsFromText reads the text of the INFO before the variables are replaced, the window lays out
        # the text after they are: DialogueManager::startDialogue hands fixDefinesDialog to addResponse and the
        # raw info->mResponse to addTopicsFromText.
        ids = topic_ids_from_text(row["text"], all_topics)
        mentioned[row["id"]] = ids
        for topic_id in ids:
            if topic_id in actor_known:
                known[topic_id] = actor_known[topic_id]

    def laid_out(text: str) -> str:
        return fix_defines(text)

    out = {
        "actor": actor_id,
        "speaker": {"id": brief.get("id", ""), "name": brief.get("name", ""), "race": brief.get("race", ""),
                    "class": brief.get("class", ""), "faction": brief.get("faction", ""),
                    "disposition": speaker.disposition, "level": speaker.level},
        "player": {"race": player.race, "female": player.female, "cell": player.cell, "level": player.level},
        "actor_topic_count": len(actor_known),
        "actor_topics": sorted(actor_known.values()),
        "greetings": [{"topic": row["topic"], "info": row["id"], "disposition": row["disposition"],
                       "text": row["text"], "substituted": laid_out(row["text"]),
                       "mentioned": mentioned.get(row["id"], []),
                       "runs": runs_rows(dialogue_runs(laid_out(row["text"]), known.values()))}
                      for row in rows],
        "first_greeting": rows[0]["topic"] if rows else "",
        "known_topics": sorted(known),
        "known_topic_count": len(known),
    }

    journal = store.topic(journal_topic)
    entries = []
    if journal is not None:
        for info in journal["infos"]:
            text = fix_defines(info["text"])
            entries.append({
                "info": info["id"], "index": info["journal_index"], "text": text,
                "mentioned": topic_ids_from_text(text, all_topics),
                "runs_no_logged_topic": runs_rows(journal_runs(text, [])),
                "runs_known_topics": runs_rows(journal_runs(text, known.values())),
            })
    out["journal"] = {"topic": journal["id"] if journal else journal_topic, "entries": entries}
    return out


def survey(data_dir, esm_names, actor_id: str = dialogue.FIRST_SCENE_ACTOR,
           journal_topic: str = dialogue.FIRST_SCENE_JOURNAL_TOPIC) -> dict:
    """The survey of the report: the texts of every ESM and the split of the first scene."""
    out = {"files": {}}
    stores = {}
    for name in esm_names:
        path = Path(data_dir) / name
        if not path.is_file():
            continue
        store = dialogue.DialogueStore.from_esm(path)
        stores[name] = store
        infos = [info for key in store.order for info in store.dialogues[key]["infos"] if not info["deleted"]]
        out["files"][name] = text_counts(infos)

    base = stores.get(esm_names[0])
    if base is not None:
        out["first_scene"] = first_scene(base, data_dir, esm_names, actor_id, journal_topic)
    return out


def report_text(out: dict) -> str:
    """The survey as the txt report."""
    lines = ["hypertext survey", ""]
    for name, row in out.get("files", {}).items():
        lines.append(f"{name}: {row['infos']} INFOs, {row['texts']} with text")
        lines.append(f"  with @ {row['with_at']}, with # {row['with_hash']}, with @ and # {row['with_markup']},"
                     f" with ^ {row['with_caret']}, with a variable {row['with_variable']},"
                     f" with a pseudo asterisk {row['with_pseudo_asterisk']}")
        lines.append(f"  {row['variable_uses']} variable uses of {row['distinct_variables']} kinds:")
        for name_, count in row["variables"].items():
            lines.append(f"    %{name_}: {count}")
        lines.append("")

    scene = out.get("first_scene", {})
    if not scene:
        return "\n".join(lines) + "\n"
    speaker = scene["speaker"]
    player = scene["player"]
    lines.append(f"{scene['actor']} ({speaker['name']}, {speaker['race']} {speaker['class']},"
                 f" disposition {speaker['disposition']}) answers {scene['actor_topic_count']} topics for a "
                 f"{player['race']} {'female' if player['female'] else 'male'} in {player['cell']}: "
                 f"{', '.join(scene['actor_topics'])}")
    lines.append(f"the greeting the filter picks first: {scene['first_greeting']}")
    lines.append(f"topics a fresh player knows after the greetings: {scene['known_topic_count']}"
                 f" ({', '.join(scene['known_topics'])})")
    lines.append("")
    for row in scene["greetings"]:
        lines.append(f"[{row['topic']}] {row['info']} disp>={row['disposition']}: {row['text']}")
        if row["substituted"] != row["text"]:
            lines.append(f"  after the variables: {row['substituted']}")
        if row["mentioned"]:
            lines.append(f"  mentions: {', '.join(row['mentioned'])}")
        lines.append("  runs: " + " | ".join(
            (f"[{run['topic']}]" if run["kind"] != "plain" else "") + run["text"]
            + (f"[/{run['topic']}]" if run["kind"] != "plain" else "")
            for run in row["runs"]))
        lines.append("")
    journal = scene["journal"]
    lines.append(f"journal {journal['topic']}")
    for entry in journal["entries"]:
        lines.append(f"  {entry['index']} [{entry['info']}]: {entry['text']}")
        lines.append("    runs with no logged topic: " + "".join(
            f"[{run['topic']}]{run['text']}[/]" if run["kind"] != "plain" else run["text"]
            for run in entry["runs_no_logged_topic"]))
        lines.append("    runs with the known topics: " + "".join(
            f"[{run['topic']}]{run['text']}[/]" if run["kind"] != "plain" else run["text"]
            for run in entry["runs_known_topics"]))
    lines.append("")
    return "\n".join(lines) + "\n"


def main(argv: list) -> int:
    """The report of the ESMs of config/paths.json: <prefix>.json and <prefix>.txt."""
    from paths import load_paths, require_data_dir

    paths = load_paths()
    with open(paths.repo / "config" / "paths.json", encoding="utf-8") as f:
        esm_names = json.load(f).get("source_esms", [])
    data_dir = require_data_dir(paths)
    out = survey(data_dir, esm_names)
    prefix = Path(argv[1]) if len(argv) > 1 else paths.reports_dir / "hypertext_survey"
    prefix.parent.mkdir(parents=True, exist_ok=True)
    with open(prefix.with_suffix(".json"), "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, sort_keys=True)
    with open(prefix.with_suffix(".txt"), "w", encoding="utf-8") as f:
        f.write(report_text(out))
    print(f"{prefix.with_suffix('.json')} and {prefix.with_suffix('.txt')}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
