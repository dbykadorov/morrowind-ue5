#include "UI/MwUiTheme.h"
#include "UI/MwUiAssets.h"
#include "UI/SMwText.h"
#include "Data/MwBitmapFont.h"
#include "Data/MwDataFiles.h"
#include "Engine/Texture2D.h"
#include "HAL/CriticalSection.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "MwLog.h"

namespace
{
	// FontColor_color_<name> of config/fallback.cfg (the settings of the game), 0..255 per channel.
	FLinearColor Ink(const FMwFallback& Settings, const TCHAR* Name, const FLinearColor& Default)
	{
		if (!Settings.Contains(Name))
		{
			return Default;
		}
		const FIntVector C = MwFallback::GetColor(Settings, Name, FIntVector(255, 255, 255));
		return FLinearColor(C.X / 255.f, C.Y / 255.f, C.Z / 255.f);
	}

	// A piece whose texture has no render resource is skipped. Say so once per texture and place, not
	// once per frame: the paint runs every frame and the texture may become ready a frame later.
	void WarnNotReady(const TCHAR* From, const UTexture2D* Texture)
	{
		static FCriticalSection Lock;
		static TSet<FString> Warned;
		const FString Name = Texture ? Texture->GetName() : TEXT("none");
		const FString Key = FString::Printf(TEXT("%s|%s"), From, *Name);
		FScopeLock Scope(&Lock);
		if (Warned.Contains(Key))
		{
			return;
		}
		Warned.Add(Key);
		UE_LOG(LogMw, Warning, TEXT("ui: %s skips '%s': its texture has no render resource yet"), From, *Name);
	}
}

bool FMwUiTheme::Load(const TSharedPtr<const FMwDataFiles>& Files, const FMwFallback& Settings, FString& Error)
{
	if (bLoaded)
	{
		return true;
	}
	if (!Files.IsValid())
	{
		Error = TEXT("no Data Files to read the interface textures from");
		return false;
	}
	Files_ = Files;
	Normal = Ink(Settings, TEXT("fontcolor_color_normal"), Normal);
	NormalOver = Ink(Settings, TEXT("fontcolor_color_normal_over"), NormalOver);
	NormalPressed = Ink(Settings, TEXT("fontcolor_color_normal_pressed"), NormalPressed);
	Active = Ink(Settings, TEXT("fontcolor_color_active"), Active);
	ActiveOver = Ink(Settings, TEXT("fontcolor_color_active_over"), ActiveOver);
	Disabled = Ink(Settings, TEXT("fontcolor_color_disabled"), Disabled);
	Headline = Ink(Settings, TEXT("fontcolor_color_header"), Headline);
	Health = Ink(Settings, TEXT("fontcolor_color_health"), Health);
	Magic = Ink(Settings, TEXT("fontcolor_color_magic"), Magic);
	Fatigue = Ink(Settings, TEXT("fontcolor_color_fatigue"), Fatigue);
	BackgroundRgb = Ink(Settings, TEXT("fontcolor_color_background"), FLinearColor::Black);
	// The alpha of BlackBG: `menu transparency` of the GUI settings (OpenMW's MenuTransparency, default 0.84).
	BackgroundAlpha = FMath::Clamp(MwFallback::GetFloat(Settings, TEXT("MenuTransparency"), 0.84), 0.0, 1.0);

	// The pieces of the skins. A missing one is not fatal: Image() returns null and the element draws without it,
	// which is what a Data Files folder without the interface textures of the game looks like.
	int32 Missing = 0;
	const TArray<const TCHAR*>& Names = TextureNames();
	for (const TCHAR* Name : Names)
	{
		FString Unused;
		if (!UMwUiAssets::Get().LoadTexture(*Files, Name, Unused))
		{
			++Missing;
		}
	}
	if (Missing == Names.Num())
	{
		Error = TEXT("no interface texture of the game in Data Files");
		return false;
	}
	if (Missing)
	{
		UE_LOG(LogMw, Warning, TEXT("ui theme: %d interface texture(s) missing"), Missing);
	}
	// The face of the interface (spec 1: the game's interface uses century_gothic_font_regular at 16).
	FString FontError;
	Font = UMwUiAssets::Get().LoadFont(*Files, TEXT("century_gothic_font_regular"), FontError);
	if (Font.IsValid())
	{
		Atlas = UMwUiAssets::Get().FontAtlas(*Font, FontError);
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("ui theme: %s"), *FontError);
	}
	bLoaded = true;
	// The brushes only exist once the render thread has taken the textures; do that here, before the
	// first widget is built, so no element is ever handed a brush with nothing behind it.
	Prewarm();
	UE_LOG(LogMw, Display, TEXT("ui theme: %d of %d interface textures, ink %s, font %s"), Names.Num() - Missing,
		Names.Num(), *Normal.ToString(), Font.IsValid() ? *Font->Name : TEXT("none"));
	return true;
}

