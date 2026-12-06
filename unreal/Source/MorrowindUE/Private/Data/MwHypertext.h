#pragma once

#include "CoreMinimal.h"

// Topic links and variable substitution for dialogue and journal text.
namespace MwHypertext
{
	// Misc::StringUtils::toLower of components/misc/stringops.hpp: A-Z only, byte-wise. Anything else - non-ASCII
	// included - is left as it is for keyword and variable matching.
	TCHAR ToLower(TCHAR C);
	FString LowerCase(const FString& Text);

	// Misc::StringUtils::ciEqual, and the compare ciLess that the list of available topics is sorted with.
	bool CiEqual(const FString& Left, const FString& Right);
	bool CiLess(const FString& Left, const FString& Right);

	// The character the Construction Set puts in front of the standard form of a topic id in a translated link
	// (specialPseudoAsteriskCharacter of dialogue.cpp and journalviewmodel.cpp).
	constexpr TCHAR PseudoAsterisk = static_cast<TCHAR>(127);

	// Half-open range of one match and its registered value.
	struct FMatch
	{
		int32 Begin = 0;
		int32 End = 0;
		FString Value;
	};

	class FKeywordSearch
	{
	public:
		// Empty keys are ignored. A duplicate ASCII-normalized key is rejected and keeps its first value.
		bool Seed(const FString& Keyword, const FString& Value);
		void SeedAll(TConstArrayView<FString> Keywords);
		void Clear();
		bool ContainsKeyword(const FString& Keyword, FString& OutValue) const;

		// Whole keywords can match inside a word. Overlaps favor length and then the earlier start.
		TArray<FMatch> Highlight(const FString& Text) const;

	private:
		struct FKeywordKeyFuncs : TDefaultMapHashableKeyFuncs<FString, FString, false>
		{
			static bool Matches(const FString& A, const FString& B)
			{
				return A.Equals(B, ESearchCase::CaseSensitive);
			}
		};
		TMap<FString, FString, FDefaultSetAllocator, FKeywordKeyFuncs> KeywordsByText;
		TMap<TCHAR, TArray<int32>> LengthsByInitial;
	};

	// Display and topic id of one marked span in the output text.
	struct FMarkupSpan
	{
		FString Display;
		int32 Begin = 0;
		int32 End = 0;
		FString Topic;
	};

	// Strip delimiters and append half-open spans. Literal text is read once from the input.
	FString StripTopicMarkup(const FString& Text, TArray<FMarkupSpan>& OutSpans);

	// What the laid out text is cut into: plain text, a run the keyword search linked, and a run an explicit
	// @...# span linked.
	enum class ERunKind : uint8 { Plain, Keyword, Explicit };
	FString RunKindName(ERunKind Kind);

	struct FRun
	{
		FString Text;
		ERunKind Kind = ERunKind::Plain;
		FString Topic;   // the topic id the run links to; empty for a plain run
	};

	// Response::write over `OfferedTopics`, the topics the window offers (DialogueManager::getAvailableTopics:
	// the topics this actor answers that the player has heard). The markup goes away either way; with no
	// translation loaded - the English original - the stripped text is handed to the keyword search and every
	// match becomes a link, and only with a translation are the explicit spans the links.
	TArray<FRun> DialogueRuns(const FString& Text, TConstArrayView<FString> OfferedTopics,
							 bool bHasTranslation = false);

	// JournalViewModelImpl::visitSpans over `LoggedTopics`, the topics that were logged (Journal::topicBegin).
	// An explicit span is a link when containsKeyword finds what it names; otherwise the entry is highlighted
	// with the same search.
	TArray<FRun> JournalRuns(const FString& Text, TConstArrayView<FString> LoggedTopics,
							 bool bHasTranslation = false);

	// The values fixDefines puts in place of a name. A name mapped to an unset value is the getter that throws
	// (an actor with no faction asked for %PCRank): the name is matched and consumed, and nothing is put in its
	// place. A name that is not in the map is unknown, which does the same.
	struct FTextVariables
	{
		TMap<FString, TOptional<FString>> Values;
	};

	// The names of the if-chain of fixDefinesReal, in its order: the longer name before the shorter one where
	// they overlap ("nextpcrank" before "pcrank", "pcname" before "name"). A name matches by prefix, so
	// "%racecar" is the "race" variable followed by "car".
	const TArray<FString>& VariableNames();

	// The sample values of the first scene of tools/tes3tool/hypertext.py: the male Dark Elf of
	// dialogue.first_scene_player talking to Fargoth, who is in no faction, so the four rank and faction names
	// and %Faction are the throw path.
	FTextVariables DefaultVariables();

	// Substitute the longest matching built-in name, or a global if no built-in matches.
	// Unknown markers and the single character immediately after them remain literal.
	FString FixDefines(const FString& Text, const FTextVariables& Values, bool bDialogue = true,
					   const TMap<FString, FString>* Globals = nullptr);
}
