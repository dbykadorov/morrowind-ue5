"""The player's journal: the model of `MWDialogue::Journal` and the pages of the book window.

Reference (all read-only in `vendor/OpenMW-src`):

- `journalimp.cpp`   `Journal::addEntry`, `setJournalIndex`, `addTopic`, `getJournalIndex`, the quest and
                     topic containers, the `mJournal` list of stamped entries;
- `journalentry.cpp` `Entry::getText` (the INFO response with the %defines replaced),
                     `JournalEntry::idFromIndex`, `StampedJournalEntry::makeFromQuest` (the day, month and
                     day of the month of the clock at the moment of the entry);
- `quest.cpp`        `Quest::getName` (the QSTN INFO), `setIndex`, `isFinished`, `addEntry` (QSTF / QSTR);
- `topic.cpp`        `Topic::addEntry` (one entry per INFO id);
- `journalviewmodel.cpp` what the window shows: `visitJournalEntries` with `timestamp()`, `visitQuestNames`,
                     `visitTopicName(s)`, `visitTopicEntries`, and the topic links of a text;
- `mygui/openmw_journal.layout` the size of the book pages (see PAGE_WIDTH / PAGE_HEIGHT below).

Run from the repo root:
  python tools/tes3tool/journal.py                    # write runtime/cache/reports/journal_reference.json
  python tools/tes3tool/journal.py --out <path>       # another file
"""
from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass, field
from itertools import groupby
from pathlib import Path

import dialogue
import esm_reader
import fonts
import hypertext
import tooltips
import weather
from paths import load_paths

REPO = Path(__file__).resolve().parents[2]


class JournalError(Exception):
    """A journal operation the data does not support (an unknown topic, index or INFO id)."""


# --------------------------------------------------------------------------- the clock of an entry


@dataclass(frozen=True)
class GameDay:
    """The three globals `StampedJournalEntry::makeFromQuest` reads (journalentry.cpp:118-125).

    `day` is `dayspassed` (OpenMW starts a new game at 1: worldimp.cpp:473-474 "vanilla Morrowind does not
    define dayspassed ... but the addons start counting at 1"), `month` is 0-based (7 = Last Seed) and
    `day_of_month` is 1-based, the same pair `weather.advance_time` keeps (tools/tes3tool/weather.py:345-365).
    """
    day: int = 1
    month: int = 7       # Last Seed, the month a new game starts in
    day_of_month: int = 16

    @classmethod
    def from_time(cls, time: dict) -> "GameDay":
        """The stamp of a `weather.new_game_time` dict."""
        return cls(day=time["days_passed"], month=time["month"], day_of_month=time["day"])


# --------------------------------------------------------------------------- entries


@dataclass
class Entry:
    """`MWDialogue::Entry` (journalentry.hpp): the INFO it came from, its text, the speaking actor."""
    info_id: str
    text: str
    actor_name: str = ""


@dataclass
class JournalEntry(Entry):
    """`MWDialogue::JournalEntry`: an entry that knows its topic."""
    topic: str = ""


@dataclass
class StampedJournalEntry(JournalEntry):
    """`MWDialogue::StampedJournalEntry`: a quest entry with the day it was written."""
    day: int = 0
    month: int = 0
    day_of_month: int = 0


@dataclass
class Topic:
    """`MWDialogue::Topic`: one dialogue topic with the entries the journal keeps for it."""
    topic: str
    entries: list = field(default_factory=list)

    def add_entry(self, entry: JournalEntry) -> bool:
        """`Topic::addEntry` (topic.cpp:21-35): "bail out if we already have heard this"."""
        if entry.topic != self.topic:
            raise JournalError(f"topic does not match: {self.topic}")
        for kept in self.entries:
            if kept.info_id == entry.info_id:
                return False
        self.entries.append(entry)
        return False


@dataclass
class Quest(Topic):
    """`MWDialogue::Quest` (quest.cpp): a journal topic with an index and a finished flag."""
    index: int = 0
    finished: bool = False
    name: str = ""

    def set_index(self, index: int) -> None:
        """`Quest::setIndex` (quest.cpp:44-48): the index is set even with no entry for it."""
        self.index = index

    def add_entry(self, store: dialogue.DialogueStore, entry: JournalEntry) -> bool:
        row = _find_info(store, self.topic, entry.info_id)
        if row is None or row['journal_index'] == -1:
            raise JournalError(f'unknown journal entry for topic {self.topic}')
        self.index = max(self.index, row['journal_index'])
        if row['quest_status'] == 'finished':
            self.finished = True
        elif row['quest_status'] == 'restart':
            self.finished = False
        if not any(existing.info_id == entry.info_id for existing in self.entries):
            self.entries.append(entry)
        return row['quest_status'] == 'restart'


