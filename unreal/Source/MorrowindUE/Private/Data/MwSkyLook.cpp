#include "Data/MwSkyLook.h"

namespace
{
	// The clouds of each weather in id order: the cover, the density, the light from around, the glow, the extinction
	// of the fog of the air and the strength of the sun's rays. The cover, the density, the glow and the fog of the
	// air of a weather do not change with the time of day; only the light from around does: 0.1 in the sunrise, the
	// day and the sunset, 0.03 at night. The rays of the sun are half as strong at night.
	const MwWeather::TPhases<FMwSkyLook> SkyLookTable[MwWeather::Count] = {
		{{0.50, 0.08, 0.10, 0.30, 0.10, 3.0}, {0.50, 0.08, 0.10, 0.30, 0.10, 3.0}, {0.50, 0.08, 0.10, 0.30, 0.10, 3.0},
			{0.50, 0.08, 0.03, 0.30, 0.10, 1.5}}, // Clear
		{{0.65, 0.09, 0.10, 0.25, 0.12, 3.0}, {0.65, 0.09, 0.10, 0.25, 0.12, 3.0}, {0.65, 0.09, 0.10, 0.25, 0.12, 3.0},
			{0.65, 0.09, 0.03, 0.25, 0.12, 1.5}}, // Cloudy
		{{0.70, 0.10, 0.10, 0.15, 0.40, 2.0}, {0.70, 0.10, 0.10, 0.15, 0.40, 2.0}, {0.70, 0.10, 0.10, 0.15, 0.40, 2.0},
			{0.70, 0.10, 0.03, 0.15, 0.40, 1.0}}, // Foggy
		{{0.85, 0.10, 0.10, 0.10, 0.15, 1.5}, {0.85, 0.10, 0.10, 0.10, 0.15, 1.5}, {0.85, 0.10, 0.10, 0.10, 0.15, 1.5},
			{0.85, 0.10, 0.03, 0.10, 0.15, 0.75}}, // Overcast
		{{0.90, 0.12, 0.10, 0.05, 0.25, 1.0}, {0.90, 0.12, 0.10, 0.05, 0.25, 1.0}, {0.90, 0.12, 0.10, 0.05, 0.25, 1.0},
			{0.90, 0.12, 0.03, 0.05, 0.25, 0.5}}, // Rain
		{{0.95, 0.14, 0.10, 0.00, 0.30, 1.0}, {0.95, 0.14, 0.10, 0.00, 0.30, 1.0}, {0.95, 0.14, 0.10, 0.00, 0.30, 1.0},
			{0.95, 0.14, 0.03, 0.00, 0.30, 0.5}}, // Thunderstorm
		{{0.80, 0.12, 0.10, 0.10, 0.15, 2.0}, {0.80, 0.12, 0.10, 0.10, 0.15, 2.0}, {0.80, 0.12, 0.10, 0.10, 0.15, 2.0},
			{0.80, 0.12, 0.03, 0.10, 0.15, 1.0}}, // Ashstorm
		{{0.80, 0.12, 0.10, 0.10, 0.15, 2.0}, {0.80, 0.12, 0.10, 0.10, 0.15, 2.0}, {0.80, 0.12, 0.10, 0.10, 0.15, 2.0},
			{0.80, 0.12, 0.03, 0.10, 0.15, 1.0}}, // Blight
		{{0.85, 0.10, 0.10, 0.05, 0.20, 1.5}, {0.85, 0.10, 0.10, 0.05, 0.20, 1.5}, {0.85, 0.10, 0.10, 0.05, 0.20, 1.5},
			{0.85, 0.10, 0.03, 0.05, 0.20, 0.75}}, // Snow
		{{0.95, 0.14, 0.10, 0.00, 0.30, 1.0}, {0.95, 0.14, 0.10, 0.00, 0.30, 1.0}, {0.95, 0.14, 0.10, 0.00, 0.30, 1.0},
			{0.95, 0.14, 0.03, 0.00, 0.30, 0.5}} // Blizzard
	};

	// The colour grade of the remaster for each phase of the day: saturation, contrast and gamma of the post
	// process, the white balance in kelvin and the bloom.
	struct FPhaseGrade
	{
		double Saturation;
		double Contrast;
		double Gamma;
		double WhiteTemp;
		double Bloom;
		double Boost;
	};
	const MwWeather::TPhases<FPhaseGrade> PhaseGradeTable = {
		{1.30, 1.10, 1.15, 7200.0, 0.40, 1.0}, // Sunrise
		{1.15, 1.05, 1.10, 6800.0, 0.25, 1.0}, // Day
		{1.45, 1.10, 1.20, 8000.0, 0.40, 1.0}, // Sunset
		{1.10, 1.05, 1.15, 6500.0, 0.30, 0.0}  // Night
	};

	// The grade of each weather in id order: the factor of the saturation and the shift of the white balance in
	// kelvin. The grey weathers lose colour and warmth; the blight is cooled so that its red fog is less harsh.
	struct FWeatherGrade
	{
		double SaturationFactor;
		double WhiteTempShift;
		// The factor of the light of the remaster: the grey weathers have less sun, the storms none.
		double BoostFactor;
	};
	const FWeatherGrade WeatherGradeTable[MwWeather::Count] = {
		{1.00, 0, 1.0},     // Clear
		{0.95, -200, 1.0},  // Cloudy
		{0.85, -500, 0.5},  // Foggy
		{0.85, -500, 0.6},  // Overcast
		{0.80, -700, 0.5},  // Rain
		{0.80, -800, 0.3},  // Thunderstorm
		{0.95, 0, 0.0},     // Ashstorm
		{0.65, -1200, 0.0}, // Blight
		{0.80, -800, 0.6},  // Snow
		{0.75, -1000, 0.2}  // Blizzard
	};

