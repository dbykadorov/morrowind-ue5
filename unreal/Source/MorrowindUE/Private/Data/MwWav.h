#pragma once

#include "CoreMinimal.h"

// A PCM WAV file of the game (tools/tes3tool/wav.py): 1 or 2 channels, 8 or 16 bit; samples are signed 16 bit,
// interleaved by channel.
struct FMwWav
{
	int32 Channels = 0;
	int32 Rate = 0;
	// Sample frames: Samples.Num() / Channels.
	int32 Frames = 0;
	TArray<int16> Samples;
};

// False with Error (the text of wav.py's WavError) when the bytes are not a PCM WAV this reader understands.
bool MwParseWav(TConstArrayView<uint8> Bytes, FMwWav& Out, FString& Error);
// The largest absolute sample value, 0 without samples.
int32 MwWavPeak(const FMwWav& Wav);
