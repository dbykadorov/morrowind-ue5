#pragma once

#include "CoreMinimal.h"

// An MP3 file decoded frame by frame with minimp3 (ThirdParty/minimp3, public domain): the music of the game is
// streamed, never held decoded as a whole. Samples are signed 16 bit, interleaved by channel.
class FMwMp3Stream
{
public:
	FMwMp3Stream();
	~FMwMp3Stream();
	FMwMp3Stream(const FMwMp3Stream&) = delete;
	FMwMp3Stream& operator=(const FMwMp3Stream&) = delete;

	// Takes the bytes of the file and reads its first frame: false with Error when there is none.
	bool Open(TArray<uint8>&& InBytes, FString& Error);
	// Appends at least MinSamples samples to Out (whole frames), fewer at the end of the file; false when nothing
	// was decoded: the end.
	bool Decode(TArray<int16>& Out, int32 MinSamples);
	// Back to the first frame.
	void Rewind();

	int32 GetChannels() const { return Channels; }
	int32 GetRate() const { return Rate; }
	bool IsOpen() const { return Rate > 0; }

private:
	struct FDecoder;
	TUniquePtr<FDecoder> Decoder;
	TArray<uint8> Bytes;
	int64 Position = 0;
	int32 Channels = 0;
	int32 Rate = 0;
};

// The whole file: number of sample frames, channels and rate; false with Error when it has no frame. For
// mw.verify_sounds and tests (decodes everything, keeps nothing).
bool MwMp3Measure(TArray<uint8>&& Bytes, int64& OutFrames, int32& OutChannels, int32& OutRate, FString& Error);