# --------------------------------------------------------------------------- the store side


def _find_info(store: dialogue.DialogueStore, topic_id: str, info_id: str) -> dict | None:
    """The INFO of a topic with this id (the loop of `Entry::Entry`, journalentry.cpp:19-42)."""
    for info in store.infos_of(topic_id):
        if str(info["id"]) == str(info_id):
            return info
    return None


def info_id_for_index(store: dialogue.DialogueStore, topic_id: str, index: int) -> str:
    """`JournalEntry::idFromIndex` (journalentry.cpp:80-94): the first INFO with that journal index."""
    for info in store.infos_of(topic_id):
        if info["journal_index"] == index:
            return str(info["id"])
    raise JournalError(f"unknown journal index {index} for topic {topic_id}")


def quest_name(store: dialogue.DialogueStore, topic_id: str) -> str:
    """`Quest::getName` (quest.cpp:26-38): the response of the QSTN INFO of the topic, else "".

    Morrowind.esm has no QSTN / QSTF / QSTR subrecords at all (0 INFOs with a quest status), so every quest
    of the base game has an empty name. `visitQuestNames` (journalviewmodel.cpp:217-220) then leaves the quest
    out of the quest book: "Unfortunately Morrowind.esm has no quest names, since the quest book was added
    with tribunal ... I'm assuming those are not supposed to appear in the quest book".
    """
    for info in store.infos_of(topic_id):
        if info["quest_status"] == "name":
            return info["text"]
    return ""


def entry_text(store: dialogue.DialogueStore, topic_id: str, info_id: str,
               values: hypertext.TextVariables | None = None, globals_: dict | None = None) -> str:
    """`Entry::getText`: the INFO response through `Interpreter::fixDefinesDialog` (journalentry.cpp:19-42)."""
    info = _find_info(store, topic_id, info_id)
    if info is None:
        raise JournalError(f"unknown info ID {info_id} for topic {topic_id}")
    return hypertext.fix_defines(info["text"], values, dialogue_text=True, globals_=globals_)


# --------------------------------------------------------------------------- the journal


