#include "Data/MwMp3.h"

THIRD_PARTY_INCLUDES_START
#include "minimp3/minimp3.h"
THIRD_PARTY_INCLUDES_END

struct FMwMp3Stream::FDecoder
{
	mp3dec_t Dec;
};

FMwMp3Stream::FMwMp3Stream() = default;
FMwMp3Stream::~FMwMp3Stream() = default;

bool FMwMp3Stream::Open(TArray<uint8>&& InBytes, FString& Error)
{
	Bytes = MoveTemp(InBytes);
	Decoder = MakeUnique<FDecoder>();
	Channels = 0;
	Rate = 0;
	Rewind();
	// The first frame gives the format; tags and junk before it are skipped by the decoder.
	TArray<int16> First;
	if (!Decode(First, 1) || Channels <= 0 || Rate <= 0)
	{
		Channels = 0;
		Rate = 0;
		Error = TEXT("no MP3 frame in the file");
		return false;
	}
	Rewind();
	return true;
}

void FMwMp3Stream::Rewind()
{
	Position = 0;
	if (Decoder)
	{
		mp3dec_init(&Decoder->Dec);
	}
}

bool FMwMp3Stream::Decode(TArray<int16>& Out, int32 MinSamples)
{
	if (!Decoder)
	{
		return false;
	}
	const int32 Before = Out.Num();
	int16 Frame[MINIMP3_MAX_SAMPLES_PER_FRAME];
	while (Out.Num() - Before < MinSamples && Position < Bytes.Num())
	{
		mp3dec_frame_info_t Info;
		const int32 Left = static_cast<int32>(FMath::Min<int64>(Bytes.Num() - Position, MAX_int32));
		const int32 Samples = mp3dec_decode_frame(&Decoder->Dec, Bytes.GetData() + Position, Left, Frame, &Info);
		if (Info.frame_bytes <= 0)
		{
			// Nothing more that looks like a frame.
			Position = Bytes.Num();
			break;
		}
		Position += Info.frame_bytes;
		if (Samples > 0)
		{
			Channels = Info.channels;
			Rate = Info.hz;
			Out.Append(Frame, Samples * Info.channels);
		}
	}
	return Out.Num() > Before;
}

bool MwMp3Measure(TArray<uint8>&& Bytes, int64& OutFrames, int32& OutChannels, int32& OutRate, FString& Error)
{
	FMwMp3Stream Stream;
	if (!Stream.Open(MoveTemp(Bytes), Error))
	{
		return false;
	}
	OutFrames = 0;
	TArray<int16> Chunk;
	while (Stream.Decode(Chunk, 1 << 16))
	{
		OutFrames += Chunk.Num() / FMath::Max(Stream.GetChannels(), 1);
		Chunk.Reset();
	}
	OutChannels = Stream.GetChannels();
	OutRate = Stream.GetRate();
	return true;
}
