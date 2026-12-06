// The class of a reference the player can activate: everything is in the header, the cell fills it in
// (AMwCell::AddActivatable).
#include "World/MwActivatableComponent.h"
#include "Components/BoxComponent.h"

FString UMwActivatableComponent::Describe() const
{
	return FString::Printf(TEXT("%s %s of %s (%s)"), MwActivatableName(Kind), *Id, *CellKey, *BaseId);
}

void UMwActivatableComponent::Retire()
{
	if (Box != nullptr)
	{
		Box->DestroyComponent();
		Box = nullptr;
	}
	DestroyComponent();
}