class Journal:
    """`MWDialogue::Journal` (journalimp.cpp): the quests, the topics and the list of stamped entries."""

    def __init__(self, store: dialogue.DialogueStore):
        self.store = store
        self.entries: list[StampedJournalEntry] = []   # Journal::mJournal, in the order they were added
        self.quests: dict[str, Quest] = {}             # lower-case topic id -> Quest
        self.topics: dict[str, Topic] = {}             # lower-case topic id -> Topic (added by add_topic)

    # -- the order of the containers --------------------------------------------------
    #
    # `Journal::mQuests` and `mTopics` are `std::map<std::string, ...>` (journalimp.hpp:14-15) keyed by the
    # lower-cased topic id, so every walk over them - the quest list, the topic index, the keyword search that
    # makes the links of a text - happens in ascending order of that key. `ordered_quests` and `ordered_topics`
    # give the same order; Python compares strings by code point, which is the byte order of the ASCII/UTF-8
    # keys the map holds.

    def ordered_quests(self) -> list:
        return [self.quests[key] for key in sorted(self.quests)]

    def ordered_topics(self) -> list:
        return [self.topics[key] for key in sorted(self.topics)]

    # -- the containers ---------------------------------------------------------------

    def get_quest(self, topic_id: str) -> Quest:
        """`Journal::getQuest` (journalimp.cpp:23-36): create the quest when it is first mentioned."""
        key = topic_id.lower()
        quest = self.quests.get(key)
        if quest is None:
            quest = Quest(topic=self._topic_id(topic_id), name=quest_name(self.store, topic_id))
            self.quests[key] = quest
        return quest

    def get_topic(self, topic_id: str) -> Topic:
        """`Journal::getTopic` (journalimp.cpp:38-51)."""
        key = topic_id.lower()
        topic = self.topics.get(key)
        if topic is None:
            topic = Topic(topic=self._topic_id(topic_id))
            self.topics[key] = topic
        return topic

    def _topic_id(self, topic_id: str) -> str:
        """The id of the DIAL record, the way `Topic::Topic` takes it (topic.cpp:13-16)."""
        topic = self.store.topic(topic_id)
        return topic["id"] if topic else topic_id

    # -- writing ----------------------------------------------------------------------

    def add_entry(self, topic_id: str, index: int, actor_name: str = '', stamp: GameDay | None = None, values: hypertext.TextVariables | None = None) -> dict:
        info_id = info_id_for_index(self.store, topic_id, index)
        result = {'added': False, 'message': False, 'restarted': [], 'info_id': info_id}
        if any(e.topic.lower() == topic_id.lower() and e.info_id == info_id for e in self.entries):
            if self.get_journal_index(topic_id) < index:
                self.set_journal_index(topic_id, index)
                result['message'] = True
            return result
        if stamp is None:
            stamp = GameDay()
        entry = StampedJournalEntry(
            info_id=info_id,
            text=entry_text(self.store, topic_id, info_id, values),
            actor_name=actor_name,
            topic=self._topic_id(topic_id),
            day=stamp.day,
            month=stamp.month,
            day_of_month=stamp.day_of_month,
        )
        quest = self.get_quest(topic_id)
        if quest.add_entry(self.store, entry):
            for other in self.quests.values():
                if other is not quest and other.finished and hypertext.ci_equal(other.name, quest.name):
                    other.finished = False
                    result['restarted'].append(other.topic)
        if entry.text:
            self.entries.append(entry)
            result['added'] = True
            result['message'] = True
        return result

    def set_journal_index(self, topic_id: str, index: int) -> None:
        """`Journal::setJournalIndex` (journalimp.cpp:117-122)."""
        self.get_quest(topic_id).set_index(index)

    def get_journal_index(self, topic_id: str) -> int:
        """`Journal::getJournalIndex` (journalimp.cpp:143-151): 0 for a quest the journal never saw."""
        quest = self.quests.get(topic_id.lower())
        return quest.index if quest else 0

    def add_topic(self, topic_id: str, info_id: str, actor_name: str = "",
                  values: hypertext.TextVariables | None = None) -> bool:
        """`Journal::addTopic` (journalimp.cpp:124-131): the answer an actor gave is kept under the topic."""
        topic = self.get_topic(topic_id)
        entry = JournalEntry(info_id=str(info_id), text=entry_text(self.store, topic_id, info_id, values),
                             actor_name=actor_name, topic=topic.topic)
        return topic.add_entry(entry)

    def remove_last_topic_response(self, topic_id: str, actor_name: str) -> None:
        """`Journal::removeLastAddedTopicResponse` (journalimp.cpp:133-141)."""
        topic = self.get_topic(topic_id)
        for index in range(len(topic.entries) - 1, -1, -1):
            if topic.entries[index].actor_name == actor_name:
                del topic.entries[index]    # (++it).base() of the reverse loop: the entry that matched
                break
        if not topic.entries:
            self.topics.pop(topic_id.lower(), None)

    # -- reading ----------------------------------------------------------------------

    def logged_topics(self) -> list:
        """The topics `ensureKeyWordSearchLoaded` seeds (journalviewmodel.cpp:58-66): only `mTopics`, in the
        order of the map, which is the order the keyword search finds the links of a text in."""
        return [topic.topic for topic in self.ordered_topics()]


# --------------------------------------------------------------------------- what the book shows

# journalbooks.cpp:312-316 `createTypesetter` -> `BookTypesetter::create (240, 320)`: the size of one page of
# the journal book (the two MW_BookPage widgets of mygui/openmw_journal.layout:67-68 are 240x320 too).
PAGE_WIDTH = 240
PAGE_HEIGHT = 320
# journalbooks.cpp:228 and :265 - the topic index is its own typesetter, `BookTypesetter::create (92, 260)`, the
# size of the LeftTopicIndex / CenterTopicIndex / RightTopicIndex widgets of the layout (:75-77).
TOPIC_INDEX_WIDTH = 92
TOPIC_INDEX_HEIGHT = 260
# The air above a new section. `AddJournalEntry` and `AddTopicEntry` end every entry with `sectionBreak (30)`
# (journalbooks.cpp:85 and :110); `AddTopicName` and `AddQuestName` end a name with `sectionBreak ()`, whose
# margin is the default of the BookTypesetter interface - bookpage.hpp is not part of the vendored subset, so
# the number is the one portion 1 guessed and dialogue.cpp:174/:281/:624 use 9 for the same air.
ENTRY_BREAK = 30
SECTION_GAP = 9
# fontloader.cpp:199 `mFontHeight = clamp(getInt("font size", "GUI"), 12, 18)`, 16 in settings-default.cfg;
# bookpage.cpp:535 add_partial_text uses getWindowManager()->getFontHeight() as the height of a line.
LINE_HEIGHT = 16

# ESM::GameState::sMonthNameIds (components/esm3/gamestate.cpp, not vendored): the GMST of each month.
MONTH_GMST = ("sMonthMorningstar", "sMonthSunsdawn", "sMonthFirstseed", "sMonthRainshand",
              "sMonthSecondseed", "sMonthMidyear", "sMonthSunsheight", "sMonthLastseed",
              "sMonthHeartfire", "sMonthFrostfall", "sMonthSunsdusk", "sMonthEveningstar")