TSharedRef<SMwText> FMwUiTheme::MakeText(const FText& Text, FLinearColor Color, int32 Scale) const
{
	const TSharedRef<SMwText> Widget = SNew(SMwText).Text(Text).Color(Color).Scale(Scale);
	if (Font.IsValid())
	{
		Widget->SetFont(Font, Atlas.Get());
	}
	return Widget;
}

const TArray<const TCHAR*>& FMwUiTheme::TextureNames()
{
	static const TArray<const TCHAR*> Names = {
		TEXT("menu_thick_border_top"), TEXT("menu_thick_border_bottom"), TEXT("menu_thick_border_left"),
		TEXT("menu_thick_border_right"), TEXT("menu_thick_border_top_left_corner"),
		TEXT("menu_thick_border_top_right_corner"), TEXT("menu_thick_border_bottom_left_corner"),
		TEXT("menu_thick_border_bottom_right_corner"),
		TEXT("menu_head_block_middle"), TEXT("menu_head_block_top"), TEXT("menu_head_block_bottom"),
		TEXT("menu_head_block_left"), TEXT("menu_head_block_right"), TEXT("menu_head_block_top_left_corner"),
		TEXT("menu_head_block_top_right_corner"), TEXT("menu_head_block_bottom_left_corner"),
		TEXT("menu_head_block_bottom_right_corner"),
		TEXT("menu_button_frame_top"), TEXT("menu_button_frame_bottom"), TEXT("menu_button_frame_left"),
		TEXT("menu_button_frame_right"), TEXT("menu_button_frame_top_left_corner"),
		TEXT("menu_button_frame_top_right_corner"), TEXT("menu_button_frame_bottom_left_corner"),
		TEXT("menu_button_frame_bottom_right_corner"),
		TEXT("menu_thin_border_top"), TEXT("menu_thin_border_bottom"), TEXT("menu_thin_border_left"),
		TEXT("menu_thin_border_right"), TEXT("menu_thin_border_top_left_corner"),
		TEXT("menu_thin_border_top_right_corner"), TEXT("menu_thin_border_bottom_left_corner"),
		TEXT("menu_thin_border_bottom_right_corner"),
		TEXT("menu_scroll_up"), TEXT("menu_scroll_down"), TEXT("menu_scroll_left"), TEXT("menu_scroll_right"),
		TEXT("menu_scroll_vertbar_vert"), TEXT("menu_scroll_vertbar_top"), TEXT("menu_scroll_vertbar_bottom"),
		TEXT("menu_scroll_scroller_middle"), TEXT("menu_scroll_scroller_top"), TEXT("menu_scroll_scroller_bottom"),
		TEXT("menu_bar_gray"), TEXT("menu_bar_red"), TEXT("menu_bar_green"), TEXT("menu_bar_blue"),
		TEXT("tx_cursor"), TEXT("target")};
	return Names;
}

// A texture made by the runtime loader has no render resource until the render
// thread has taken it. Slate dereferences that resource while painting, so a brush
// is only handed out once the resource exists; the piece shows up a frame later.
bool FMwUiTheme::Ready(UTexture2D* Texture)
{
	if (!IsValid(Texture) || Texture->IsUnreachable() || Texture->HasAnyFlags(RF_BeginDestroyed))
	{
		return false;
	}
	const FTextureResource* Resource = Texture->GetResource();
	return Resource && Resource->GetTexture2DRHI() != nullptr;
}

bool FMwUiTheme::Drawable(const FSlateBrush* Brush)
{
	if (!Brush)
	{
		return false;
	}
	UObject* Object = const_cast<FSlateBrush*>(Brush)->GetResourceObject();
	if (!Object)
	{
		// A brush of nothing at all: the engine would draw a white quad, which is worse than nothing.
		return false;
	}
	if (UTexture2D* Texture = Cast<UTexture2D>(Object))
	{
		if (Ready(Texture))
		{
			return true;
		}
		WarnNotReady(TEXT("paint"), Texture);
		return false;
	}
	// Not one of the textures of the theme (an engine brush): the culling of the engine decides.
	return true;
}

