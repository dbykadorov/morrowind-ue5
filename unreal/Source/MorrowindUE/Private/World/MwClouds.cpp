#include "World/MwClouds.h"
#include "World/MwGfx.h"

#include "Components/VolumetricCloudComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MwLog.h"

// The sky of the sunset probe (runtime step 32 portion 0): every number of the clouds, of the air and of the grade
// is a console variable, so the owner can tune a sunset by hand without rebuilding anything.

// The values of the weather (Data/MwSkyLook) win while these four are below 0; 0 or more overrides them for a probe.
static TAutoConsoleVariable<float> GMwSkyCover(TEXT("mw.sky.cover"), -1.f,
	TEXT("How much of the sky the clouds cover (0..1); below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyDensity(TEXT("mw.sky.density"), -1.f,
	TEXT("The extinction of the cloud volume; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyBottomKm(TEXT("mw.sky.bottom_km"), 0.8f,
	TEXT("The altitude where the cloud layer starts, in km."));
static TAutoConsoleVariable<float> GMwSkyThicknessKm(TEXT("mw.sky.thickness_km"), 1.5f,
	TEXT("The height of the cloud layer, in km."));
static TAutoConsoleVariable<float> GMwSkyShapeKm(TEXT("mw.sky.shape_km"), 3.f,
	TEXT("The size of one cloud shape, in km."));
static TAutoConsoleVariable<float> GMwSkyDetailKm(TEXT("mw.sky.detail_km"), 1.2f,
	TEXT("The size of the detail that erodes the clouds, in km."));
static TAutoConsoleVariable<float> GMwSkyCoverKm(TEXT("mw.sky.cover_km"), 20.f,
	TEXT("The period of the cover map, in km."));
static TAutoConsoleVariable<float> GMwSkyErosion(TEXT("mw.sky.erosion"), 0.6f,
	TEXT("How much the detail eats the shape of the clouds (0..1)."));
static TAutoConsoleVariable<float> GMwSkyWindMps(TEXT("mw.sky.wind_mps"), 30.f,
	TEXT("The wind of the clouds in m/s along +X."));
static TAutoConsoleVariable<float> GMwSkyAmbient(TEXT("mw.sky.ambient"), -1.f,
	TEXT("The light of the sky around the clouds, as a factor of the fog colour; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkySunScale(TEXT("mw.sky.sun_scale"), -1.f,
	TEXT("The strength of the sun of the remaster, as a factor of the pi lux of classic; below 0 the preset decides."));
static TAutoConsoleVariable<float> GMwSkySkyScale(TEXT("mw.sky.sky_scale"), -1.f,
	TEXT("The strength of the sky light outdoors, as a factor of the ambient of classic; below 0 the preset decides."));
static TAutoConsoleVariable<float> GMwSkyExposure(TEXT("mw.sky.exposure"), 0.f,
	TEXT("The exposure bias outdoors in stops (runtime step 33, M2); 0 is classic."));
static TAutoConsoleVariable<float> GMwSkyLeak(TEXT("mw.sky.leak"), -1.f,
	TEXT("The share of the sky light Lumen lets through geometry outdoors (0..1); below 0 the preset and the weather decide."));
static TAutoConsoleVariable<float> GMwSkyFog(TEXT("mw.sky.fog"), -1.f,
	TEXT("The extinction scale of the volumetric fog of the air outside a storm; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyShaft(TEXT("mw.sky.shaft"), -1.f,
	TEXT("The scattering of the sun in the fog of the air: the light shafts; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkySaturation(TEXT("mw.sky.saturation"), -1.f,
	TEXT("The colour saturation of the grade of the sky; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyContrast(TEXT("mw.sky.contrast"), -1.f,
	TEXT("The colour contrast of the grade of the sky; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyGamma(TEXT("mw.sky.gamma"), -1.f,
	TEXT("The colour gamma of the grade of the sky; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyGain(TEXT("mw.sky.gain"), 1.f,
	TEXT("The colour gain of the grade of the sky."));
static TAutoConsoleVariable<float> GMwSkyWhiteTemp(TEXT("mw.sky.white_temp"), -1.f,
	TEXT("The white balance of the grade of the sky, in kelvin; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyBloom(TEXT("mw.sky.bloom"), -1.f,
	TEXT("The bloom of the grade of the sky; below 0 the weather decides."));

static TAutoConsoleVariable<float> GMwSkyAlbedo(TEXT("mw.sky.albedo"), 0.2f,
	TEXT("How much of the light of the sun the clouds send on: the sun of the tables is far brighter than the sky behind them."));
static TAutoConsoleVariable<float> GMwSkyFogHeightM(TEXT("mw.sky.fog_height_m"), 8.f,
	TEXT("The height in metres over which the height fog thins out above the camera, 0 keeps it uniform."));

static TAutoConsoleVariable<float> GMwSkyCloudShadow(TEXT("mw.sky.cloud_shadow"), 0.5f,
	TEXT("How much of the sun the shadow of the clouds takes from the ground, 0..1: the game has no bounce light to fill it."));
// 4 since 10.11.2026: at 2 the clouds were grainy (owner's frame), 4 is +0.07 ms GPU at the start (mw.gfx_ab).
static TAutoConsoleVariable<float> GMwSkySamples(TEXT("mw.sky.samples"), 4.f,
	TEXT("A factor of the samples along a view ray through the clouds."));
static TAutoConsoleVariable<float> GMwSkyGlow(TEXT("mw.sky.glow"), -1.f,
	TEXT("How much of the colour of the sun the clouds take on when the sun is low; below 0 the weather decides."));
static TAutoConsoleVariable<float> GMwSkyNightCloudLight(TEXT("mw.sky.night_cloud_light"), 0.2f,
	TEXT("The share of the night light (the moons) that the clouds scatter: the light of the night comes along the sun's arc at full strength."));
static TAutoConsoleVariable<float> GMwSkyGlowSat(TEXT("mw.sky.glow_sat"), 3.f,
	TEXT("The colour of the glow is the sun colour to this power: above 1 it is redder than the sun."));
static TAutoConsoleVariable<float> GMwSkyGlowDeg(TEXT("mw.sky.glow_deg"), 20.f,
	TEXT("The glow starts when the sun goes below this many degrees over the horizon and is full at the horizon."));

namespace
{
	// The weather value, or the console variable when it is 0 or more.
	double Pick(double Weather, const TAutoConsoleVariable<float>& Override)
	{
		const float Value = Override.GetValueOnGameThread();
		return Value >= 0.f ? double(Value) : Weather;
	}

	const TCHAR* CloudMaterialPath = TEXT("/Game/World/Materials/M_MW_VolumetricCloud.M_MW_VolumetricCloud");
	// The clouds are traced at most this far (km): the island is small, and the sky dome of the game is 6 km.
	constexpr float CloudTracingKm = 80.f;
	// The wind offset is wrapped over this many km: the noise tiles repeat, and a float keeps its precision below it.
	constexpr float WindWrapKm = 1000.f;
}

namespace MwSkyValues
{
	float CloudShadow() { return GMwSkyCloudShadow.GetValueOnGameThread(); }
	float NightCloudLight() { return GMwSkyNightCloudLight.GetValueOnGameThread(); }
	float FogHeightM() { return GMwSkyFogHeightM.GetValueOnGameThread(); }
	float SunScale(float Preset) { return float(Pick(Preset, GMwSkySunScale)); }
	float SkyScale(float Preset) { return float(Pick(Preset, GMwSkySkyScale)); }
	float Exposure() { return GMwSkyExposure.GetValueOnGameThread(); }
	float SkyLeak(float Preset) { return float(Pick(Preset, GMwSkyLeak)); }
	float AirFog(const FMwSkyLook& Look, float Scale) { return float(Pick(Look.AirFog * Scale, GMwSkyFog)); }
	float Shaft(const FMwSkyLook& Look) { return float(Pick(Look.Shaft, GMwSkyShaft)); }
	float Saturation(const FMwSkyLook& Look) { return float(Pick(Look.Saturation, GMwSkySaturation)); }
	float Contrast(const FMwSkyLook& Look) { return float(Pick(Look.Contrast, GMwSkyContrast)); }
	float Gamma(const FMwSkyLook& Look) { return float(Pick(Look.Gamma, GMwSkyGamma)); }
	float Gain() { return GMwSkyGain.GetValueOnGameThread(); }
	float WhiteTemp(const FMwSkyLook& Look) { return float(Pick(Look.WhiteTemp, GMwSkyWhiteTemp)); }
	float Bloom(const FMwSkyLook& Look) { return float(Pick(Look.Bloom, GMwSkyBloom)); }
}

AMwClouds::AMwClouds()
{
	// AMwSky drives the layer: this actor has no tick of its own.
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Cloud = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("VolumetricCloud"));
	Cloud->SetupAttachment(RootComponent);
}

void AMwClouds::SetActive(bool bOn)
{
	if (Cloud)
	{
		Cloud->SetVisibility(bOn);
	}
}

bool AMwClouds::IsVisible() const
{
	return Cloud && Cloud->IsVisible();
}

float AMwClouds::SunsetGlow(double SunElevationDeg, float GlowDeg)
{
	if (GlowDeg <= 0.f || SunElevationDeg >= GlowDeg || SunElevationDeg <= -6.0)
	{
		return 0.f;
	}
	// Full at the horizon, gone 6 degrees under it, when the clouds above are still lit a little.
	return SunElevationDeg >= 0.0 ? float(1.0 - SunElevationDeg / GlowDeg) : float(1.0 + SunElevationDeg / 6.0);
}

void AMwClouds::Update(const FMwSkyLook& WeatherLook, const FLinearColor& FogColor, const FLinearColor& SunColor, double SunElevationDeg,
	float DeltaSeconds)
{
	if (!Cloud)
	{
		return;
	}
	if (!Material)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, CloudMaterialPath);
		if (!Base)
		{
			if (!bMaterialWarned)
			{
				bMaterialWarned = true;
				UE_LOG(LogMw, Warning, TEXT("clouds: %s is not loaded, the volumetric clouds draw nothing"), CloudMaterialPath);
			}
			return;
		}
		Material = UMaterialInstanceDynamic::Create(Base, this);
		Cloud->SetMaterial(Material);
		UE_LOG(LogMw, Display, TEXT("clouds: material %s built"), CloudMaterialPath);
	}

	// The wind moves the noise along +X; the wrap keeps the value small enough for the float to stay exact.
	WindKm = WindWrapKm * FMath::Frac((WindKm + (GMwSkyWindMps.GetValueOnGameThread() / 1000.f) * DeltaSeconds) / WindWrapKm);

	// The emissive of a volume adds up along the ray; scaled by the extinction it comes out as this colour in a thick cloud.
	FMwSkyLook Look;
	Look.Cover = Pick(WeatherLook.Cover, GMwSkyCover);
	Look.Density = Pick(WeatherLook.Density, GMwSkyDensity);
	Look.Ambient = Pick(WeatherLook.Ambient, GMwSkyAmbient);
	Look.Glow = Pick(WeatherLook.Glow, GMwSkyGlow);
	Look.AirFog = MwSkyValues::AirFog(WeatherLook, MwGfx::Current().AirFogScale);
	Look.Shaft = MwSkyValues::Shaft(WeatherLook);
	Look.Saturation = MwSkyValues::Saturation(WeatherLook);
	Look.Contrast = MwSkyValues::Contrast(WeatherLook);
	Look.Gamma = MwSkyValues::Gamma(WeatherLook);
	Look.WhiteTemp = MwSkyValues::WhiteTemp(WeatherLook);
	Look.Bloom = MwSkyValues::Bloom(WeatherLook);
	LastLook = Look;
	const float Density = float(Look.Density);
	const float Ambient = float(Look.Ambient) * Density;
	Material->SetScalarParameterValue(TEXT("Cover"), float(Look.Cover));
	Material->SetScalarParameterValue(TEXT("Density"), Density);
	Material->SetScalarParameterValue(TEXT("ShapeScaleKm"), GMwSkyShapeKm.GetValueOnGameThread());
	Material->SetScalarParameterValue(TEXT("DetailScaleKm"), GMwSkyDetailKm.GetValueOnGameThread());
	Material->SetScalarParameterValue(TEXT("CoverScaleKm"), GMwSkyCoverKm.GetValueOnGameThread());
	Material->SetScalarParameterValue(TEXT("DetailErosion"), GMwSkyErosion.GetValueOnGameThread());
	Material->SetVectorParameterValue(TEXT("WindOffset"), FVector(WindKm, 0.f, 0.f));
	const float Albedo = GMwSkyAlbedo.GetValueOnGameThread();
	Material->SetVectorParameterValue(TEXT("AlbedoColor"), FLinearColor(Albedo, Albedo, Albedo, 1.f));
	LastFog = FogColor;
	LastSun = SunColor;
	LastElevationDeg = float(SunElevationDeg);
	// Low sun: the clouds glow in its colour, the sunset of the remaster.
	const float Glow = float(Look.Glow) * Density
		* SunsetGlow(SunElevationDeg, GMwSkyGlowDeg.GetValueOnGameThread());
	const float Sat = GMwSkyGlowSat.GetValueOnGameThread();
	const FLinearColor GlowColor(FMath::Pow(FMath::Max(SunColor.R, 0.f), Sat), FMath::Pow(FMath::Max(SunColor.G, 0.f), Sat),
		FMath::Pow(FMath::Max(SunColor.B, 0.f), Sat), 1.f);
	Material->SetVectorParameterValue(TEXT("AmbientColor"), FLinearColor(FogColor.R * Ambient + GlowColor.R * Glow,
		FogColor.G * Ambient + GlowColor.G * Glow, FogColor.B * Ambient + GlowColor.B * Glow, 1.f));

	Cloud->SetLayerBottomAltitude(GMwSkyBottomKm.GetValueOnGameThread());
	Cloud->SetLayerHeight(GMwSkyThicknessKm.GetValueOnGameThread());
	Cloud->SetTracingMaxDistance(CloudTracingKm);
	Cloud->SetViewSampleCountScale(GMwSkySamples.GetValueOnGameThread());
}