def month_name(gmsts: dict, month: int) -> str:
    """`World::getMonthName` (mwworld_worldimp.cpp:668-671) -> the sMonth... GMST of that month.

    `gmsts` is the case-insensitive map `tooltips.gmst_map` builds over `esm_reader.read_gmsts`.
    """
    return tooltips.gmst_text(gmsts, MONTH_GMST[month % 12])


def timestamp_text(entry: StampedJournalEntry, gmsts: dict) -> str:
    """`JournalViewModelImpl::JournalEntryImpl::timestamp` (journalviewmodel.cpp:249-266).

    `<day of month> <month name> (#{sDay} <dayspassed>)`, the tag replaced by MyGUI's LanguageManager
    (the same replacement `tooltips.resolve` does): "16 Last Seed (Day 1)".
    """
    day_word = tooltips.gmst_text(gmsts, "sDay")
    return f"{entry.day_of_month} {month_name(gmsts, entry.month)} ({day_word} {entry.day})"


def _body_runs(text: str, logged_topics: list) -> list:
    """`visitSpans` of a journal entry: the text with the logged topics as links (hypertext.journal_runs)."""
    runs = []
    for run in hypertext.journal_runs(text, logged_topics):
        runs.append({"text": run.text, "style": "link" if run.topic else "body", "link": run.topic})
    return runs


def _section(kind: str, runs: list, gap: int = SECTION_GAP, align: str = "left") -> dict:
    return {"kind": kind, "runs": runs, "gap": gap, "align": align}


def _body_runs(text: str, logged_topics: list) -> list:
    """`visitSpans` of an entry: the text with the logged topics as links (hypertext.journal_runs).

    Each piece is one `write()` call of the typesetter (AddSpan, journalbooks.cpp:26-45), so it also starts a
    new run there."""
    runs = []
    for run in hypertext.journal_runs(text, logged_topics):
        runs.append({"text": run.text, "style": "link" if run.topic else "body", "link": run.topic})
    return runs


def _entry_runs(entry, logged_topics: list) -> list:
    """The body of one entry: `AddEntry::operator()` (journalbooks.cpp:57-60), the text and its spans."""
    return _body_runs(entry.text, logged_topics)


def _journal_entry_section(entry, gmsts: dict, logged_topics: list, first: bool) -> dict:
    """`AddJournalEntry` (journalbooks.cpp:62-87): the date line in the header style, a line break, the body,
    and `sectionBreak (30)` under it. The 30 is the air above the *next* section, so the first entry of a book
    has no gap above it."""
    runs = [{"text": timestamp_text(entry, gmsts), "style": "header", "link": None},
            {"break": True}]    # typesetter->lineBreak (), journalbooks.cpp:75
    runs.extend(_entry_runs(entry, logged_topics))
    return _section("entry", runs, gap=0 if first else ENTRY_BREAK)


def journal_sections(journal: Journal, gmsts: dict, quest: str = "") -> list:
    """`visitJournalEntries` (journalviewmodel.cpp:269-295) written by `AddJournalEntry`: every entry, or those
    of one quest, each with its date line.

    OpenMW picks the quests whose *name* equals the quest of the page (journalviewmodel.cpp:271-285). A quest
    of Morrowind.esm has no name, so the id is accepted as well here - otherwise the quest page of the base
    game would be empty and portion 3 would have nothing to compare with.
    """
    logged = journal.logged_topics()
    if quest:
        wanted = [q for q in journal.ordered_quests()
                  if hypertext.ci_equal(q.name, quest) or hypertext.ci_equal(q.topic, quest)]
        info_ids = {e.info_id for q in wanted for e in q.entries}
        entries = [e for e in journal.entries if e.info_id in info_ids]
    else:
        entries = journal.entries
    return [_journal_entry_section(e, gmsts, logged, n == 0) for n, e in enumerate(entries)]


# journalbooks.cpp:232: the letters of the Latin index, `( A )` .. `( Z )`, each a link whose id is the letter.
INDEX_LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"


def topic_index_sections(journal: Journal) -> list:
    """`createLatinJournalIndex` (journalbooks.cpp:226-256).

    26 hot spans `( A )` .. `( Z )`, each followed by a `lineBreak ()`, and one `sectionBreak ()` before the
    14th letter (i == 13, 'N') - so the book is two sections of 13 letters, which is what makes it two pages
    (`mIndexPagesCount = 2`, shown in LeftTopicIndex and RightTopicIndex). The whole typesetter is centred
    (`setSectionAlignment (AlignCenter)`, journalbooks.cpp:230). The letters are upper case; the search of a
    letter lower-cases both sides (`visitTopicNamesStartingWith`, journalviewmodel.cpp:308-323)."""
    columns = [[], []]
    for index, letter in enumerate(INDEX_LETTERS):
        columns[1 if index >= 13 else 0].append({"text": f"( {letter} )", "style": "link", "link": letter})
        columns[1 if index >= 13 else 0].append({"break": True})
    return [_section("index column", columns[0], gap=0, align="center"),
            _section("index column", columns[1], gap=SECTION_GAP, align="center")]


