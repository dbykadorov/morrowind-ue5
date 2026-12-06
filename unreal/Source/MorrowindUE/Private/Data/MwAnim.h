#pragma once

#include "CoreMinimal.h"
#include "Data/MwNif.h"

// Runtime step 17: the animation data of a KF - the groups of its text keys and the pose a KF gives a bone at a
// time. The rule is OpenMW 0.48's: nifloader.cpp:169 extractTextKeys and :248 loadKf, mwrender/animation.cpp:863
// reset, and nifosg/controller.cpp with the interpolators of components/nifosg/controller.hpp.
namespace MwAnim
{
	// The channels a KF drives for a bone; a channel with no keys leaves the node's own transform alone.
	enum EChannel : uint8 { RotationChannel = 1, TranslationChannel = 2, ScaleChannel = 4 };

	// A group of text keys: "name: start" .. "name: stop", repeating between the loop keys.
	struct FGroup
	{
		float Start = 0.f;
		float Stop = 0.f;
		float LoopStart = 0.f;
		float LoopStop = 0.f;
	};

	// A bone a KF animates: the NiStringExtraData name, the controller block and the NiKeyframeData block.
	struct FBone
	{
		FString Name;
		int32 Controller = -1;
		int32 Data = -1;
	};

	// The pose of a bone: the time the keys were sampled at and the channels the KF drove.
	struct FPose
	{
		float Time = 0.f;
		FQuat4f Rotation = FQuat4f::Identity;
		FVector3f Translation = FVector3f::ZeroVector;
		float Scale = 1.f;
		uint8 Channels = 0;
	};

	// ControllerFunction::calculate: frequency * value + phase, extrapolated by the controller's flags.
	float MwAnimControllerTime(const FMwNifTimeController& Controller, float Value);

	// ValueInterpolator::interpKey of each channel: false when the channel has no keys.
	bool MwAnimInterpFloatKeys(const FMwNifFloatKeys& Keys, float Time, float& OutValue);
	bool MwAnimInterpVectorKeys(const FMwNifVectorKeys& Keys, float Time, FVector3f& OutValue);
	bool MwAnimInterpRotationKeys(const FMwNifRotationKeys& Keys, float Time, FQuat4f& OutValue);

	// KeyframeController::getXYZRotation: the three float tracks multiplied in the file's axis order.
	FQuat4f MwAnimXyzRotation(const FMwNifRotationKeys& Keys, float Time);

	// The pose of a bone at the animation time Value (the time of the group): KeyframeController::operator().
	FPose MwAnimBonePose(const FMwNifBlock& Controller, const FMwNifBlock& Data, float Value);

	// The text keys of a file: every NiTextKeyExtraData, split on new lines, trimmed and lower cased
	// (extractTextKeys). Pairs are (time, text) in the order of the file.
	void MwAnimTextKeys(const FMwNif& Nif, TArray<TPair<float, FString>>& Out);

	// The groups of the text keys (animation.cpp:863 reset and :171 calcAnimVelocity): the last "name: start"
	// and "name: stop" of the file, and the loop of the last "name: loop start" and "name: loop stop" - a group
	// without them repeats over its whole range.
	void MwAnimGroups(const TArray<TPair<float, FString>>& Keys, TMap<FString, FGroup>& Out);

	// The bones a KF animates: the NiStringExtraData and NiKeyframeController chains of its root (loadKf).
	void MwAnimBones(const FMwNif& Nif, TArray<FBone>& Out);
}
