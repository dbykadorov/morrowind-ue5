#include "World/MwTerrainGroundComponent.h"
#include "Components/PrimitiveComponent.h"

TArray<UPrimitiveComponent*> UMwTerrainGroundComponent::GetTerrainPrimitives() const
{
	TArray<UPrimitiveComponent*> Result;
	if (Terrain)
	{
		Result.Add(Terrain);
	}
	return Result;
}

FBox2D UMwTerrainGroundComponent::GetTerrainBounds() const
{
	if (!Terrain)
	{
		return FBox2D(ForceInitToZero);
	}
	const FBox Box = Terrain->Bounds.GetBox();
	return FBox2D(FVector2D(Box.Min), FVector2D(Box.Max));
}
