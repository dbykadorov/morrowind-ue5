#include "Data/MwAnim.h"
#include "Data/MwAnimSource.h"
#include "Data/MwBodies.h"
#include "Data/MwCachePaths.h"
#include "Data/MwDataFiles.h"
#include "Data/MwNif.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// Runtime step 17: the keys, the groups and the poses of a KF (Data/MwAnim.cpp) against the es3 reference of
// tools/tes3tool/anim.py. The reference holds, per KF: the text keys, the groups, a summary of the keys of every
// bone (its type, its count, the times of its ends and the sums of the file's numbers) and the pose of every
// bone at a number of times evenly over one group.
namespace
{
	// A quaternion of the reference and one of the game agree when the angle between them is under this.
	constexpr double MwAnimVerifyQuatTolerance = 1e-5;

	double MwAnimVerifyQuatDifference(const FQuat4f& A, const FQuat4f& B)
	{
		// q and -q are the same turn, so the difference is the angle between them: 1 - |dot| for a small one.
		const double Dot = double(A.X) * double(B.X) + double(A.Y) * double(B.Y) + double(A.Z) * double(B.Z) +
		                   double(A.W) * double(B.W);
		return 1.0 - FMath::Abs(Dot);
	}

	// One key channel of the reference.
	struct FMwAnimVerifyChannel
	{
		int32 Type = 0;
		int32 Count = 0;
		double First = 0.0, Last = 0.0, TimeSum = 0.0;
		TArray<double> ValueSum;
	};

	bool MwAnimVerifyReadChannel(const TSharedPtr<FJsonObject>& Json, FMwAnimVerifyChannel& Out)
	{
		Out.Type = static_cast<int32>(Json->GetNumberField(TEXT("type")));
		Out.Count = static_cast<int32>(Json->GetNumberField(TEXT("count")));
		Out.TimeSum = Json->GetNumberField(TEXT("time_sum"));
		Json->TryGetNumberField(TEXT("first"), Out.First);
		Json->TryGetNumberField(TEXT("last"), Out.Last);
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Json->TryGetArrayField(TEXT("value_sum"), Values))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			Out.ValueSum.Add(Value->AsNumber());
		}
		return true;
	}

	// The sums of the keys the game read: a key read at the wrong offset shows up in a sum.
	void MwAnimVerifySums(const FMwNifFloatKeys& Keys, double& TimeSum, TArray<double>& ValueSum)
	{
		for (float Time : Keys.Times)
		{
			TimeSum += Time;
		}
		ValueSum.Init(0.0, Keys.Values.Num() ? 1 : 0);
		for (float Value : Keys.Values)
		{
			ValueSum[0] += Value;
		}
	}

	void MwAnimVerifySums(const FMwNifVectorKeys& Keys, double& TimeSum, TArray<double>& ValueSum)
	{
		for (float Time : Keys.Times)
		{
			TimeSum += Time;
		}
		ValueSum.Init(0.0, Keys.Values.Num() ? 3 : 0);
		for (const FVector3f& Value : Keys.Values)
		{
			ValueSum[0] += Value.X;
			ValueSum[1] += Value.Y;
			ValueSum[2] += Value.Z;
		}
	}

	void MwAnimVerifySums(const FMwNifRotationKeys& Keys, double& TimeSum, TArray<double>& ValueSum)
	{
		for (float Time : Keys.Times)
		{
			TimeSum += Time;
		}
		ValueSum.Init(0.0, Keys.Values.Num() ? 4 : 0);
		for (const FQuat4f& Value : Keys.Values)
		{
			ValueSum[0] += Value.X;
			ValueSum[1] += Value.Y;
			ValueSum[2] += Value.Z;
			ValueSum[3] += Value.W;
		}
	}

	template <typename TKeys>
	bool MwAnimVerifyChannel(const FString& What, const TKeys& Keys, const FMwAnimVerifyChannel& Expected)
	{
		double TimeSum = 0.0;
		TArray<double> ValueSum;
		MwAnimVerifySums(Keys, TimeSum, ValueSum);
		bool bOk = Keys.Type == Expected.Type && Keys.Times.Num() == Expected.Count &&
			ValueSum.Num() == Expected.ValueSum.Num();
		if (bOk && Expected.Count)
		{
			bOk = FMath::Abs(double(Keys.Times[0]) - Expected.First) < 1e-4 &&
				FMath::Abs(double(Keys.Times.Last()) - Expected.Last) < 1e-4 &&
				FMath::Abs(TimeSum - Expected.TimeSum) < 0.01;
			for (int32 C = 0; C < ValueSum.Num() && bOk; ++C)
			{
				bOk = FMath::Abs(ValueSum[C] - Expected.ValueSum[C]) < 0.01;
			}
		}
		if (!bOk)
		{
			UE_LOG(LogMw, Warning, TEXT("verify_anim %s: keys type=%d count=%d, the reference has type=%d count=%d"),
			       *What, Keys.Type, Keys.Times.Num(), Expected.Type, Expected.Count);
		}
		return bOk;
	}
}