def topic_list_names(journal: Journal, letter: str) -> list:
    """`visitTopicNamesStartingWith` (journalviewmodel.cpp:308-323) into the `TopicsList` widget: the names of
    the topics that start with that letter, in the order of the topic map. OpenMW shows them in a MyGUI list
    (journalwindow.cpp:474-489), not in a typeset book, so they are names here and not pages."""
    return [topic.topic for topic in journal.ordered_topics()
            if topic.topic and hypertext.to_lower(topic.topic[0]) == hypertext.to_lower(letter)]


def topic_page_sections(journal: Journal, topic_id: str, gmsts: dict) -> list:
    """`createTopicBook` (journalbooks.cpp:186-199).

    The name of the topic in the header style (`AddTopicName`, :115-126, which ends it with `sectionBreak ()`),
    then for every answer of `visitTopicEntries` an `AddTopicEntry` (:90-112): the name of the actor, `", "`
    (the content made at :193 and written with `write (body, 0, 3)`), the text with its links, the closing `"`
    (`write (body, 2, 3)` after `selectContent`), and `sectionBreak (30)`."""
    topic = journal.topics.get(topic_id.lower())
    if topic is None:
        return []
    sections = [_section("title", [{"text": topic.topic, "style": "header", "link": None}], gap=0)]
    for number, entry in enumerate(topic.entries):
        runs = []
        if entry.actor_name:
            runs.append({"text": entry.actor_name, "style": "body", "link": None})
        runs.append({"text": ', "', "style": "body", "link": None})
        runs.extend(_entry_runs(entry, journal.logged_topics()))
        runs.append({"text": '"', "style": "body", "link": None})
        sections.append(_section("topic entry", runs,
                                 gap=SECTION_GAP if number == 0 else ENTRY_BREAK))
    return sections


def quest_list_names(journal: Journal, active_only: bool = True) -> list:
    """`visitQuestNames` (journalviewmodel.cpp:194-228) into the `QuestsList` widget: the quests of a name,
    once, without the finished ones when asked for the active quests. A quest with no QSTN name is left out,
    which is every quest of Morrowind.esm - the list of the base game is empty. MyGUI shows it as a list, so
    these are names and not pages."""
    out = []
    visited = set()
    for quest in journal.ordered_quests():
        finished = any(hypertext.ci_equal(quest.name, other.name) and other.finished
                       for other in journal.ordered_quests())
        if active_only and finished:
            continue
        if not quest.name or quest.name in visited:
            continue
        visited.add(quest.name)
        out.append({"name": quest.name, "finished": finished})
    return out


def quest_page_sections(journal: Journal, name: str, gmsts: dict) -> list:
    """`createQuestBook` (journalbooks.cpp:201-214): the name of the quest (`AddQuestName`, header style and
    `sectionBreak ()`) and the entries of that quest *without* their date line - `AddJournalEntry` is built
    with `add_header = false` there."""
    sections = [_section("title", [{"text": name, "style": "header", "link": None}], gap=0)]
    entries = journal_sections(journal, gmsts, quest=name)
    for number, section in enumerate(entries):
        section["kind"] = "quest entry"
        section["runs"] = [run for run in section["runs"] if run.get("break") is not True
                           and run.get("style") != "header"]
        section["gap"] = SECTION_GAP if number == 0 else ENTRY_BREAK
    return sections + entries


# --------------------------------------------------------------------------- cutting a view into pages


def _glyph_width(face: fonts.FontFace, table: dict, char: str) -> int:
    """`GlyphInfo(style->mFont, codePoint)` as bookpage.cpp uses it: `advance + bearingX`.

    fontloader.cpp:430-431 feeds MyGUI `advance = .fnt width` and `bearing = (kerning, ascent)`. A code the
    font does not register has no glyph at all (`charFound` false) and adds nothing.
    """
    index = table.get(ord(char))
    if index is None:
        return 0
    glyph = face.glyphs[index[0]]
    return int(glyph.advance + glyph.kerning)


