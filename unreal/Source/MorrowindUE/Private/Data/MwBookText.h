#pragma once
#include "CoreMinimal.h"
#include "Data/MwJournal.h"

namespace MwBookText
{
	// One text or image block of a book.
	struct FBlock
	{
		FString Text;
		FString Align = TEXT("left");   // "left", "center" or "right"
		bool bImage = false;
		FString ImageSrc;
		int32 ImageWidth = 0;
		int32 ImageHeight = 0;
	};

	// The bytes 0x80..0x9F of a Latin-1 read string as the WINDOWS-1252 signs they are (0x93 -> U+201C ...).
	FString FromWindows1252(const FString& Text);
	// The text and image blocks of a book, in order. The markup is decoded as WINDOWS-1252 first; plain text is
	// preserved as written, and each text or image block is emitted.
	TArray<FBlock> Parse(const FString& Markup);
	// The blocks for MwBook::Typeset: one section per text block (Kind "book", Gap 0, Align of the block), its
	// text split at '\n' into body runs with a run {bBreak = true} between two pieces (an empty piece adds only
	// the break). Picture blocks are left out.
	MwJournal::FView Sections(const TArray<FBlock>& Blocks);
}
