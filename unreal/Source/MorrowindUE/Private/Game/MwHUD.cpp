#include "Game/MwHUD.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"

void AMwHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}
	if (!bVisible)
	{
		// The crosshair, the label under it and the messages are Slate now (UI/MwUiHud.cpp): the canvas draws
		// nothing while the interface has them.
		return;
	}
	DrawRect(FLinearColor::Black, 0, 0, Canvas->SizeX, Canvas->SizeY);
	float W, H;
	GetTextSize(Message, W, H, GEngine->GetLargeFont());
	DrawText(Message, bError ? FLinearColor(1.f, 0.4f, 0.3f) : FLinearColor::White, (Canvas->SizeX - W) * 0.5f, (Canvas->SizeY - H) * 0.5f, GEngine->GetLargeFont());
}
