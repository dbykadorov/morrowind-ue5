#include "Data/MwFallback.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	// Lines of Text split at '\n', each one trimmed at both ends (spaces, tabs and '\r').
	TArray<FString> Lines(const FString& Text)
	{
		TArray<FString> Out;
		Text.ParseIntoArray(Out, TEXT("\n"), false);
		for (FString& Line : Out)
		{
			Line = Line.TrimStartAndEnd();
		}
		return Out;
	}

	// Digits with an optional sign: IsNumeric() alone rejects '-', which Python float() and int() accept.
	FString SignPart(const FString& Value, bool& bHasSign)
	{
		bHasSign = !Value.IsEmpty() && (Value[0] == TEXT('-') || Value[0] == TEXT('+'));
		return bHasSign ? Value.Mid(1) : Value;
	}

	// Python float(): a number, e.g. ".5"; "abc" is not one.
	bool IsNumber(const FString& Value)
	{
		bool bHasSign = false;
		const FString Digits = SignPart(Value, bHasSign);
		return !Digits.IsEmpty() && Digits.IsNumeric();
	}

	// Python int(): digits with an optional sign, no decimal point.
	bool IsInteger(const FString& Value)
	{
		bool bHasSign = false;
		const FString Digits = SignPart(Value, bHasSign);
		return !Digits.IsEmpty() && Digits.IsNumeric() && !Digits.Contains(TEXT("."));
	}
}

FMwFallback MwFallback::ParseCfg(const FString& Text)
{
	FMwFallback Settings;
	for (const FString& Line : Lines(Text))
	{
		if (!Line.StartsWith(TEXT("fallback=")))
		{
			continue;
		}
		const FString Rest = Line.Mid(9);
		const int32 Comma = Rest.Find(TEXT(","));
		if (Comma == INDEX_NONE)
		{
			continue;
		}
		const FString Key = Rest.Left(Comma).TrimStartAndEnd().ToLower();
		if (Key.IsEmpty())
		{
			continue;
		}
		// A later line replaces an earlier one with the same key.
		Settings.Add(Key, Rest.Mid(Comma + 1).TrimStartAndEnd());
	}
	return Settings;
}

FMwFallback MwFallback::ParseIni(const FString& Text)
{
	FMwFallback Settings;
	FString Section;
	for (const FString& Line : Lines(Text))
	{
		if (Line.IsEmpty() || Line.StartsWith(TEXT(";")))
		{
			continue;
		}
		if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")))
		{
			Section = Line.Mid(1, Line.Len() - 2).TrimStartAndEnd();
			continue;
		}
		const int32 Equals = Line.Find(TEXT("="));
		if (Equals == INDEX_NONE)
		{
			continue;
		}
		const FString Key = Line.Left(Equals).TrimStartAndEnd();
		if (Key.IsEmpty() || Section.IsEmpty())
		{
			continue;
		}
		const FString Full = (Section + TEXT("_") + Key).Replace(TEXT(" "), TEXT("_")).ToLower();
		Settings.Add(Full, Line.Mid(Equals + 1).TrimStartAndEnd());
	}
	return Settings;
}

FMwFallback MwFallback::Merged(const FMwFallback& Base, const FMwFallback& Override)
{
	FMwFallback Settings = Base;
	for (const auto& Pair : Override)
	{
		Settings.Add(Pair.Key, Pair.Value);
	}
	return Settings;
}

double MwFallback::GetFloat(const FMwFallback& Settings, const FString& Key, double Default)
{
	const FString* Value = Settings.Find(Key.ToLower());
	if (!Value)
	{
		return Default;
	}
	const FString Text = Value->TrimStartAndEnd();
	if (!IsNumber(Text))
	{
		return Default;
	}
	return FCString::Atod(*Text);
}

FIntVector MwFallback::GetColor(const FMwFallback& Settings, const FString& Key, const FIntVector& Default)
{
	const FString* Value = Settings.Find(Key.ToLower());
	if (!Value)
	{
		return Default;
	}
	TArray<FString> Parts;
	Value->TrimStartAndEnd().ParseIntoArray(Parts, TEXT(","), false);
	if (Parts.Num() != 3)
	{
		return Default;
	}
	FIntVector Color = Default;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FString Part = Parts[Index].TrimStartAndEnd();
		if (!IsInteger(Part))
		{
			return Default;
		}
		const int32 Component = FCString::Atoi(*Part);
		if (Index == 0)
		{
			Color.X = Component;
		}
		else if (Index == 1)
		{
			Color.Y = Component;
		}
		else
		{
			Color.Z = Component;
		}
	}
	return Color;
}

bool MwFallback::Load(const FString& CfgPath, const FString& IniPath, FMwFallback& Out)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *CfgPath))
	{
		return false;
	}
	Out = ParseCfg(Text);
	if (IniPath.IsEmpty() || !IFileManager::Get().FileExists(*IniPath))
	{
		return true;
	}
	if (!FFileHelper::LoadFileToString(Text, *IniPath))
	{
		return true;
	}
	Out = Merged(Out, ParseIni(Text));
	return true;
}
