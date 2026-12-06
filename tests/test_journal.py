"""Journal state and pagination tests, including fixtures from installed game data."""
import pytest

import dialogue
import journal


class FakeStore:
    """Just enough of `dialogue.DialogueStore` for the journal: `topic` and `infos_of`."""

    def __init__(self, infos):
        self.infos = infos

    def topic(self, topic_id):
        key = topic_id.lower()
        return {"id": topic_id, "infos": self.infos.get(key, [])} if key in self.infos else None

    def infos_of(self, topic_id):
        return self.infos.get(topic_id.lower(), [])


def info(info_id, text, index=0, status="none", actor=""):
    return {"id": info_id, "text": text, "journal_index": index, "quest_status": status, "actor": actor,
            "conditions": []}


# --------------------------------------------------------------------------- the model, without data


def test_the_index_moves_up_and_the_finished_flag_comes_from_qstf():
    store = FakeStore({"q": [info("n", "The quest", index=-1, status="name"),
                             info("a", "First", index=10),
                             info("b", "Done", index=100, status="finished")]})
    book = journal.Journal(store)
    book.add_entry("q", 10, stamp=journal.GameDay(1, 7, 16))
    assert book.get_journal_index("q") == 10
    assert not book.get_quest("q").finished
    book.add_entry("q", 100, stamp=journal.GameDay(3, 7, 18))
    assert book.get_journal_index("q") == 100
    assert book.get_quest("q").finished          # QSTF on the INFO of index 100
    assert [e.info_id for e in book.entries] == ["a", "b"]


def test_qstr_un_finishes_the_quest_and_restarts_the_quests_of_its_name():
    store = FakeStore({"q": [info("n", "The quest", index=-1, status="name"),
                             info("a", "First", index=10),
                             info("b", "Done", index=100, status="finished"),
                             info("c", "Again", index=20, status="restart")],
                       "other": [info("n2", "The quest", index=-1, status="name"),
                                 info("d", "Other done", index=1, status="finished")]})
    book = journal.Journal(store)
    book.add_entry("q", 10)
    book.add_entry("q", 100)
    book.add_entry("other", 1)
    assert book.get_quest("other").finished
    result = book.add_entry("q", 20)
    assert book.get_quest("q").finished is False     # QSTR
    assert book.get_quest("other").finished is False  # the same name, restarted too
    assert result["restarted"] == ["other"]
    assert book.get_journal_index("q") == 100         # the index only moves up


def test_an_entry_needs_an_info_with_that_index_and_is_kept_once():
    store = FakeStore({"q": [info("a", "First", index=10)]})
    book = journal.Journal(store)
    with pytest.raises(journal.JournalError):
        book.add_entry("q", 11)
    assert book.add_entry("q", 10)["added"]
    again = book.add_entry("q", 10)
    assert again["added"] is False and again["message"] is False
    assert len(book.entries) == 1


def test_set_journal_index_moves_the_index_without_an_entry():
    store = FakeStore({"q": [info("a", "First", index=10)]})
    book = journal.Journal(store)
    book.set_journal_index("q", 40)      # Quest::setIndex, "even if no related journal entry was found"
    assert book.get_journal_index("q") == 40
    assert book.entries == []


# --------------------------------------------------------------------------- Morrowind.esm


@pytest.fixture(scope="module")
def morrowind(data_dir):
    return dialogue.DialogueStore.from_esm(data_dir / "Morrowind.esm")


@pytest.fixture(scope="module")
def gmsts(data_dir):
    return journal.read_gmsts(data_dir)


@pytest.fixture(scope="module")
def face(data_dir):
    return journal.load_font(data_dir)


def ring_book(morrowind, gmsts):
    """The ring quest: index 10, then 100 two game days later."""
    book = journal.Journal(morrowind)
    book.add_entry("MS_FargothRing", 10, stamp=journal.GameDay(1, 7, 16))
    book.add_entry("MS_FargothRing", 100, stamp=journal.GameDay(3, 7, 18))
    return book


