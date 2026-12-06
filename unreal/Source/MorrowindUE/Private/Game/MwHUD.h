#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MwHUD.generated.h"

// The loading screen and fatal errors of the canvas. The crosshair, the label under it and the messages are
// Slate now (UI/MwUiHud.cpp, runtime step 21 portion 3); only what must show when the interface itself failed
// stays here.
UCLASS()
class AMwHUD : public AHUD
{
	GENERATED_BODY()

public:
	void SetLoading(const FString& Text) { Message = Text; bError = false; bVisible = true; }
	void SetError(const FString& Text) { Message = Text; bError = true; bVisible = true; }
	void Clear() { bVisible = false; }

	virtual void DrawHUD() override;

private:
	FString Message;
	bool bError = false;
	bool bVisible = false;
};