def _wrap_glyphs(glyphs, width):
    lines = []
    line = []
    used = 0
    spaces = []
    for is_space, group in groupby(glyphs, key=lambda g: g[0] == " "):
        group = list(group)
        if is_space:
            spaces.extend(group)
            continue
        word_width = sum(g[1] for g in group)
        spaces_width = sum(g[1] for g in spaces)
        if line and used + spaces_width + word_width > width:
            lines.append(line)
            line = []
            used = 0
        if used + spaces_width + word_width <= width:
            line.extend(spaces)
            used += spaces_width
        for g in group:
            if line and used + g[1] > width:
                lines.append(line)
                line = []
                used = 0
            line.append(g)
            used += g[1]
        spaces = []
    if used + sum(g[1] for g in spaces) <= width:
        line.extend(spaces)
    if line:
        lines.append(line)
    return lines


def _layout_section(spec, width, measure):
    kind = spec.get('kind')
    align = spec.get('align', 'left')
    runs = spec.get('runs', [])

    paragraphs = []
    current = []
    for source_index, run in enumerate(runs):
        if run.get('break'):
            if current:
                paragraphs.append(current)
            current = []
            continue
        text = run.get('text', '')
        segments = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
        for i, seg in enumerate(segments):
            if i > 0 and current:
                paragraphs.append(current)
                current = []
            if seg:
                current.append({
                    'text': seg,
                    'style': run.get('style'),
                    'link': run.get('link'),
                    'source_index': source_index,
                })
    if current:
        paragraphs.append(current)

    lines = []
    for para in paragraphs:
        glyphs = []
        meta = {}
        for r in para:
            si = r['source_index']
            meta[si] = (r['style'], r['link'])
            for ch in r['text']:
                glyphs.append((ch, measure(ch), si))
        wrapped = _wrap_glyphs(glyphs, width)
        for line_glyphs in wrapped:
            line_width = sum(adv for _, adv, _ in line_glyphs)
            if align == 'center':
                left = (width - line_width) // 2
            elif align == 'right':
                left = width - line_width
            else:
                left = 0
            right = left + line_width
            line_runs = []
            cursor = left
            for char, advance, si in line_glyphs:
                if line_runs and line_runs[-1]['source_index'] == si:
                    line_runs[-1]['text'] += char
                    line_runs[-1]['right'] = cursor + advance
                else:
                    style, link = meta.get(si, (None, None))
                    line_runs.append({
                        'text': char,
                        'style': style,
                        'link': link,
                        'source_index': si,
                        'left': cursor,
                        'right': cursor + advance,
                    })
                cursor += advance
            lines.append({
                'section': kind,
                'left': left,
                'right': right,
                'runs': [
                    {
                        'text': r['text'],
                        'style': r['style'],
                        'link': r['link'],
                        'left': r['left'],
                        'right': r['right'],
                    }
                    for r in line_runs
                ],
            })
    return lines