// The command: the C++ groups and poses against the reference JSON, with the largest differences reported.
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyAnim(
	TEXT("mw.verify_anim"),
	TEXT("Compares the KF groups and bone poses of Data/MwAnim.cpp with the es3 reference of anim.py: "
	     "reference=<anim_reference.json> (default <cache>/reports/anim_reference.json); tol=<units>; quit exits "
	     "afterwards (code 1 on a difference)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
		FString Reference = Paths.Root / TEXT("reports") / TEXT("anim_reference.json");
		double Tolerance = 0.001;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("reference="), Reference);
			FParse::Value(*Arg, TEXT("tol="), Tolerance);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		FString Text;
		TSharedPtr<FJsonObject> Json;
		bool bOk = Instance && Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) &&
			FFileHelper::LoadFileToString(Text, *Reference) &&
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid();
		if (!bOk)
		{
			UE_LOG(LogMw, Error, TEXT("verify_anim FAILED: no Data Files or no reference %s"), *Reference);
		}
		else
		{
			int32 Kfs = 0, Bones = 0, Poses = 0, Bad = 0;
			double WorstRotation = 0.0, WorstTranslation = 0.0, WorstScale = 0.0;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Json->Values)
			{
				const TSharedPtr<FJsonObject> Ref = Entry.Value->AsObject();
				if (!Ref.IsValid() || Ref->HasField(TEXT("error")))
				{
					continue;
				}
				++Kfs;
				TArray<uint8> Bytes;
				FMwNif Nif;
				FString Error;
				if (!Instance->DataFiles->Read(Entry.Key, Bytes) || !MwParseNif(Bytes, Nif, Error))
				{
					UE_LOG(LogMw, Warning, TEXT("verify_anim %s: %s"), *Entry.Key, *Error);
					++Bad;
					continue;
				}
				TArray<MwAnim::FBone> Animated;
				MwAnim::MwAnimBones(Nif, Animated);
				TMap<FString, int32> ByName;
				for (const MwAnim::FBone& Bone : Animated)
				{
					ByName.Add(Bone.Name, ByName.Num());
				}
				const TSharedPtr<FJsonObject>* RefBones = nullptr;
				if (!Ref->TryGetObjectField(TEXT("bones"), RefBones))
				{
					++Bad;
					continue;
				}
				for (const TPair<FString, TSharedPtr<FJsonValue>>& RefBone : (*RefBones)->Values)
				{
					const TSharedPtr<FJsonObject> Want = RefBone.Value->AsObject();
					const int32* Found = ByName.Find(RefBone.Key);
					if (!Found)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_anim %s: no controller for bone %s"), *Entry.Key, *RefBone.Key);
						++Bad;
						continue;
					}
					++Bones;
					const MwAnim::FBone& Bone = Animated[*Found];
					const FMwNifBlock& Controller = Nif.Blocks[Bone.Controller];
					const FMwNifBlock& Data = Nif.Blocks[Bone.Data];
					const FString What = FString::Printf(TEXT("%s %s"), *Entry.Key, *RefBone.Key);
					const TSharedPtr<FJsonObject>* Ctrl = nullptr;
					if (Want->TryGetObjectField(TEXT("controller"), Ctrl))
					{
						double Frequency = 0.0, Phase = 0.0, Start = 0.0, Stop = 0.0;
						(*Ctrl)->TryGetNumberField(TEXT("frequency"), Frequency);
						(*Ctrl)->TryGetNumberField(TEXT("phase"), Phase);
						(*Ctrl)->TryGetNumberField(TEXT("start"), Start);
						(*Ctrl)->TryGetNumberField(TEXT("stop"), Stop);
						if (double(Controller.TimeController.Flags) != (*Ctrl)->GetNumberField(TEXT("flags")) ||
							FMath::Abs(double(Controller.TimeController.Frequency) - Frequency) > 1e-4 ||
							FMath::Abs(double(Controller.TimeController.Phase) - Phase) > 1e-4 ||
							FMath::Abs(double(Controller.TimeController.StartTime) - Start) > 1e-4 ||
							FMath::Abs(double(Controller.TimeController.StopTime) - Stop) > 1e-4)
						{
							UE_LOG(LogMw, Warning, TEXT("verify_anim %s: the controller is not the one of the reference"),
							       *What);
							++Bad;
						}
					}
					for (const TPair<FString, int32>& Channel : {TPair<FString, int32>{TEXT("rotations"), 0},
						TPair<FString, int32>{TEXT("translations"), 1}, TPair<FString, int32>{TEXT("scales"), 2}})
					{
						const TSharedPtr<FJsonObject>* RefChannel = nullptr;
						FMwAnimVerifyChannel Expected;
						if (!Want->TryGetObjectField(Channel.Key, RefChannel) ||
							!MwAnimVerifyReadChannel(*RefChannel, Expected))
						{
							++Bad;
							continue;
						}
						const bool bChannelOk = Channel.Value == 0
							? MwAnimVerifyChannel(What + TEXT(" rotations"), Data.RotationKeys, Expected)
							: Channel.Value == 1
							? MwAnimVerifyChannel(What + TEXT(" translations"), Data.TranslationKeys, Expected)
							: MwAnimVerifyChannel(What + TEXT(" scales"), Data.ScaleKeys, Expected);
						if (!bChannelOk)
						{
							++Bad;
						}
					}
				}
				TArray<TPair<float, FString>> Keys;
				MwAnim::MwAnimTextKeys(Nif, Keys);
				TMap<FString, MwAnim::FGroup> Found;
				MwAnim::MwAnimGroups(Keys, Found);
				const TSharedPtr<FJsonObject>* RefGroups = nullptr;
				if (Ref->TryGetObjectField(TEXT("groups"), RefGroups))
				{
					for (const TPair<FString, TSharedPtr<FJsonValue>>& RefGroup : (*RefGroups)->Values)
					{
						const MwAnim::FGroup* Group = Found.Find(RefGroup.Key);
						const TSharedPtr<FJsonObject> Want = RefGroup.Value->AsObject();
						if (!Group || FMath::Abs(double(Group->Start) - Want->GetNumberField(TEXT("start"))) > 1e-4 ||
							FMath::Abs(double(Group->Stop) - Want->GetNumberField(TEXT("stop"))) > 1e-4 ||
							FMath::Abs(double(Group->LoopStart) - Want->GetNumberField(TEXT("loop_start"))) > 1e-4 ||
							FMath::Abs(double(Group->LoopStop) - Want->GetNumberField(TEXT("loop_stop"))) > 1e-4)
						{
							UE_LOG(LogMw, Warning, TEXT("verify_anim %s: group %s is not the one of the reference"),
							       *Entry.Key, *RefGroup.Key);
							++Bad;
						}
					}
				}
				double KFRotation = 0.0, KFTranslation = 0.0, KFScale = 0.0;
				for (const TSharedPtr<FJsonValue>& Value : Ref->GetArrayField(TEXT("poses")))
				{
					const TSharedPtr<FJsonObject> Set = Value->AsObject();
					const float Time = static_cast<float>(Set->GetNumberField(TEXT("time")));
					const TSharedPtr<FJsonObject>* SetBones = nullptr;
					if (!Set->TryGetObjectField(TEXT("bones"), SetBones))
					{
						continue;
					}
					for (const TPair<FString, TSharedPtr<FJsonValue>>& RefBone : (*SetBones)->Values)
					{
						const int32* Found2 = ByName.Find(RefBone.Key);
						const TSharedPtr<FJsonObject> Want = RefBone.Value->AsObject();
						if (!Found2)
						{
							continue;
						}
						++Poses;
						const MwAnim::FPose Pose = MwAnim::MwAnimBonePose(Nif.Blocks[Animated[*Found2].Controller],
						                                                 Nif.Blocks[Animated[*Found2].Data], Time);
						const TArray<TSharedPtr<FJsonValue>>* WantRotation = nullptr;
						if (Want->TryGetArrayField(TEXT("rotation"), WantRotation) && WantRotation->Num() == 4)
						{
							if (!(Pose.Channels & MwAnim::RotationChannel))
							{
								UE_LOG(LogMw, Warning, TEXT("verify_anim %s %s: no rotation keys at %.4f"), *Entry.Key,
								       *RefBone.Key, Time);
								++Bad;
								continue;
							}
							const FQuat4f Expected((*WantRotation)[0]->AsNumber(), (*WantRotation)[1]->AsNumber(),
							                       (*WantRotation)[2]->AsNumber(), (*WantRotation)[3]->AsNumber());
							KFRotation = FMath::Max(KFRotation, MwAnimVerifyQuatDifference(Pose.Rotation, Expected));
						}
						const TArray<TSharedPtr<FJsonValue>>* WantTranslation = nullptr;
						if (Want->TryGetArrayField(TEXT("translation"), WantTranslation) && WantTranslation->Num() == 3)
						{
							if (!(Pose.Channels & MwAnim::TranslationChannel))
							{
								UE_LOG(LogMw, Warning, TEXT("verify_anim %s %s: no translation keys at %.4f"), *Entry.Key,
								       *RefBone.Key, Time);
								++Bad;
								continue;
							}
							const FVector Expected((*WantTranslation)[0]->AsNumber(), (*WantTranslation)[1]->AsNumber(),
							                       (*WantTranslation)[2]->AsNumber());
							KFTranslation = FMath::Max(KFTranslation, FVector::Dist(Expected, FVector(Pose.Translation)));
						}
						double WantScale = 0.0;
						if (Want->TryGetNumberField(TEXT("scale"), WantScale))
						{
							if (!(Pose.Channels & MwAnim::ScaleChannel))
							{
								UE_LOG(LogMw, Warning, TEXT("verify_anim %s %s: no scale keys at %.4f"), *Entry.Key,
								       *RefBone.Key, Time);
								++Bad;
								continue;
							}
							KFScale = FMath::Max(KFScale, FMath::Abs(WantScale - double(Pose.Scale)));
						}
					}
				}
				WorstRotation = FMath::Max(WorstRotation, KFRotation);
				WorstTranslation = FMath::Max(WorstTranslation, KFTranslation);
				WorstScale = FMath::Max(WorstScale, KFScale);
				if (KFTranslation > Tolerance || KFScale > Tolerance || KFRotation > MwAnimVerifyQuatTolerance)
				{
					++Bad;
				}
				UE_LOG(LogMw, Display,
				       TEXT("verify_anim %s bones=%d groups=%d max_quat=%.8f max_dist=%.6f max_scale=%.6f"),
				       *Entry.Key, Animated.Num(), Found.Num(), KFRotation, KFTranslation, KFScale);
			}

			// Runtime step 18: the layers of a female NPC. npcanimation.cpp updateNpcBase:515-524 gives her
			// meshes/xbase_anim.kf (the xbaseanim setting) and meshes/xbase_anim_female.kf (the KF of her skeleton);
			// the second has idle4, idle5 and walkforward and no idle, so her idle belongs to the first layer and
			// her walkforward to the last. Checked here rather than on a record: no cell and no mesh are needed.
			{
				const FString FemaleSkeleton(MwBodies::BaseAnimFemaleModel);
				const TArray<FString> WantLayers = MwAnimSource::NpcLayerFiles(FemaleSkeleton, FemaleSkeleton, FString());
				FString AnimError;
				const TSharedPtr<FMwAnimSource> Female = MwAnimSource::Load(*Instance->DataFiles, FemaleSkeleton,
					                                                        WantLayers, AnimError);
				MwAnim::FGroup Idle;
				int32 IdleLayer = INDEX_NONE;
				const bool bIdle = Female.IsValid() && Female->Group(TEXT("idle"), Idle, IdleLayer);
				MwAnim::FGroup Walk;
				int32 WalkLayer = INDEX_NONE;
				const bool bWalk = Female.IsValid() && Female->Group(TEXT("walkforward"), Walk, WalkLayer);
				const bool bBoth = Female.IsValid() && Female->Layers.Num() == WantLayers.Num();
				const bool bFemaleIdle = bIdle && IdleLayer == 0 && Idle.LoopStop > Idle.LoopStart;
				const bool bFemaleWalk = bWalk && WalkLayer == Female->Layers.Num() - 1;
				UE_LOG(LogMw, Display,
				       TEXT("verify_anim layers female=%s files=%s idle=%d@%d loop=%.3f..%.3f walkforward=%d@%d"),
				       *FemaleSkeleton, Female.IsValid() ? *Female->FilesLabel() : TEXT("none"), bIdle ? 1 : 0, IdleLayer,
				       bIdle ? double(Idle.LoopStart) : 0.0, bIdle ? double(Idle.LoopStop) : 0.0, bWalk ? 1 : 0, WalkLayer);
				if (!bBoth || !bFemaleIdle || !bFemaleWalk)
				{
					UE_LOG(LogMw, Warning, TEXT("verify_anim layers: a female NPC does not take her idle from the base "
					                               "skeleton: %s"), *AnimError);
					++Bad;
				}
			}
			UE_LOG(LogMw, Display,
			       TEXT("verify_anim kfs=%d bones=%d poses=%d bad=%d max_quat=%.8f max_dist=%.6f max_scale=%.6f tol=%g"),
			       Kfs, Bones, Poses, Bad, WorstRotation, WorstTranslation, WorstScale, Tolerance);
			bOk = Kfs > 0 && Bad == 0;
		}
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1);
		}
	}));