void FMwUiTheme::Prewarm()
{
	if (!bLoaded)
	{
		return;
	}
	// The fix, not a guard around it: the textures of the interface are made on the game thread by
	// UMwUiAssets and the render thread makes their resource. Waiting here means every brush made below,
	// and every window opened in the same frame, paints complete instead of half empty.
	FlushRenderingCommands();
	int32 NoBrush = 0;
	for (const TCHAR* Name : TextureNames())
	{
		if (!Image(FString(Name)))
		{
			++NoBrush;
		}
	}
	UTexture2D* FaceAtlas = Atlas.Get();
	if (FaceAtlas && !Ready(FaceAtlas))
	{
		WarnNotReady(TEXT("font atlas"), FaceAtlas);
	}
	UE_LOG(LogMw, Display, TEXT("ui theme prewarm: %d piece(s) without a brush, font atlas %s"), NoBrush,
		FaceAtlas ? (Ready(FaceAtlas) ? TEXT("ready") : TEXT("not ready")) : TEXT("none"));
}

const FSlateBrush* FMwUiTheme::Image(const FString& Name) const
{
	const FString Key = Name.ToLower();
	if (const TSharedPtr<FSlateBrush>* Found = Brushes_.Find(Key))
	{
		return Found->Get();
	}
	if (!Files_.IsValid())
	{
		return nullptr;
	}
	FString Error;
	UTexture2D* Texture = UMwUiAssets::Get().LoadTexture(*Files_, Name, Error);
	if (!Texture)
	{
		Brushes_.Add(Key, MakeShared<FSlateBrush>());
		return nullptr;
	}
	if (!Ready(Texture))
	{
		WarnNotReady(TEXT("image"), Texture);
		return nullptr;
	}
	return Brushes_.Add(Key, MakeShared<FSlateBrush>(FMwUiBrush::MakeBrush(Texture))).Get();
}

const FSlateBrush* FMwUiTheme::Crop(const FString& Name, float X, float Y, float Width, float Height) const
{
	const FString Key = FString::Printf(TEXT("%s|%0.f,%0.f,%0.f,%0.f"), *Name.ToLower(), X, Y, Width, Height);
	if (const TSharedPtr<FSlateBrush>* Found = Brushes_.Find(Key))
	{
		return Found->Get();
	}
	if (!Files_.IsValid())
	{
		return nullptr;
	}
	FString Error;
	UTexture2D* Texture = UMwUiAssets::Get().LoadTexture(*Files_, Name, Error);
	if (!Texture)
	{
		Brushes_.Add(Key, MakeShared<FSlateBrush>());
		return nullptr;
	}
	if (!Ready(Texture))
	{
		WarnNotReady(TEXT("crop"), Texture);
		return nullptr;
	}
	FSlateBrush Brush = FMwUiBrush::MakeBrush(Texture);
	const float TexW = static_cast<float>(Texture->GetSizeX());
	const float TexH = static_cast<float>(Texture->GetSizeY());
	Brush.SetUVRegion(FBox2f(FVector2f(X / TexW, Y / TexH), FVector2f((X + Width) / TexW, (Y + Height) / TexH)));
	Brush.SetImageSize(FVector2f(Width, Height));
	return Brushes_.Add(Key, MakeShared<FSlateBrush>(MoveTemp(Brush))).Get();
}

const FSlateBrush* FMwUiTheme::Box(const FString& Name, float Left, float Top, float Right, float Bottom) const
{
	const FString Key = FString::Printf(TEXT("%s|%.0f,%.0f,%.0f,%.0f"), *Name.ToLower(), Left, Top, Right, Bottom);
	if (const TSharedPtr<FSlateBrush>* Found = Brushes_.Find(Key))
	{
		return Found->Get();
	}
	if (!Files_.IsValid())
	{
		return nullptr;
	}
	FString Error;
	const UTexture2D* Texture = UMwUiAssets::Get().LoadTexture(*Files_, Name, Error);
	if (!Texture)
	{
		Brushes_.Add(Key, MakeShared<FSlateBrush>());
		return nullptr;
	}
	if (!Ready(const_cast<UTexture2D*>(Texture)))
	{
		WarnNotReady(TEXT("box"), Texture);
		return nullptr;
	}
	return Brushes_.Add(Key, MakeShared<FSlateBrush>(FMwUiBrush::MakeBoxBrush(Texture, Left, Top, Right, Bottom))).Get();
}
