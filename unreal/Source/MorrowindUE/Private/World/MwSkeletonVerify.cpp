#include "Containers/Ticker.h"
#include "Data/MwCachePaths.h"
#include "Data/MwDataFiles.h"
#include "Data/MwNif.h"
#include "Data/MwNifSkinned.h"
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

// Runtime step 13: the vertices of skinned NIFs as the game places them (MwNifSkinnedPoints) against the es3
// reference of tools/tes3tool/skeleton_reference.py (OpenMW's rule over es3's reading of the same files).
static FAutoConsoleCommandWithWorldAndArgs GMwVerifySkeletons(
	TEXT("mw.verify_skeletons"),
	TEXT("Compares the placed vertices of the models of reference=<skeletons.json> (default <cache>/reports/skeletons.json) with the reference; tol=<units> (default 0.001); quit exits afterwards (code 1 on a difference)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
		FString Reference = Paths.Root / TEXT("reports") / TEXT("skeletons.json");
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
		bool bOk = Instance && Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) && FFileHelper::LoadFileToString(Text, *Reference) &&
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid();
		if (!bOk)
		{
			UE_LOG(LogMw, Error, TEXT("verify_skeletons FAILED: no Data Files or no reference %s"), *Reference);
		}
		else
		{
			int32 Models = 0, Shapes = 0, Points = 0, Bad = 0;
			double Worst = 0.0;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Model : Json->Values)
			{
				const TSharedPtr<FJsonObject> Ref = Model.Value->AsObject();
				if (!Ref.IsValid() || Ref->HasField(TEXT("error")))
				{
					continue;
				}
				++Models;
				TArray<uint8> Bytes;
				FMwNif Nif;
				FString Error;
				TArray<int32> Blocks;
				TArray<TArray<FVector>> Placed;
				if (!Instance->DataFiles->Read(Model.Key, Bytes) || !MwParseNif(Bytes, Nif, Error) || !MwNifSkinnedPoints(Nif, Blocks, Placed, Error))
				{
					UE_LOG(LogMw, Warning, TEXT("verify_skeletons %s: %s"), *Model.Key, Error.IsEmpty() ? TEXT("not read") : *Error);
					++Bad;
					continue;
				}
				TMap<int32, TSharedPtr<FJsonObject>> ByNode;
				for (const TSharedPtr<FJsonValue>& Shape : Ref->GetArrayField(TEXT("shapes")))
				{
					ByNode.Add(static_cast<int32>(Shape->AsObject()->GetNumberField(TEXT("node"))), Shape->AsObject());
				}
				double ModelWorst = 0.0;
				for (int32 S = 0; S < Blocks.Num(); ++S)
				{
					const TSharedPtr<FJsonObject>* Shape = ByNode.Find(Blocks[S]);
					const TArray<TSharedPtr<FJsonValue>>* RefPoints = nullptr;
					if (!Shape || !(*Shape)->TryGetArrayField(TEXT("points"), RefPoints) || RefPoints->Num() != Placed[S].Num())
					{
						UE_LOG(LogMw, Warning, TEXT("verify_skeletons %s: shape block %d has no reference with %d points"), *Model.Key, Blocks[S], Placed[S].Num());
						++Bad;
						continue;
					}
					++Shapes;
					for (int32 P = 0; P < Placed[S].Num(); ++P)
					{
						const TArray<TSharedPtr<FJsonValue>>& C = (*RefPoints)[P]->AsArray();
						const FVector Expected(C[0]->AsNumber(), C[1]->AsNumber(), C[2]->AsNumber());
						ModelWorst = FMath::Max(ModelWorst, FVector::Dist(Expected, Placed[S][P]));
						++Points;
					}
				}
				Worst = FMath::Max(Worst, ModelWorst);
				if (ModelWorst > Tolerance)
				{
					++Bad;
				}
				UE_LOG(LogMw, Display, TEXT("verify_skeletons %s shapes=%d max_dist=%.6f"), *Model.Key, Blocks.Num(), ModelWorst);
			}
			UE_LOG(LogMw, Display, TEXT("verify_skeletons models=%d shapes=%d points=%d bad=%d max_dist=%.6f tol=%g"), Models, Shapes, Points, Bad, Worst, Tolerance);
			bOk = Models > 0 && Bad == 0;
		}
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1);
		}
	}));
