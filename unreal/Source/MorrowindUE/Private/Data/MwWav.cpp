#include "Data/MwWav.h"

namespace
{
	// One chunk of the file: id and the body as it is present in the bytes (a body is cut at the end of the file).
	struct WavChunk
	{
		uint8 Id[4] = {0, 0, 0, 0};
		int32 BodyStart = 0;
		int32 BodySize = 0;
	};

	// Little-endian values of the file (the target is little-endian).
	uint32 WavReadU32(const uint8* P)
	{
		uint32 Value = 0;
		FMemory::Memcpy(&Value, P, sizeof(uint32));
		return Value;
	}

	uint16 WavReadU16(const uint8* P)
	{
		uint16 Value = 0;
		FMemory::Memcpy(&Value, P, sizeof(uint16));
		return Value;
	}

	int16 WavReadI16(const uint8* P)
	{
		int16 Value = 0;
		FMemory::Memcpy(&Value, P, sizeof(int16));
		return Value;
	}

	bool WavHasId(TConstArrayView<uint8> Bytes, int32 Offset, const char* Id)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			if (Bytes[Offset + i] != static_cast<uint8>(Id[i]))
			{
				return false;
			}
		}
		return true;
	}

	bool WavChunkIs(const WavChunk& Chunk, const char* Id)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			if (Chunk.Id[i] != static_cast<uint8>(Id[i]))
			{
				return false;
			}
		}
		return true;
	}
}

bool MwParseWav(TConstArrayView<uint8> Bytes, FMwWav& Out, FString& Error)
{
	Out = FMwWav();
	Error = FString();

	if (Bytes.Num() < 12 || !WavHasId(Bytes, 0, "RIFF") || !WavHasId(Bytes, 8, "WAVE"))
	{
		Error = TEXT("not a RIFF WAVE file");
		return false;
	}

	// All chunks of the file in file order.
	const int64 Total = Bytes.Num();
	TArray<WavChunk> Chunks;
	int64 Off = 12;
	while (Off + 8 <= Total)
	{
		WavChunk Chunk;
		for (int32 i = 0; i < 4; ++i)
		{
			Chunk.Id[i] = Bytes[static_cast<int32>(Off) + i];
		}
		const uint32 Size = WavReadU32(Bytes.GetData() + static_cast<int32>(Off) + 4);
		const int64 BodyStart = Off + 8;
		// Some files of the game have a wrong size in the header: the body is cut at the end of the bytes.
		const int64 BodySize = BodyStart + static_cast<int64>(Size) <= Total ? static_cast<int64>(Size) : Total - BodyStart;
		Chunk.BodyStart = static_cast<int32>(BodyStart);
		Chunk.BodySize = static_cast<int32>(BodySize);
		Chunks.Add(Chunk);

		Off += 8 + static_cast<int64>(Size);
		if (Size % 2)
		{
			Off += 1;  // an odd chunk size is followed by one pad byte
		}
	}

	const WavChunk* Fmt = nullptr;
	for (const WavChunk& Chunk : Chunks)
	{
		if (WavChunkIs(Chunk, "fmt "))
		{
			Fmt = &Chunk;
			break;
		}
	}
	if (!Fmt || Fmt->BodySize < 16)
	{
		Error = TEXT("no fmt chunk");
		return false;
	}

	const uint8* FmtBody = Bytes.GetData() + Fmt->BodyStart;
	const uint16 Tag = WavReadU16(FmtBody);
	const uint16 Channels = WavReadU16(FmtBody + 2);
	const uint32 Rate = WavReadU32(FmtBody + 4);
	const uint16 Bits = WavReadU16(FmtBody + 14);

	if (Tag != 1)
	{
		Error = FString::Printf(TEXT("format %u is not PCM"), static_cast<uint32>(Tag));
		return false;
	}
	if (Channels != 1 && Channels != 2)
	{
		Error = FString::Printf(TEXT("%u channels"), static_cast<uint32>(Channels));
		return false;
	}
	if (Bits != 8 && Bits != 16)
	{
		Error = FString::Printf(TEXT("%u bits per sample"), static_cast<uint32>(Bits));
		return false;
	}
	if (Rate == 0)
	{
		Error = TEXT("rate 0");
		return false;
	}

	// The data chunk may come before fmt, so all chunks are walked first and the data is decoded after.
	const WavChunk* Data = nullptr;
	for (const WavChunk& Chunk : Chunks)
	{
		if (WavChunkIs(Chunk, "data"))
		{
			Data = &Chunk;
			break;
		}
	}
	if (!Data)
	{
		Error = TEXT("no data chunk");
		return false;
	}

	const uint8* Payload = Bytes.GetData() + Data->BodyStart;
	if (Bits == 16)
	{
		const int32 Whole = Data->BodySize / 2 * 2;  // a trailing odd byte is not a sample and is dropped
		Out.Samples.Reserve(Whole / 2);
		for (int32 i = 0; i < Whole; i += 2)
		{
			Out.Samples.Add(WavReadI16(Payload + i));
		}
	}
	else
	{
		Out.Samples.Reserve(Data->BodySize);
		for (int32 i = 0; i < Data->BodySize; ++i)
		{
			Out.Samples.Add(static_cast<int16>((static_cast<int32>(Payload[i]) - 128) * 256));
		}
	}

	// An incomplete last frame is dropped.
	const int32 ChannelCount = static_cast<int32>(Channels);
	Out.Samples.SetNum(Out.Samples.Num() / ChannelCount * ChannelCount);

	Out.Channels = ChannelCount;
	Out.Rate = static_cast<int32>(Rate);
	Out.Frames = Out.Samples.Num() / ChannelCount;
	return true;
}

int32 MwWavPeak(const FMwWav& Wav)
{
	int32 Peak = 0;
	for (int16 Sample : Wav.Samples)
	{
		// abs(-32768) is 32768, so the value is computed in int32.
		const int32 Value = static_cast<int32>(Sample);
		const int32 Absolute = Value < 0 ? -Value : Value;
		if (Absolute > Peak)
		{
			Peak = Absolute;
		}
	}
	return Peak;
}
