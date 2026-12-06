#pragma once

#include "CoreMinimal.h"
#include "Data/MwSkyRules.h"
#include "Data/MwWeather.h"
#include "GameFramework/Actor.h"
#include "World/MwGfx.h"
#include "MwSky.generated.h"

struct FMwSkyLook;

class AMwClouds;
class APostProcessVolume;
class FMwDataFiles;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;
struct FMwEnvironment;
struct FMwFogSettings;

// The sky and the outdoor light of the island map (runtime step 11), as OpenMW draws them. Every frame the map's
// directional light, sky light and height fog take the colours of the game time and the weather of the game
// instance. The sky itself is built from the game's data: the dome (meshes/sky_atmosphere.nif) in the sky colour,
// the star dome, the cloud layer with the texture of the weather, the sun and the two moons. It follows the camera
// and is drawn behind the world. The Unreal sky of the map (atmosphere, volumetric clouds) is removed.
// The unit quad shared by the sky (sun, moons) and the particle quads of World/MwParticles.cpp: a unit square
// in the local XY plane with local Y mirrored, as every Morrowind mesh is built.
UStaticMesh* MwBuildUnitQuadMesh(UWorld* World, const FString& SlotName);

UCLASS()
class AMwSky : public AActor
{
	GENERATED_BODY()

public:
	AMwSky();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// Where the light of the sun (by night of the moons) goes, in Unreal axes.
	static FVector LightDirection(const MwWeather::FSun& Sun);
	// The height fog for a land fog depth (0..1) and a view distance: OpenMW's linear fog from View * (1 - Depth) to
	// View, fitted as the fog of an interior is.
	static FMwFogSettings Fog(double FogDepth, double ViewCm);
	// The rotation of a quad of the sky (a square in the local XY plane, local Y mirrored as Unreal mirrors
	// Morrowind's Y) whose sides lie along the Morrowind directions AxisX and AxisY.
	static FQuat QuadRotation(const FVector& AxisXMw, const FVector& AxisYMw);

	// Parts built: meshes and textures (for the log and the checks).
	int32 NumParts() const;

private:
	void BuildSky();
	UStaticMeshComponent* AddDome(const FMwDataFiles& Files, const TCHAR* NifName, MwSkyRules::EMesh Kind, double RadiusCm, int32 SortPriority, TArray<FString>& OutTextures);
	UStaticMeshComponent* AddQuad(int32 SortPriority);
	UStaticMeshComponent* AddPart(UStaticMesh* Mesh, int32 Sections, int32 SortPriority);
	UTexture2D* Texture(const FString& Name);
	UMaterialInstanceDynamic* Material(UStaticMeshComponent* Part, int32 Section = 0) const;
	void Apply(float DeltaSeconds);
	void ApplyLights(const MwWeather::FResult& Result, const MwWeather::FSun& Sun, const MwGfx::FSettings& Gfx, const FMwSkyLook& Look);
	void ApplySky(const FMwEnvironment& Env, const MwWeather::FResult& Result, const MwWeather::FSun& Sun, float DeltaSeconds, const MwGfx::FSettings& Gfx);
	// The colour grade of the sky of the remaster, on the post process volume of BeginPlay.
	void ApplyGrade(const MwGfx::FSettings& Gfx, const FMwSkyLook& WeatherLook);
	// Runtime step 38 G2c: the motion blur of the run, on the same unbound volume (World/MwGfx, mw.gfx.motion_blur).
	void ApplyMotionBlur(const MwGfx::FSettings& Gfx);
	void PlaceBody(UStaticMeshComponent* Part, const FVector& DirectionMw, const FVector& AxisXMw, const FVector& AxisYMw, double Size);

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SkyMaterial;
	// M_MW_Sky with cloud fogging: the sun, the moons and the stars wear it while the volumetric clouds are on.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> CloudFogMaterial;
	// Whether the bodies of the sky wear CloudFogMaterial now.
	bool bBodiesCloudFog = false;
	// Puts SkyMaterial or CloudFogMaterial under the sun, the moons and the stars, keeping their parameters.
	void SetBodiesCloudFog(bool bOn);
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Atmosphere;
	// The same dome, opaque and far behind the clouds of the remaster (runtime step 32).
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> OpaqueDome;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Stars;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Clouds;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> NextClouds;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> SunQuad;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> MasserQuad;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> SecundaQuad;
	UPROPERTY()
	TObjectPtr<UStaticMesh> QuadMesh;
	// The post process volume of the sky: the manual exposure of classic and, in the remaster, the colour grade.
	UPROPERTY()
	TObjectPtr<APostProcessVolume> PostProcess;
	// The volumetric clouds of the remaster; null in classic, where the effect is never built.
	UPROPERTY()
	TObjectPtr<AMwClouds> CloudsActor;
	// Whether the sun of the map is already the atmosphere sun light with cloud shadows (the change is logged once).
	bool bAtmosphereSun = false;
	// The volumetric scattering of the sun we set ourselves; -1 means we never touched it, as in classic.
	float SunScattering = -1.f;
	// Whether the grade of the post process volume is currently overridden by us.
	bool bGradeApplied = false;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> DomeMeshes;
	// Textures by lower-cased name; null for one that could not be loaded (asked once).
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Textures;

	double CloudTimer = 0.0;
	double StarsRollRad = 0.0;
};
