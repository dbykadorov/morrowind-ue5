// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"

/* Where the script time of a frame goes (runtime step 25 portion 4, decision 6 of
   docs/design/2026-10-23-runtime-step25-object-scripts-design.md: the scripts must stay under 0.5 ms a frame).
   The frame line of UMwWorldSubsystem::RunScripts only says what `RunFrame` cost; this says what the parts of
   the frame cost - collecting the references, the frame world's BeginFrame, the interpreter and its parts, the
   world calls a script makes - so a hot spot is named instead of guessed at.

   It is the cheap form of SCOPE_CYCLE_COUNTER: one slot, two reads of the cycle counter, one add. With the
   profile off a scope is one branch. The counters are game-thread only, and the 10 s summary of the loader
   prints them (`mw.script_profile 1` turns them on). */

namespace MwScriptProfile
{
	// The regions that are timed. The order is the order of the summary line.
	enum ESlot : int32
	{
		Slot_CollectRefs = 0,	// UMwWorldSubsystem::CollectScriptRefs
		Slot_BeginFrame,		// FMwScriptWorld::BeginFrame
		Slot_SyncLocals,		// its SyncLocals part
		Slot_CommitLocals,		// the locals written back after the frame
		Slot_RunFrame,			// MwScriptFrame::RunFrame (the number the frame line already shows)
		Slot_ScriptTree,		// the body of the script taken from the cache
		Slot_RunScript,			// MwScriptFrame::RunScript of one script: the walk and what is around it
		Slot_InstanceCopy,		// the locals copied in and out of one interpreter
		Slot_InterpRun,			// FInterpreter::Run of one script
		Slot_Variable,			// a variable read: the locals, the globals, the unknown name
		Slot_Binary,			// a binary operator
		Slot_Call,				// an instruction or a function call, arguments included
		Slot_Note,				// an action log entry built and stored
		Slot_FindRef,			// a world call that looks a reference up (GetDistance, GetDisabled, ...)
		Slot_Count
	};

	// Off unless `mw.script_profile 1` asked for it.
	bool Enabled();
	void SetEnabled(bool bOn);

	// One timed region.
	struct FScope
	{
		explicit FScope(ESlot InSlot) : Slot(InSlot)
		{
			if ((bOn = Enabled()))
			{
				Start = FPlatformTime::Cycles64();
			}
		}
		~FScope();

		ESlot Slot;
		bool bOn = false;
		uint64 Start = 0;
	};

	/* The counters of the last window as one line for the log: `collect_ms=.. collect_n=.. begin_ms=..` and so
	   on, the ms per frame of each region. The window is the 10 s of the script summary. */
	FString SummaryText(int32 Frames);
	// Start the window again (the loader calls it with its own counters).
	void Reset();
}
