#include "Data/MwWeatherArgs.h"

namespace
{
	// A plain number: IsNumeric() is false for "abc" and "1x" and true for the empty string, which is rejected too.
	bool WeatherArgsNumber(const FString& Text, double& OutValue)
	{
		if (Text.IsEmpty() || !Text.IsNumeric())
		{
			return false;
		}
		OutValue = FCString::Atod(*Text);
		return true;
	}

	// Only digits, so that "-1" and "2.5" are not read as ids.
	bool WeatherArgsAllDigits(const FString& Text)
	{
		if (Text.IsEmpty())
		{
			return false;
		}
		for (const TCHAR C : Text)
		{
			if (!FChar::IsDigit(C))
			{
				return false;
			}
		}
		return true;
	}
}

namespace MwWeatherArgs
{
	bool Hour(const FString& Arg, double& OutHour)
	{
		const FString Text = Arg.TrimStartAndEnd();
		const FString Value = Text.StartsWith(TEXT("hour="), ESearchCase::IgnoreCase) ? Text.Mid(5) : Text;
		double Hour = 0.0;
		if (!WeatherArgsNumber(Value, Hour) || Hour < 0.0 || Hour >= 24.0)
		{
			return false;
		}
		OutHour = Hour;
		return true;
	}

	bool Timescale(const FString& Arg, double& OutTimescale)
	{
		const FString Text = Arg.TrimStartAndEnd();
		double Value = 0.0;
		if (!WeatherArgsNumber(Text, Value) || Value < 0.0)
		{
			return false;
		}
		OutTimescale = Value;
		return true;
	}

	bool Weather(const FString& Arg, TConstArrayView<FString> Names, int32& OutId)
	{
		const FString Text = Arg.TrimStartAndEnd();
		if (WeatherArgsAllDigits(Text))
		{
			const int32 Id = FCString::Atoi(*Text);
			if (Id >= Names.Num())
			{
				return false;
			}
			OutId = Id;
			return true;
		}
		for (int32 I = 0; I < Names.Num(); ++I)
		{
			if (Text.Equals(Names[I], ESearchCase::IgnoreCase))
			{
				OutId = I;
				return true;
			}
		}
		return false;
	}
}