def test_the_ring_quest_gives_two_dated_entries(morrowind, gmsts):
    book = ring_book(morrowind, gmsts)
    infos = {str(i["id"]): i for i in morrowind.infos_of("MS_FargothRing")}
    assert [e.info_id for e in book.entries] == sorted(infos, key=lambda k: infos[k]["journal_index"])
    first, last = book.entries
    assert first.text == infos[first.info_id]["text"]
    assert last.text == infos[last.info_id]["text"]
    assert (first.day, first.month, first.day_of_month) == (1, 7, 16)
    assert (last.day, last.month, last.day_of_month) == (3, 7, 18)
    assert journal.timestamp_text(first, gmsts) == "16 Last Seed (Day 1)"
    assert journal.timestamp_text(last, gmsts) == "18 Last Seed (Day 3)"


def test_the_data_of_the_ring_quest_has_no_qstf(morrowind, gmsts):
    """Morrowind.esm has no QSTN / QSTF / QSTR at all, so the quest is not finished and has no name."""
    statuses = {i["journal_index"]: i["quest_status"] for i in morrowind.infos_of("MS_FargothRing")}
    assert statuses == {10: "none", 100: "none"}
    book = ring_book(morrowind, gmsts)
    quest = book.get_quest("MS_FargothRing")
    assert quest.finished is False and quest.name == ""
    assert sum(1 for topic in morrowind.dialogues.values()
               for i in topic["infos"] if i["quest_status"] != "none") == 0
    # visitQuestNames leaves a quest with no name out: the quest book of the base game is empty
    assert journal.quest_list_names(book, active_only=False) == []


def test_asking_ring_writes_a_topic_entry(morrowind, gmsts):
    book = ring_book(morrowind, gmsts)
    answer = next(i for i in morrowind.infos_of("ring")
                  if i["actor"].lower() == "fargoth" and not i["conditions"])
    book.add_topic("ring", answer["id"], "Fargoth")
    topic = book.topics["ring"]
    assert [e.info_id for e in topic.entries] == [str(answer["id"])]
    assert topic.entries[0].text == answer["text"]
    assert topic.entries[0].actor_name == "Fargoth"
    assert book.logged_topics() == ["ring"]


def test_the_topic_index_is_the_alphabet_in_two_columns(morrowind, gmsts):
    """createLatinJournalIndex (journalbooks.cpp:226-256): 26 letters in two centred sections."""
    book = ring_book(morrowind, gmsts)
    book.add_topic("ring", next(i for i in morrowind.infos_of("ring")
                                if i["actor"].lower() == "fargoth")["id"], "Fargoth")
    sections = journal.topic_index_sections(book)
    assert [s["kind"] for s in sections] == ["index column", "index column"]
    assert [s["align"] for s in sections] == ["center", "center"]
    letters = [run["text"] for s in sections for run in s["runs"] if not run.get("break")]
    assert letters[0] == "( A )" and letters[12] == "( M )" and letters[13] == "( N )"
    assert letters[-1] == "( Z )" and len(letters) == 26
    # the topics of a letter go to the TopicsList widget, not to the index book
    assert journal.topic_list_names(book, "R") == ["ring"]
    assert journal.topic_list_names(book, "Z") == []


def test_the_map_order_of_the_topics_and_quests(morrowind, gmsts):
    """journalimp.hpp:14-15: std::map keyed by the lower-cased id, so the walk is sorted by it."""
    book = ring_book(morrowind, gmsts)
    for topic in ("ring", "azura", "silt", "MS_FargothRing", "blades"):
        book.get_topic(topic)
    assert [t.topic.lower() for t in book.ordered_topics()] == [
        "azura", "blades", "ms_fargothring", "ring", "silt"]
    book.get_quest("MS_FargothRing")
    book.get_quest("MS_A1_1")
    assert [q.topic for q in book.ordered_quests()] == ["MS_A1_1", "MS_FargothRing"]
    assert journal.topic_list_names(book, "R") == ["ring"]   # get_topic made it a journal topic


def test_the_date_line_uses_the_gmst_names(morrowind, gmsts):
    assert gmsts["sday".lower()] == "Day"
    assert gmsts["smonthlastseed"] == "Last Seed"
    entry = journal.StampedJournalEntry(info_id="x", text="", topic="t", day=1, month=7, day_of_month=16)
    line = journal.timestamp_text(entry, gmsts)
    assert line == f"16 {gmsts['smonthlastseed']} ({gmsts['sday']} 1)"


