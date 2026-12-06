// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwScriptProfile.h"

namespace MwScriptProfile
{
	namespace
	{
		struct FCounter
		{
			double Ms = 0.0;
			int64 Count = 0;
		};

		FCounter Counters[Slot_Count];
		bool bOn = false;

		const TCHAR* SlotName(ESlot Slot)
		{
			switch (Slot)
			{
			case Slot_CollectRefs: return TEXT("collect");
			case Slot_BeginFrame: return TEXT("begin");
			case Slot_SyncLocals: return TEXT("sync");
			case Slot_CommitLocals: return TEXT("commit");
			case Slot_RunFrame: return TEXT("runframe");
			case Slot_ScriptTree: return TEXT("tree");
			case Slot_RunScript: return TEXT("runscript");
			case Slot_InstanceCopy: return TEXT("inst");
			case Slot_InterpRun: return TEXT("interp");
			case Slot_Variable: return TEXT("var");
			case Slot_Binary: return TEXT("bin");
			case Slot_Call: return TEXT("call");
			case Slot_Note: return TEXT("note");
			case Slot_FindRef: return TEXT("findref");
			default: return TEXT("?");
			}
		}
	}

	bool Enabled()
	{
		return bOn;
	}

	void SetEnabled(bool bEnable)
	{
		bOn = bEnable;
	}

	FScope::~FScope()
	{
		if (bOn)
		{
			FCounter& Counter = Counters[Slot];
			Counter.Ms += FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start);
			++Counter.Count;
		}
	}

	FString SummaryText(int32 Frames)
	{
		const double Per = Frames > 0 ? static_cast<double>(Frames) : 1.0;
		FString Line;
		for (int32 I = 0; I < Slot_Count; ++I)
		{
			const FCounter& Counter = Counters[I];
			Line += FString::Printf(TEXT(" %s_ms=%.4f %s_n=%d"), SlotName(ESlot(I)), Counter.Ms / Per,
				SlotName(ESlot(I)), static_cast<int32>(Counter.Count));
		}
		return Line;
	}

	void Reset()
	{
		for (FCounter& Counter : Counters)
		{
			Counter = FCounter();
		}
	}
}