def _paginate(sections, page_height, line_height):
    pages = []
    cur = None
    cur_y = 0  # relative offset of next line on current page

    def fresh_page():
        nonlocal cur, cur_y
        if cur is not None and not cur["lines"]:
            cur_y = 0
            return
        cur = {"page": len(pages), "top": len(pages) * page_height, "bottom": None, "lines": []}
        pages.append(cur)
        cur_y = 0

    def place_line(line, rel_y):
        new_line = dict(line)
        new_line["top"] = cur["top"] + rel_y
        new_line["bottom"] = cur["top"] + rel_y + line_height
        cur["lines"].append(new_line)

    for gap, lines in sections:
        if not lines:
            continue
        section_height = len(lines) * line_height
        has_content = cur is not None and bool(cur["lines"])
        gap_needed = gap if has_content else 0

        if section_height <= page_height:
            # Keep section together if it fits one page
            if has_content and cur_y + gap_needed + section_height <= page_height:
                cur_y += gap_needed
                for i, line in enumerate(lines):
                    place_line(line, cur_y + i * line_height)
                cur_y += section_height
            else:
                fresh_page()
                for i, line in enumerate(lines):
                    place_line(line, i * line_height)
                cur_y = section_height
            continue

        # Section too tall for one page: split at line boundaries
        idx = 0
        if has_content:
            remaining = page_height - cur_y - gap_needed
            n = int(remaining // line_height) if remaining > 0 else 0
            if n > 0:
                cur_y += gap_needed
                for i in range(n):
                    place_line(lines[i], cur_y + i * line_height)
                cur_y += n * line_height
                idx = n
        while idx < len(lines):
            fresh_page()
            capacity = int(page_height // line_height)
            if capacity < 1:
                capacity = 1  # avoid infinite loop; best effort
            n = min(capacity, len(lines) - idx)
            for i in range(n):
                place_line(lines[idx + i], i * line_height)
            cur_y = n * line_height
            idx += n

    for page in pages:
        if page["lines"]:
            page["bottom"] = max(l["bottom"] for l in page["lines"])
        else:
            page["bottom"] = page["top"]

    return pages


def typeset(view: list, face: fonts.FontFace, page_width: int = PAGE_WIDTH, page_height: int = PAGE_HEIGHT,
            line_height: int = LINE_HEIGHT) -> dict:
    """Lay out section runs and retain their styles and links through line and page breaks."""
    table = fonts.code_table()

    def measure(char):
        return _glyph_width(face, table, char)

    layouts = []
    view_sections = []
    for spec in view:
        gap = spec["gap"]
        if min(page_width, page_height, line_height) > 0:
            lines = _layout_section(spec, page_width, measure)
            if lines:
                layouts.append((gap, lines))
        runs = [{"text": run["text"], "style": run["style"], "link": run.get("link")}
                for run in spec["runs"] if not run.get("break")]
        view_sections.append({"kind": spec["kind"], "gap": gap, "align": spec["align"], "runs": runs})

    pages = _paginate(layouts, page_height, line_height)

    return {
        "page_width": page_width,
        "page_height": page_height,
        "line_height": line_height,
        "font": face.name,
        "font_size": face.size,
        "sections": len(layouts),
        "view_sections": view_sections,
        "pages": pages,
    }


# --------------------------------------------------------------------------- the reference file

# A new game starts on 16 Last Seed 427 (step 26: config/start_after_chargen.json, the state after character
# creation). OpenMW's `dayspassed` starts at 1 (worldimp.cpp:473-474), Last Seed is month 7 (weather.py:18).
START_DAY = GameDay(day=1, month=7, day_of_month=16)
START_YEAR = 427
DEFAULT_FONT = "century_gothic_font_regular"


def read_gmsts(data_dir: Path, esm_names=("Morrowind.esm",)) -> dict:
    """The GMST strings of the load order, keyed without case (tooltips.gmst_map)."""
    gmsts: dict = {}
    for name in esm_names:
        path = Path(data_dir) / name
        if path.is_file():
            gmsts.update(esm_reader.read_gmsts(path))
    return tooltips.gmst_map(gmsts)


def load_font(data_dir: Path, name: str = DEFAULT_FONT) -> fonts.FontFace:
    """The face of the interface (MwUiTheme.cpp:90-92: century_gothic_font_regular at 16). The book uses the
    same metrics: fontloader.cpp:304 and :563 register the bitmap font again as "Journalbook <font>"."""
    return fonts.load_font(Path(data_dir) / "Fonts" / f"{name}.fnt", Path(data_dir) / "Fonts")


def start_journal(store: dialogue.DialogueStore, config_path: Path = REPO / "config"
                  / "start_after_chargen.json") -> tuple:
    """The journal of a new game: the quests config/start_after_chargen.json seeds.

    The `topics` of that file come from the `AddTopic` script command, which goes to
    `DialogueManager::addTopic` (mwscript_dialogueextensions.cpp:97) - the topics the dialogue window offers.
    Only an answered topic reaches the journal (`Journal::addTopic` from dialoguemanagerimp.cpp:327), so they
    are returned separately and are not journal topics.
    """
    config = json.loads(Path(config_path).read_text(encoding="utf-8"))
    journal = Journal(store)
    for item in config.get("journal", []):
        journal.add_entry(item["quest"], item["index"], stamp=START_DAY)
    return journal, config


def reference(store: dialogue.DialogueStore, gmsts: dict, face: fonts.FontFace,
              config_path: Path = REPO / "config" / "start_after_chargen.json") -> dict:
    """The fixed scenario of portion 1: the start state plus the ring quest of Fargoth."""
    journal, config = start_journal(store, config_path)

    ring = "MS_FargothRing"
    journal.add_entry(ring, 10, stamp=START_DAY)
    later = weather.advance_time(weather.new_game_time(12.0, START_DAY.day_of_month, START_DAY.month,
                                                       START_YEAR, START_DAY.day), 2 * 24 * 3600.0, 1.0)
    stamp = GameDay.from_time(later)
    journal.add_entry(ring, 100, stamp=stamp)

    ring_infos = [info for info in store.infos_of("ring") if info["actor"].lower() == "fargoth"]
    # the answer of Fargoth with no dialogue choice made: the first INFO of his with no conditions
    asked = next((info for info in ring_infos if not info["conditions"]), ring_infos[0] if ring_infos else None)
    if asked is not None:
        journal.add_topic("ring", asked["id"], "Fargoth")

    quest = journal.get_quest(ring)
    out = {
        "version": 1,
        "written_by": "tools/tes3tool/journal.py",
        "esm": config.get("esm", "Morrowind.esm"),
        "start": {
            "date": {"day_of_month": START_DAY.day_of_month, "month": START_DAY.month,
                     "month_name": month_name(gmsts, START_DAY.month), "days_passed": START_DAY.day,
                     "year": START_YEAR},
            "later": {"day_of_month": stamp.day_of_month, "month": stamp.month,
                      "days_passed": stamp.day},
            "config": "config/start_after_chargen.json",
        },
        "gmst": {"sDay": tooltips.gmst_text(gmsts, "sDay"),
                 "sJournalEntry": tooltips.gmst_text(gmsts, "sJournalEntry"),
                 "months": [month_name(gmsts, m) for m in range(12)]},
        "journal": {
            "quests": [{"id": q.topic, "index": q.index, "finished": q.finished, "name": q.name,
                        "entries": [e.info_id for e in q.entries]} for q in journal.ordered_quests()],
            "entries": [{"topic": e.topic, "info_id": e.info_id, "text": e.text,
                         "day": e.day, "month": e.month, "day_of_month": e.day_of_month,
                         "timestamp": timestamp_text(e, gmsts)} for e in journal.entries],
            "topics": [{"id": t.topic, "entries": [{"info_id": e.info_id, "actor": e.actor_name,
                                                    "text": e.text} for e in t.entries]}
                       for t in journal.ordered_topics()],
            "known_topics": [item["id"] for item in config.get("topics", [])],
        },
        "notes": {
            "quest_names": "Morrowind.esm has no QSTN/QSTF/QSTR subrecords, so Quest::getName is \"\" and "
                           "visitQuestNames leaves every quest out of the quest book "
                           "(journalviewmodel.cpp:217-220). The quest list of the base game is empty.",
            "topic_entry": (f"the journal entry of the topic \"ring\": INFO {asked['id']} of Fargoth, "
                            "the first of his INFOs for that topic with no conditions"
                            if asked else "no INFO of Fargoth for the topic ring"),
            "quest_page": "the quest page is asked by the quest id here: a quest of Morrowind.esm has no "
                          "QSTN name, and OpenMW would not list it at all",
            "finished": f"the INFO of journal index 100 of {ring} has quest_status "
                        f"{(_find_info(store, ring, '28408258022762328016') or {}).get('quest_status')!r}: "
                        "no QSTF, so the quest is not finished in the base game data",
            "order": "the quests and the topics are walked in the order of OpenMW's std::map keyed by the "
                     "lower-cased topic id (journalimp.hpp:14-15), not the order the journal heard of them",
            "lists": "the quest list and the topics of one letter are MyGUI lists in OpenMW "
                     "(journalwindow.cpp QuestsList / TopicsList), so they are names here, not typeset pages",
        },
        "views": {},
        "lists": {},
    }
    views = {
        "journal": journal_sections(journal, gmsts),
        "quest_page": quest_page_sections(journal, quest.name or quest.topic, gmsts),
        "topic_index": topic_index_sections(journal),
        "topic_page": topic_page_sections(journal, "ring", gmsts),
    }
    for name, view in views.items():
        size = (TOPIC_INDEX_WIDTH, TOPIC_INDEX_HEIGHT) if name == "topic_index" else (PAGE_WIDTH, PAGE_HEIGHT)
        out["views"][name] = typeset(view, face, size[0], size[1])
    out["lists"] = {
        "quest_list_active": quest_list_names(journal, active_only=True),
        "quest_list_all": quest_list_names(journal, active_only=False),
        "topic_lists": {letter: topic_list_names(journal, letter) for letter in INDEX_LETTERS
                        if topic_list_names(journal, letter)},
    }
    return out


def cli(argv: list) -> int:
    parser = argparse.ArgumentParser(description="Write the journal reference file of step 27.")
    parser.add_argument("--out", default=None)
    parser.add_argument("--esm", default="Morrowind.esm")
    parser.add_argument("--font", default=DEFAULT_FONT)
    args = parser.parse_args(argv[1:])

    paths = load_paths(REPO)
    out_path = Path(args.out) if args.out else paths.reports_dir / "journal_reference.json"
    store = dialogue.DialogueStore.from_esm(paths.data_dir / args.esm)
    gmsts = read_gmsts(paths.data_dir, (args.esm,))
    face = load_font(paths.data_dir, args.font)
    out = reference(store, gmsts, face)
    out["font"] = face.name

    path = out_path
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(out, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    pages = {name: len(view["pages"]) for name, view in out["views"].items()}
    print(f"{path}: {len(out['journal']['entries'])} entries, pages {pages}, "
          f"lists {[len(v) for k, v in out['lists'].items()]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(cli(sys.argv))
