#include "Data/MwHypertext.h"

TCHAR MwHypertext::ToLower(TCHAR C)
{
	return (C >= TEXT('A') && C <= TEXT('Z')) ? static_cast<TCHAR>(C - TEXT('A') + TEXT('a')) : C;
}

FString MwHypertext::LowerCase(const FString& Text)
{
	FString Out = Text;
	for (TCHAR& C : Out)
	{
		C = ToLower(C);
	}
	return Out;
}

bool MwHypertext::CiEqual(const FString& Left, const FString& Right)
{
	if (Left.Len() != Right.Len())
	{
		return false;
	}
	for (int32 I = 0; I < Left.Len(); ++I)
	{
		if (ToLower(Left[I]) != ToLower(Right[I]))
		{
			return false;
		}
	}
	return true;
}

bool MwHypertext::CiLess(const FString& Left, const FString& Right)
{
	// The compare of Misc::StringUtils::ciLess: the lower-cased strings decide and the strings as they are break
	// a tie. FString compares case-insensitively in this engine, so both steps are asked for by name.
	const FString A = LowerCase(Left);
	const FString B = LowerCase(Right);
	const int32 Order = A.Compare(B, ESearchCase::CaseSensitive);
	if (Order != 0)
	{
		return Order < 0;
	}
	return Left.Compare(Right, ESearchCase::CaseSensitive) < 0;
}

// --------------------------------------------------------------------------- KeywordSearch

bool MwHypertext::FKeywordSearch::Seed(const FString& Keyword, const FString& Value)
{
	const FString Key = MwHypertext::LowerCase(Keyword);
	if (Key.IsEmpty())
	{
		return true;
	}
	if (KeywordsByText.Contains(Key))
	{
		return false;
	}
	KeywordsByText.Add(Key, Value);
	const TCHAR First = Key[0];
	TArray<int32>& Bucket = LengthsByInitial.FindOrAdd(First);
	if (!Bucket.Contains(Key.Len()))
	{
		Bucket.Add(Key.Len());
		Bucket.Sort([](int32 A, int32 B)
		{
			return A > B;
		});
	}
	return true;
}

void MwHypertext::FKeywordSearch::SeedAll(TConstArrayView<FString> Keywords)
{
	for (const FString& Keyword : Keywords)
	{
		Seed(Keyword, Keyword);
	}
}

void MwHypertext::FKeywordSearch::Clear()
{
	KeywordsByText.Empty();
	LengthsByInitial.Empty();
}

bool MwHypertext::FKeywordSearch::ContainsKeyword(const FString& Keyword, FString& OutValue) const
{
	const FString Key = MwHypertext::LowerCase(Keyword);
	const FString* Value = KeywordsByText.Find(Key);
	if (Value == nullptr)
	{
		return false;
	}
	OutValue = *Value;
	return true;
}

TArray<MwHypertext::FMatch> MwHypertext::FKeywordSearch::Highlight(const FString& Text) const
{
	TArray<MwHypertext::FMatch> Candidates;
	const FString Folded = MwHypertext::LowerCase(Text);
	const int32 Len = Folded.Len();
	for (int32 i = 0; i < Len; ++i)
	{
		const TCHAR First = Folded[i];
		const TArray<int32>* Bucket = LengthsByInitial.Find(First);
		if (Bucket == nullptr)
		{
			continue;
		}
		for (int32 L : *Bucket)
		{
			if (L > Len - i)
			{
				continue;
			}
			const FString Key = Folded.Mid(i, L);
			const FString* Value = KeywordsByText.Find(Key);
			if (Value != nullptr)
			{
				MwHypertext::FMatch Match;
				Match.Begin = i;
				Match.End = i + L;
				Match.Value = *Value;
				Candidates.Add(Match);
				break;
			}
		}
	}
	Candidates.Sort([](const MwHypertext::FMatch& A, const MwHypertext::FMatch& B)
	{
		const int32 ALen = A.End - A.Begin;
		const int32 BLen = B.End - B.Begin;
		if (ALen != BLen)
		{
			return ALen > BLen;
		}
		return A.Begin < B.Begin;
	});
	TBitArray<> Occupied(false, Len);
	TArray<MwHypertext::FMatch> Accepted;
	for (const MwHypertext::FMatch& Candidate : Candidates)
	{
		bool Overlaps = false;
		for (int32 i = Candidate.Begin; i < Candidate.End; ++i)
		{
			if (Occupied[i])
			{
				Overlaps = true;
				break;
			}
		}
		if (Overlaps)
		{
			continue;
		}
		for (int32 i = Candidate.Begin; i < Candidate.End; ++i)
		{
			Occupied[i] = true;
		}
		Accepted.Add(Candidate);
	}
	Accepted.Sort([](const MwHypertext::FMatch& A, const MwHypertext::FMatch& B)
	{
		return A.Begin < B.Begin;
	});
	return Accepted;
}

