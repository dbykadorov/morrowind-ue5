#include "Data/MwSoundArgs.h"

namespace
{
	// A plain number: IsNumeric() is false for "abc" and "1x" and true for the empty string, which is rejected too.
	bool SoundArgsNumber(const FString& Text, double& OutValue)
	{
		if (Text.IsEmpty() || !Text.IsNumeric())
		{
			return false;
		}
		OutValue = FCString::Atod(*Text);
		return true;
	}

	// An argument without the double quotes the console kept in it.
	FString SoundArgsClean(const FString& Arg)
	{
		return Arg.Replace(TEXT("\""), TEXT("")).TrimStartAndEnd();
	}
}

namespace MwSoundArgs
{
	bool Volume(const FString& Arg, double& OutVolume)
	{
		double Value = 0.0;
		if (!SoundArgsNumber(Arg.TrimStartAndEnd(), Value) || Value < 0.0 || Value > 1.0)
		{
			return false;
		}
		OutVolume = Value;
		return true;
	}

	bool Sound(const TArray<FString>& Args, FString& OutId, double& OutVolume)
	{
		if (Args.IsEmpty())
		{
			return false;
		}

		// The parts of the id and the volume of the last argument, kept until both are good.
		TArray<FString> Parts;
		double Share = 1.0;
		for (int32 I = 0; I < Args.Num(); ++I)
		{
			const FString Arg = SoundArgsClean(Args[I]);
			if (I == Args.Num() - 1 && Arg.StartsWith(TEXT("volume="), ESearchCase::IgnoreCase))
			{
				double Value = 0.0;
				if (!Volume(Arg.Mid(7), Value))
				{
					return false;
				}
				Share = Value;
				continue;
			}
			if (!Arg.IsEmpty())
			{
				Parts.Add(Arg);
			}
		}

		if (Parts.IsEmpty())
		{
			return false;
		}

		OutId = FString::Join(Parts, TEXT(" "));
		OutVolume = Share;
		return true;
	}
}
