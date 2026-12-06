#include "Data/MwMaterialDesc.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// A blended material whose texture has at least this share of fully clear pixels is a cut-out.
	constexpr double CutoutClearFraction = 0.05;

	TSharedPtr<FJsonObject> Parse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root))
		{
			return nullptr;
		}
		return Root;
	}
}

FString MwTextureKey(const FString& Name)
{
	FString Path = Name.Replace(TEXT("\\"), TEXT("/")).TrimStartAndEnd().ToLower();
	Path.RemoveFromStart(TEXT("textures/"));
	FString Folder, File = Path;
	int32 Slash;
	if (Path.FindLastChar(TEXT('/'), Slash))
	{
		Folder = Path.Left(Slash);
		File = Path.Mid(Slash + 1);
	}
	int32 Dot;
	if (File.FindLastChar(TEXT('.'), Dot))
	{
		File.LeftInline(Dot);
	}
	FString Key = Folder.IsEmpty() ? File : Folder + TEXT("/") + File;
	for (TCHAR& C : Key)
	{
		if (!((C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_' || C == '/'))
		{
			C = '_';
		}
	}
	return Key;
}

EMwAlpha MwAlphaMode(const FString& Alpha, const FMwTextureInfo& Info)
{
	if (Alpha == TEXT("test"))
	{
		return EMwAlpha::Mask;
	}
	if (Alpha == TEXT("blend"))
	{
		if (Info.Clear >= CutoutClearFraction)
		{
			return EMwAlpha::Mask;
		}
		return Info.Opaque >= 1.0 ? EMwAlpha::Opaque : EMwAlpha::Blend;
	}
	return EMwAlpha::Opaque;
}

const TCHAR* MwAlphaName(EMwAlpha Mode)
{
	return Mode == EMwAlpha::Mask ? TEXT("mask") : Mode == EMwAlpha::Blend ? TEXT("blend") : TEXT("opaque");
}

FString MwInstanceKey(const FString& TextureKey, EMwAlpha Mode, bool bVertexColors)
{
	return FString::Printf(TEXT("MI_%s_%s%s"), *TextureKey.Replace(TEXT("/"), TEXT("__")), MwAlphaName(Mode), bVertexColors ? TEXT("_vc") : TEXT(""));
}

bool MwParseSlots(const FString& Json, TMap<FName, FMwSlotDesc>& Out, FString& Error)
{
	const TSharedPtr<FJsonObject> Root = Parse(Json);
	const TSharedPtr<FJsonObject>* Slots = nullptr;
	if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("slots"), Slots) || Slots == nullptr || !Slots->IsValid())
	{
		Error = TEXT("material description has no slots");
		return false;
	}
	TMap<FName, FMwSlotDesc> Parsed;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Slots)->Values)
	{
		const TSharedPtr<FJsonObject>* S = nullptr;
		if (!Pair.Value.IsValid() || !Pair.Value->TryGetObject(S) || S == nullptr || !S->IsValid())
		{
			Error = FString::Printf(TEXT("material slot %s is not an object"), *Pair.Key);
			return false;
		}
		FMwSlotDesc Desc;
		(*S)->TryGetStringField(TEXT("alpha"), Desc.Alpha);
		(*S)->TryGetStringField(TEXT("texture"), Desc.Texture);
		(*S)->TryGetBoolField(TEXT("vertex_colors"), Desc.bVertexColors);
		(*S)->TryGetBoolField(TEXT("two_sided"), Desc.bTwoSided);
		Parsed.Add(FName(*Pair.Key), Desc);
	}
	Out = MoveTemp(Parsed);
	return true;
}

bool MwParseTextureInfo(const FString& Json, FMwTextureInfo& Out, FString& Error)
{
	const TSharedPtr<FJsonObject> Root = Parse(Json);
	const TSharedPtr<FJsonObject>* Alpha = nullptr;
	if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("alpha"), Alpha) || Alpha == nullptr || !Alpha->IsValid())
	{
		Error = TEXT("texture description has no alpha statistics");
		return false;
	}
	FMwTextureInfo Parsed;
	(*Alpha)->TryGetNumberField(TEXT("opaque"), Parsed.Opaque);
	(*Alpha)->TryGetNumberField(TEXT("clear"), Parsed.Clear);
	(*Alpha)->TryGetNumberField(TEXT("partial"), Parsed.Partial);
	Out = Parsed;
	return true;
}
