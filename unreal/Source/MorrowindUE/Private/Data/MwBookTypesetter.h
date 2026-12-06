// Book layout for styled bitmap text and links.
#pragma once

#include "CoreMinimal.h"
#include "Data/MwJournal.h"

struct FMwBitmapFont;

namespace MwBook
{
	// Text and horizontal bounds of a styled run.
	struct FRun
	{
		FString Text;
		// Style identifier for the book renderer.
		FString Style;
		// The topic a click on a link asks; empty for plain text.
		FString Link;
		int32 Left = 0;
		int32 Right = 0;
	};

	struct FLine
	{
		TArray<FRun> Runs;
		int32 Top = 0;
		int32 Bottom = 0;
		// Horizontal bounds after alignment.
		int32 Left = 0;
		int32 Right = 0;
		// The kind of the section the line belongs to ("entry", "title", "index column", ...).
		FString Section;
	};

	struct FPage
	{
		// Vertical page bounds in document coordinates.
		int32 Top = 0;
		int32 Bottom = 0;
		TArray<FLine> Lines;
	};

	struct FBook
	{
		int32 PageWidth = 0;
		int32 PageHeight = 0;
		int32 LineHeight = 0;
		int32 Sections = 0;
		TArray<FPage> Pages;

		int32 PageCount() const { return Pages.Num(); }
	};

	// Wrap and paginate styled sections. Flow mode lets a section start on one page and finish on another.
	FBook Typeset(const FMwBitmapFont& Font, TConstArrayView<MwJournal::FSection> View,
				  int32 PageWidth, int32 PageHeight, int32 LineHeight = MwJournal::LineHeight, bool bFlow = false);

	// The same, for a TArray view.
	inline FBook Typeset(const FMwBitmapFont& Font, const MwJournal::FView& View,
						 int32 PageWidth, int32 PageHeight, int32 LineHeight = MwJournal::LineHeight, bool bFlow = false)
	{
		return Typeset(Font, TConstArrayView<MwJournal::FSection>(View), PageWidth, PageHeight, LineHeight, bFlow);
	}
}
