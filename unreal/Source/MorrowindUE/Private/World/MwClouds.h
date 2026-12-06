#pragma once

#include "CoreMinimal.h"
#include "Data/MwSkyLook.h"
#include "GameFramework/Actor.h"
#include "MwClouds.generated.h"

class UMaterialInstanceDynamic;
class UVolumetricCloudComponent;

// The numbers of the sky that the other parts of the run read (runtime step 32 portion 0): the console variables of
// the sunset probe, each with the default written here.
namespace MwSkyValues
{
	// The strength of the sun through the clouds, as a factor of the pi lux of classic.
	float CloudShadow();
	// The light the clouds scatter at night, as a share of the light of the day.
	float NightCloudLight();
	float FogHeightM();
	// The preset value unless the cvar overrides it (0 or more).
	float SunScale(float Preset);
	// The sky light and the exposure bias outdoors (runtime step 33, M2); 1 and 0 leave classic as it is.
	float SkyScale(float Preset);
	float Exposure();
	float SkyLeak(float Preset);
	// The extinction scale of the volumetric fog of the air outside a storm: the weather, or mw.sky.fog when 0 or more.
	// The fog of the air of the table times the scale of the preset, unless mw.sky.fog overrides it.
	float AirFog(const FMwSkyLook& Look, float Scale);
	// The scattering of the sun in that fog, the light shafts: the weather, or mw.sky.shaft when 0 or more.
	float Shaft(const FMwSkyLook& Look);
	// The colour grade of the sky: the weather, or the mw.sky.* console variable when 0 or more (gain has no table).
	float Saturation(const FMwSkyLook& Look);
	float Contrast(const FMwSkyLook& Look);
	float Gamma(const FMwSkyLook& Look);
	float Gain();
	float WhiteTemp(const FMwSkyLook& Look);
	float Bloom(const FMwSkyLook& Look);
}

// The volumetric clouds of the remaster (runtime step 32 portion 0): one UE volumetric cloud layer with the material
// M_MW_VolumetricCloud, whose values come from the mw.sky.* console variables while the probe runs. AMwSky builds it
// and ticks it; the actor itself never ticks, and it does not exist at all in classic.
UCLASS()
class AMwClouds : public AActor
{
	GENERATED_BODY()

public:
	AMwClouds();

	// Show or hide the layer: a hidden volumetric cloud costs nothing to draw.
	void SetActive(bool bOn);
	// One frame of the clouds: the colour of the sky around them and the wind that moves them.
	// The weather look, with the mw.sky.* overrides of a probe on top.
	void Update(const FMwSkyLook& WeatherLook, const FLinearColor& FogColor, const FLinearColor& SunColor, double SunElevationDeg,
		float DeltaSeconds);
	// The share of the sun colour in the clouds for a sun this high: 0 above GlowDeg, 1 at the horizon, 0 again 6
	// degrees below it.
	static float SunsetGlow(double SunElevationDeg, float GlowDeg);
	// The colours of the last update, for mw.sky_look.
	FLinearColor LastFog = FLinearColor::Black;
	FLinearColor LastSun = FLinearColor::Black;
	float LastElevationDeg = 0.f;
	FMwSkyLook LastLook;

	// The layer exists and is shown (for mw.sky_look).
	bool IsVisible() const;

private:
	UPROPERTY()
	TObjectPtr<UVolumetricCloudComponent> Cloud;
	// The dynamic instance of the cloud material, made once.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	bool bMaterialWarned = false;
	// The wind offset of the noise in km, wrapped over 1000 km.
	float WindKm = 0.f;
};