def test_the_pages_of_a_long_journal_break_at_the_same_places(morrowind, gmsts, face):
    """Twenty journal entries of the main quest, typeset twice: the same pages both times."""
    entries = []
    for topic in morrowind.topics_of_type("journal"):
        if not topic["id"].startswith("A1_"):
            continue
        for info_row in topic["infos"]:
            if info_row["journal_index"] > 0 and info_row["text"]:
                entries.append((topic["id"], info_row))
        if len(entries) >= 20:
            break
    entries = entries[:20]
    assert len(entries) == 20

    book = journal.Journal(morrowind)
    for step, (topic_id, info_row) in enumerate(entries):
        book.add_entry(topic_id, info_row["journal_index"],
                       stamp=journal.GameDay(1 + step, 7, 16 + step))
    view = journal.journal_sections(book, gmsts)
    first = journal.typeset(view, face)
    second = journal.typeset(journal.journal_sections(book, gmsts), face)
    assert first["pages"] == second["pages"]
    assert len(first["pages"]) > 1
    for page in first["pages"]:
        assert page["bottom"] - page["top"] <= journal.PAGE_HEIGHT
        for line in page["lines"]:
            assert line["right"] <= journal.PAGE_WIDTH


def test_a_topic_page_shows_the_answer_and_the_actor(morrowind, gmsts, face):
    """createTopicBook: the name, then `Fargoth, "the answer"` in one paragraph."""
    book = ring_book(morrowind, gmsts)
    answer = next(i for i in morrowind.infos_of("ring")
                  if i["actor"].lower() == "fargoth" and not i["conditions"])
    book.add_topic("ring", answer["id"], "Fargoth")
    pages = journal.typeset(journal.topic_page_sections(book, "ring", gmsts), face)
    texts = [run["text"] for page in pages["pages"] for line in page["lines"] for run in line["runs"]]
    assert "ring" in texts and "Fargoth" in texts and ', "' in texts and '"' in texts
    styles = {run["style"] for page in pages["pages"] for line in page["lines"] for run in line["runs"]}
    assert styles == {"header", "body", "link"}   # a logged topic named in an answer is a link too
    # the name of the topic is one section and the entry the next one, with the sectionBreak () between them
    kinds = [line["section"] for page in pages["pages"] for line in page["lines"]]
    assert kinds[0] == "title" and "topic entry" in kinds


def test_the_reference_scenario_is_reproducible(morrowind, gmsts, face):
    out = journal.reference(morrowind, gmsts, face)
    assert [e["timestamp"] for e in out["journal"]["entries"]][-2:] == ["16 Last Seed (Day 1)",
                                                                       "18 Last Seed (Day 3)"]
    assert out["views"]["journal"]["pages"] == journal.reference(morrowind, gmsts, face)["views"]["journal"]["pages"]
    assert out["lists"]["quest_list_all"] == []
    assert out["lists"]["topic_lists"] == {"R": ["ring"]}
    # every page of every view fits the page it was typeset for
    for name, view in out["views"].items():
        width = journal.TOPIC_INDEX_WIDTH if name == "topic_index" else journal.PAGE_WIDTH
        for page in view["pages"]:
            assert page["bottom"] - page["top"] <= view["page_height"]
            for line in page["lines"]:
                assert line["right"] <= width


def test_typeset_preserves_oversized_link_across_pages():
    from types import SimpleNamespace

    font = SimpleNamespace(
        name='sample',
        size=10,
        glyphs=[SimpleNamespace(advance=5, kerning=0)] * 256,
    )
    view = [{
        "kind": "entry", "align": "left", "gap": 0,
        "runs": [{"text": "abcdef", "style": "link", "link": "next"}],
    }]
    pages = journal.typeset(view, font, page_width=20, page_height=10, line_height=10)["pages"]

    assert len(pages) == 2
    for page in pages:
        assert len(page["lines"]) == 1

    runs = [run for page in pages for line in page["lines"] for run in line["runs"]]
    assert [run['text'] for run in runs] == ['abcd', 'ef']
    assert [run['link'] for run in runs] == ['next', 'next']
    for page in pages:
        assert page["lines"][0]["right"] <= 20
    assert [page["top"] for page in pages] == [0, 10]