	// The clouds of a phase with the colour grade of the phase and of the weather on it.
	FMwSkyLook GradeLook(const FMwSkyLook& Look, const FPhaseGrade& Phase, const FWeatherGrade& Weather)
	{
		FMwSkyLook Out = Look;
		Out.Saturation = Phase.Saturation * Weather.SaturationFactor;
		Out.Contrast = Phase.Contrast;
		Out.Gamma = Phase.Gamma;
		Out.WhiteTemp = Phase.WhiteTemp + Weather.WhiteTempShift;
		Out.Bloom = Phase.Bloom;
		Out.Boost = Phase.Boost * Weather.BoostFactor;
		return Out;
	}

	// One field of the table over the day, with the offsets of the sky colour (TimeOfDayInterpolator::getValue).
	double InterpolateField(const MwWeather::TPhases<FMwSkyLook>& Phases, double Hour, const MwWeather::FTimes& Times,
		double FMwSkyLook::* Field)
	{
		MwWeather::TPhases<double> Values;
		Values.Sunrise = Phases.Sunrise.*Field;
		Values.Day = Phases.Day.*Field;
		Values.Sunset = Phases.Sunset.*Field;
		Values.Night = Phases.Night.*Field;
		return MwWeather::Interpolate(Values, Hour, Times, MwWeather::EKind::Sky);
	}
}

MwWeather::TPhases<FMwSkyLook> MwSkyLook::PhasesOf(int32 WeatherId)
{
	const int32 I = WeatherId >= 0 && WeatherId < MwWeather::Count ? WeatherId : 0;
	const MwWeather::TPhases<FMwSkyLook>& Look = SkyLookTable[I];
	const FWeatherGrade& Weather = WeatherGradeTable[I];
	MwWeather::TPhases<FMwSkyLook> Out;
	Out.Sunrise = GradeLook(Look.Sunrise, PhaseGradeTable.Sunrise, Weather);
	Out.Day = GradeLook(Look.Day, PhaseGradeTable.Day, Weather);
	Out.Sunset = GradeLook(Look.Sunset, PhaseGradeTable.Sunset, Weather);
	Out.Night = GradeLook(Look.Night, PhaseGradeTable.Night, Weather);
	return Out;
}

FMwSkyLook MwSkyLook::Lerp(const FMwSkyLook& A, const FMwSkyLook& B, double T)
{
	FMwSkyLook Out;
	Out.Cover = A.Cover + (B.Cover - A.Cover) * T;
	Out.Density = A.Density + (B.Density - A.Density) * T;
	Out.Ambient = A.Ambient + (B.Ambient - A.Ambient) * T;
	Out.Glow = A.Glow + (B.Glow - A.Glow) * T;
	Out.AirFog = A.AirFog + (B.AirFog - A.AirFog) * T;
	Out.Shaft = A.Shaft + (B.Shaft - A.Shaft) * T;
	Out.Saturation = A.Saturation + (B.Saturation - A.Saturation) * T;
	Out.Contrast = A.Contrast + (B.Contrast - A.Contrast) * T;
	Out.Gamma = A.Gamma + (B.Gamma - A.Gamma) * T;
	Out.WhiteTemp = A.WhiteTemp + (B.WhiteTemp - A.WhiteTemp) * T;
	Out.Bloom = A.Bloom + (B.Bloom - A.Bloom) * T;
	Out.Boost = A.Boost + (B.Boost - A.Boost) * T;
	return Out;
}

FMwSkyLook MwSkyLook::Of(const MwWeather::FTimes& Times, int32 WeatherId, double Hour)
{
	const MwWeather::TPhases<FMwSkyLook> Phases = PhasesOf(WeatherId);
	FMwSkyLook Out;
	Out.Cover = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Cover);
	Out.Density = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Density);
	Out.Ambient = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Ambient);
	Out.Glow = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Glow);
	Out.AirFog = InterpolateField(Phases, Hour, Times, &FMwSkyLook::AirFog);
	Out.Shaft = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Shaft);
	Out.Saturation = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Saturation);
	Out.Contrast = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Contrast);
	Out.Gamma = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Gamma);
	Out.WhiteTemp = InterpolateField(Phases, Hour, Times, &FMwSkyLook::WhiteTemp);
	Out.Bloom = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Bloom);
	Out.Boost = InterpolateField(Phases, Hour, Times, &FMwSkyLook::Boost);
	return Out;
}

FMwSkyLook MwSkyLook::TransitionOf(const MwWeather::FTimes& Times, int32 CurrentId, int32 NextId, double Factor, double Hour)
{
	return Lerp(Of(Times, CurrentId, Hour), Of(Times, NextId, Hour), Factor);
}

FMwSkyLook MwSkyLook::StateOf(const MwWeather::FTimes& Times, const MwWeather::FState& State, double Hour)
{
	if (State.Next == MwWeather::None)
	{
		return Of(Times, State.Current, Hour);
	}
	return TransitionOf(Times, State.Current, State.Next, 1.0 - State.Factor, Hour);
}
