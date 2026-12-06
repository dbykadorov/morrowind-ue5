#pragma once

#include "CoreMinimal.h"
#include "WaterTerrainComponent.h"
#include "MwTerrainGroundComponent.generated.h"

class UPrimitiveComponent;

// Ground for the engine water made of one primitive only: the cell's terrain. The engine component takes
// every primitive of its owner, which would make the ships and houses of a cell ground for the water too.
UCLASS()
class UMwTerrainGroundComponent : public UWaterTerrainComponent
{
	GENERATED_BODY()

public:
	// Set before RegisterComponent: registration already asks for the bounds.
	UPROPERTY()
	TObjectPtr<UPrimitiveComponent> Terrain = nullptr;

	virtual TArray<UPrimitiveComponent*> GetTerrainPrimitives() const override;
	virtual FBox2D GetTerrainBounds() const override;
};