FString MwHypertext::StripTopicMarkup(const FString& Text, TArray<FMarkupSpan>& OutSpans)
{
	FString Out;
	Out.Reserve(Text.Len());

	int32 Cursor = 0;
	while (true)
	{
		int32 At = Text.Find(TEXT("@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Cursor);
		if (At == INDEX_NONE)
		{
			Out.Append(Text.Mid(Cursor));
			break;
		}

		Out.Append(Text.Mid(Cursor, At - Cursor));

		int32 Hash = Text.Find(TEXT("#"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1);
		if (Hash == INDEX_NONE)
		{
			Out.Append(Text.Mid(At));
			break;
		}

		FString Topic;
		Topic.Reserve(Hash - At - 1);
		for (int32 i = At + 1; i < Hash; ++i)
		{
			TCHAR C = Text[i];
			Topic.AppendChar(C == MwHypertext::PseudoAsterisk ? TEXT('*') : C);
		}

		FString Display = Topic;
		while (Display.Len() > 0 && Display[Display.Len() - 1] == TEXT('*'))
		{
			Display.LeftChopInline(1);
		}

		int32 Begin = Out.Len();
		Out.Append(Display);

		FMarkupSpan Span;
		Span.Display = Display;
		Span.Topic = Topic;
		Span.Begin = Begin;
		Span.End = Begin + Display.Len();
		OutSpans.Add(Span);

		Cursor = Hash + 1;
	}

	return Out;
}

FString MwHypertext::RunKindName(ERunKind Kind)
{
	switch (Kind)
	{
	case ERunKind::Keyword: return TEXT("keyword");
	case ERunKind::Explicit: return TEXT("explicit");
	default: return TEXT("plain");
	}
}

namespace MwHypertext
{
	namespace
	{
		// updateTopicsPane: the search and the link map of the topics a window offers. The map keeps the topic id
		// as it was offered, the search holds its lower-cased id.
		void SeedOffered(TConstArrayView<FString> Topics, FKeywordSearch& Search, TArray<FString>& OutKeys,
						 TArray<FString>& OutValues)
		{
			for (const FString& Topic : Topics)
			{
				const FString Key = LowerCase(Topic);
				if (OutKeys.Contains(Key))
				{
					continue;
				}
				OutKeys.Add(Key);
				OutValues.Add(Topic);
				Search.Seed(Key, Topic);
			}
		}

		int32 FindOffered(const TArray<FString>& Keys, const TArray<FString>& Values, const FString& Topic,
						  FString& OutValue)
		{
			const int32 Index = Keys.IndexOfByKey(LowerCase(Topic));
			if (Index == INDEX_NONE)
			{
				return INDEX_NONE;
			}
			OutValue = Values[Index];
			return Index;
		}

		// Response::write and visitSpans: strip the markup, then the explicit spans or the keyword matches.
		TArray<FRun> Split(const FString& Text, TConstArrayView<FString> Topics, bool bJournal,
						   bool bHasTranslation)
		{
			FKeywordSearch Search;
			TArray<FString> Keys;
			TArray<FString> Values;
			SeedOffered(Topics, Search, Keys, Values);

			TArray<FMarkupSpan> Spans;
			const FString Stripped = StripTopicMarkup(Text, Spans);

			TArray<FMatch> Ranges;
			ERunKind Kind = ERunKind::Keyword;
			for (const FMarkupSpan& Span : Spans)
			{
				FString Value;
				bool bFound = false;
				if (bJournal)
				{
					bFound = Search.ContainsKeyword(Span.Topic, Value);
				}
				else
				{
					bFound = FindOffered(Keys, Values, Span.Topic, Value) != INDEX_NONE;
				}
				if (bFound)
				{
					FMatch Range;
					Range.Begin = Span.Begin;
					Range.End = Span.End;
					Range.Value = Value;
					Ranges.Add(Range);
				}
			}
			if (Ranges.IsEmpty() || !bHasTranslation)
			{
				Ranges = Search.Highlight(Stripped);
				Kind = ERunKind::Keyword;
			}
			else
			{
				Kind = ERunKind::Explicit;
			}

			TArray<FRun> Runs;
			int32 Position = 0;
			for (const FMatch& Range : Ranges)
			{
				if (Position < Range.Begin)
				{
					FRun Plain;
					Plain.Text = Stripped.Mid(Position, Range.Begin - Position);
					Plain.Kind = ERunKind::Plain;
					Runs.Add(Plain);
				}
				FRun Linked;
				Linked.Text = Stripped.Mid(Range.Begin, Range.End - Range.Begin);
				Linked.Kind = Kind;
				Linked.Topic = Range.Value;
				Runs.Add(Linked);
				Position = Range.End;
			}
			if (Position < Stripped.Len())
			{
				FRun Plain;
				Plain.Text = Stripped.Mid(Position);
				Plain.Kind = ERunKind::Plain;
				Runs.Add(Plain);
			}
			return Runs;
		}
	}
}

TArray<MwHypertext::FRun> MwHypertext::DialogueRuns(const FString& Text, TConstArrayView<FString> OfferedTopics,
													 bool bHasTranslation)
{
	return Split(Text, OfferedTopics, false, bHasTranslation);
}

TArray<MwHypertext::FRun> MwHypertext::JournalRuns(const FString& Text, TConstArrayView<FString> LoggedTopics,
													bool bHasTranslation)
{
	return Split(Text, LoggedTopics, true, bHasTranslation);
}

// --------------------------------------------------------------------------- the text variables

const TArray<FString>& MwHypertext::VariableNames()
{
	// The names of the if-chain of fixDefinesReal, in its order.
	static const TArray<FString> Names = {
		TEXT("actionslideright"), TEXT("actionreadymagic"), TEXT("actionprevweapon"), TEXT("actionnextweapon"),
		TEXT("actiontogglerun"), TEXT("actionslideleft"), TEXT("actionreadyitem"), TEXT("actionprevspell"),
		TEXT("actionnextspell"), TEXT("actionrestmenu"), TEXT("actionmenumode"), TEXT("actionactivate"),
		TEXT("actionjournal"), TEXT("actionforward"), TEXT("pccrimelevel"), TEXT("actioncrouch"),
		TEXT("actionjump"), TEXT("actionback"), TEXT("actionuse"), TEXT("actionrun"), TEXT("pcclass"),
		TEXT("pcrace"), TEXT("pcname"), TEXT("cell"),
		// The names of the dialogue branch; outside a reply the same names are matched too, and replaced by
		// something else (MessageBoxReplacement).
		TEXT("faction"), TEXT("nextpcrank"), TEXT("pcnextrank"), TEXT("pcrank"), TEXT("rank"), TEXT("class"),
		TEXT("race"), TEXT("name"),
	};
	return Names;
}

MwHypertext::FTextVariables MwHypertext::DefaultVariables()
{
	// The sample values of tools/tes3tool/hypertext.py: the male Dark Elf of dialogue.first_scene_player
	// talking to Fargoth, who is in no faction. An unset value is the getter that throws.
	FTextVariables Values;
	for (const FString& Name : VariableNames())
	{
		// Every name of the if-chain is there, and answers nothing until it is given a value: the same as the
		// TextVariables of the reference, whose getters throw for the ranks and whose input bindings are unset.
		Values.Values.Add(Name, TOptional<FString>());
	}
	Values.Values.Add(TEXT("pcname"), TOptional<FString>(FString(TEXT("Terun Marbrus"))));
	Values.Values.Add(TEXT("pcrace"), TOptional<FString>(FString(TEXT("Dark Elf"))));
	Values.Values.Add(TEXT("pcclass"), TOptional<FString>(FString(TEXT("Rogue"))));
	Values.Values.Add(TEXT("pccrimelevel"), TOptional<FString>(FString(TEXT("0"))));
	Values.Values.Add(TEXT("cell"), TOptional<FString>(FString(TEXT("Seyda Neen, Census Office"))));
	Values.Values.Add(TEXT("name"), TOptional<FString>(FString(TEXT("Fargoth"))));
	Values.Values.Add(TEXT("race"), TOptional<FString>(FString(TEXT("Wood Elf"))));
	Values.Values.Add(TEXT("class"), TOptional<FString>(FString(TEXT("Commoner"))));
	Values.Values.Add(TEXT("faction"), TOptional<FString>());
	Values.Values.Add(TEXT("rank"), TOptional<FString>());
	Values.Values.Add(TEXT("pcrank"), TOptional<FString>());
	Values.Values.Add(TEXT("nextpcrank"), TOptional<FString>());
	Values.Values.Add(TEXT("pcnextrank"), TOptional<FString>());
	return Values;
}

namespace MwHypertext
{
	namespace
	{
		// The else branch of fixDefinesReal: outside a reply the five rank and faction names are still matched,
		// but replaced by nothing, and class, race and name by the values of the player. A name that is not one
		// of the eight answers null.
		const TMap<FString, FString>& MessageBoxReplacement()
		{
			static const TMap<FString, FString> Replacements = {
				{ TEXT("faction"), TEXT("") },
				{ TEXT("nextpcrank"), TEXT("") },
				{ TEXT("pcnextrank"), TEXT("") },
				{ TEXT("pcrank"), TEXT("") },
				{ TEXT("rank"), TEXT("") },
				{ TEXT("class"), TEXT("pcclass") },
				{ TEXT("race"), TEXT("pcrace") },
				{ TEXT("name"), TEXT("pcname") },
			};
			return Replacements;
		}
	}
}

FString MwHypertext::FixDefines(const FString& Text, const FTextVariables& Values, bool bDialogue, const TMap<FString, FString>* Globals)
{
	const FString Folded = LowerCase(Text);
	const int32 Len = Folded.Len();
	FString Out;
	Out.Reserve(Text.Len());
	int32 Pos = 0;
	while (Pos < Len)
	{
		const TCHAR Marker = Text[Pos];
		if (Marker != TEXT('%') && Marker != TEXT('^'))
		{
			Out.AppendChar(Text[Pos]);
			Pos++;
			continue;
		}

		// Longest builtin prefix (case-insensitive, folded text)
		FString BestBuiltin;
		for (const FString& Name : VariableNames())
		{
			if (Name.Len() <= BestBuiltin.Len())
			{
				continue;
			}
			if (Name.Len() > Len - Pos - 1)
			{
				continue;
			}
			if (FCString::Strncmp(*Folded + Pos + 1, *Name, Name.Len()) == 0)
			{
				BestBuiltin = Name;
			}
		}
		if (!BestBuiltin.IsEmpty())
		{
			FString Name = BestBuiltin;
			if (!bDialogue)
			{
				const auto& Map = MessageBoxReplacement();
				const FString* Found = Map.Find(BestBuiltin);
				if (Found)
				{
					Name = *Found;
				}
			}
			if (!Name.IsEmpty())
			{
				const TOptional<FString>* Val = Values.Values.Find(Name);
				if (Val && Val->IsSet())
				{
					Out.Append(Val->GetValue());
				}
			}
			Pos += 1 + BestBuiltin.Len();
			continue;
		}

		// Longest nonempty case-sensitive global prefix in the normalized text
		FString BestGlobal;
		if (Globals)
		{
			for (const auto& Pair : *Globals)
			{
				const FString& Key = Pair.Key;
				if (Key.IsEmpty())
				{
					continue;
				}
				if (Key.Len() <= BestGlobal.Len())
				{
					continue;
				}
				if (Key.Len() > Len - Pos - 1)
				{
					continue;
				}
				if (FCString::Strncmp(*Folded + Pos + 1, *Key, Key.Len()) == 0)
				{
					BestGlobal = Key;
				}
			}
		}
		if (!BestGlobal.IsEmpty())
		{
			const FString* Val = Globals->Find(BestGlobal);
			if (Val)
			{
				Out.Append(*Val);
			}
			Pos += 1 + BestGlobal.Len();
			continue;
		}

		// Unknown marker: copy itself and at most next char
		Out.AppendChar(Text[Pos]);
		if (Pos + 1 < Len)
		{
			Out.AppendChar(Text[Pos + 1]);
			Pos += 2;
		}
		else
		{
			Pos += 1;
		}
	}
	return Out;
}
