#include "World/MwAnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "BoneContainer.h"
#include "Components/SkeletalMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "MwLog.h"

// Runtime step 18: every actor of every cell plays its idle (in step 17 only the actors of the cells that were up
// when the map started did, so its cost could be measured before it was put on all of them).
static TAutoConsoleVariable<int32> CVarAnimIdle(TEXT("mw.Anim.Idle"), 1,
	TEXT("1: the actors of the cells play the idle group of their KF (runtime step 17); 0: they stand in the reference pose"));
static TAutoConsoleVariable<FString> CVarAnimIdleGroup(TEXT("mw.Anim.IdleGroup"), TEXT("idle"),
	TEXT("The group of the KF the actors of the cells play when mw.Anim.Idle is 1"));

// The update rate of the animation of an actor (the owner's decision 1 of runtime step 18). The engine does the
// counting: with update rate optimisation (URO) on, a component the renderer has not drawn does not tick its pose
// at all, and a drawn one ticks it every frame while it is big on the screen and less often as it shrinks.
static TAutoConsoleVariable<int32> CVarAnimUro(TEXT("mw.Anim.URO"), 1,
	TEXT("1 (the default): the engine updates the animation of an actor by its size on the screen and not at all when")
	TEXT(" it is not drawn (USkinnedMeshComponent::bEnableUpdateRateOptimizations and VisibilityBasedAnimTickOption);")
	TEXT(" 0: every actor is ticked every frame, drawn or not (the way of runtime step 17)"));
static TAutoConsoleVariable<float> CVarAnimUroRate0(TEXT("mw.Anim.Uro.Rate0"), 0.01f,
	TEXT("The size on the screen (the engine's MaxDistanceFactor: the square of the screen radius of the bounds, as the")
	TEXT(" LODs measure it) at or above which an actor still updates its animation every frame. An actor of 180 cm is")
	TEXT(" that big nearer than about 9 m; the engine's own default is 0.24, about 2 m, which is too near for us"));
static TAutoConsoleVariable<float> CVarAnimUroRate1(TEXT("mw.Anim.Uro.Rate1"), 0.0015f,
	TEXT("Below mw.Anim.Uro.Rate0 and at or above this: one frame is skipped between updates (about 9-23 m for an actor")
	TEXT(" of 180 cm). Below it: two frames are skipped, the engine's third step"));
static TAutoConsoleVariable<int32> CVarAnimUroDebug(TEXT("mw.Anim.Uro.Debug"), 0,
	TEXT("1: draws the update rate of every actor of the world on the screen (USkinnedMeshComponent::bDisplayDebugUpdateRateOptimizations);")
	TEXT(" the engine's a.URO.Draw 1 draws the same for every skinned mesh"));

bool MwAnimIdleEnabled()
{
	return CVarAnimIdle.GetValueOnAnyThread() != 0;
}

FString MwAnimIdleGroup()
{
	const FString Group = CVarAnimIdleGroup.GetValueOnAnyThread().ToLower();
	return Group.IsEmpty() ? FString(TEXT("idle")) : Group;
}

bool MwAnimUroEnabled()
{
	return CVarAnimUro.GetValueOnAnyThread() != 0;
}

void MwAnimConfigureComponent(USkeletalMeshComponent* Component)
{
	if (!Component)
	{
		return;
	}
	const bool bUro = MwAnimUroEnabled();
	// Not drawn for a second (the engine's own grace): no pose tick at all. The other options of this flag would
	// still tick the graph, which is the work we are saving.
	Component->VisibilityBasedAnimTickOption = bUro
		? EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered
		: EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Component->bEnableUpdateRateOptimizations = bUro ? 1 : 0;
	Component->bDisplayDebugUpdateRateOptimizations = bUro && CVarAnimUroDebug.GetValueOnAnyThread() != 0 ? 1 : 0;
	// The engine makes the parameters when the component registers (USkinnedMeshComponent::InitializeBeforeRegister)
	// and calls this delegate with them; the thresholds of the engine measure size on the screen, not metres, so the
	// two of them are written here from our cvars. Note that the engine shares one set of parameters between the
	// components of one owner actor (FAnimUpdateRateManager keys them by GetOwner), and every actor of a cell hangs
	// off one AMwCell: within one cell the nearest drawn actor of them all decides the rate of the rest, while the
	// "not drawn at all" cut above stays per component. The copies of mw.anim_probe are actors of their own, so each
	// of them gets its own rate.
	Component->OnAnimUpdateRateParamsCreated.BindLambda([](FAnimUpdateRateParameters* Params)
	{
		if (!Params)
		{
			return;
		}
		const float Rate0 = CVarAnimUroRate0.GetValueOnAnyThread();
		const float Rate1 = CVarAnimUroRate1.GetValueOnAnyThread();
		Params->BaseVisibleDistanceFactorThesholds.Reset();
		if (Rate0 > 0.0f)
		{
			Params->BaseVisibleDistanceFactorThesholds.Add(Rate0);
		}
		if (Rate1 > 0.0f && Rate1 < Rate0)
		{
			Params->BaseVisibleDistanceFactorThesholds.Add(Rate1);
		}
	});
}

void FMwAnimNode_KfPose::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);
	Instance = nullptr;
	if (Context.AnimInstanceProxy)
	{
		Instance = Cast<UMwAnimInstance>(Context.AnimInstanceProxy->GetAnimInstanceObject());
	}
}

void FMwAnimNode_KfPose::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	FAnimNode_Base::CacheBones_AnyThread(Context);
}

void FMwAnimNode_KfPose::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	// Nothing to choose: the actor plays one group, and its time is advanced on the game thread.
}

void FMwAnimNode_KfPose::Evaluate_AnyThread(FPoseContext& Output)
{
	if (!Instance || !Instance->HasAnim() || !Instance->Source().IsValid())
	{
		Output.ResetToRefPose();
		return;
	}
	// The pose of the frame: the bind pose of every bone of the mesh, the channels of the KF over it. Every bone of
	// the pose is written, so nothing of it is left uninitialised by the engine. Only the layer that owns the group
	// drives the bones (Animation::resetActiveGroups attaches the controllers of that source and no other).
	MwAnimSource::LocalPoses(*Instance->Source(), Instance->Binding(), Instance->Layer(), Instance->GroupTime(),
	                         LocalPoses);
	const FBoneContainer& Container = Output.Pose.GetBoneContainer();
	for (int32 Index = 0; Index < Output.Pose.GetNumBones(); ++Index)
	{
		const FCompactPoseBoneIndex Compact(Index);
		const int32 MeshBone = Container.MakeMeshPoseIndex(Compact).GetInt();
		Output.Pose[Compact] = LocalPoses.IsValidIndex(MeshBone) ? LocalPoses[MeshBone] : FTransform::Identity;
	}
}

bool UMwAnimInstance::Play(const TSharedPtr<FMwAnimSource>& InSource, const FMwAnimBinding& InBinding,
	const FString& InGroup, float InPhase, float FreezeTime, bool bLoopGroup)
{
	// The group is looked up before anything is written, so a failed play leaves whatever the instance played
	// before (an idle, say) untouched.
	MwAnim::FGroup Found;
	int32 FoundLayer = INDEX_NONE;
	const bool bFound = Source_.IsValid() && InSource.IsValid() && InSource->Group(InGroup.ToLower(), Found, FoundLayer);
	if (!bFound)
	{
		return false;
	}
	Source_ = InSource;
	Binding_ = InBinding;
	Group = InGroup.ToLower();
	Loop = Found;
	LayerIndex = FoundLayer;
	bPlaying = true;
	bLoopPlayback = bLoopGroup;
	if (!bLoopGroup)
	{
		// Once, not between the loop keys: the group starts at its "name: start" key (the phase seeds nothing
		// here - a one-shot has no loop to be a part of).
		Time = Loop.Start;
	}
	else
	{
		Time = MwAnimSource::LoopTime(Loop, InPhase);
	}
	bFrozen = FreezeTime >= 0.0f;
	if (bFrozen)
	{
		Time = FreezeTime;
	}
	return true;
}

void UMwAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	if (!bPlaying || bFrozen)
	{
		return;
	}
	if (!bLoopPlayback)
	{
		// Once through the group: elapsed time advances to the "name: stop" key and no further, and the pose of
		// that last frame is held there (the node keeps evaluating it; nothing is reset and HasAnim stays true).
		Time = FMath::Min(Time + DeltaSeconds, Loop.Stop);
		return;
	}
	// The group repeats between its loop keys; the phase the actor started at is what seeds its idle. With the update
	// rate optimisation of runtime step 18 this is not called every frame, and DeltaSeconds is then the whole time of
	// the frames the engine skipped (USkeletalMeshComponent::TickPose adds the parameters' TimeAdjustment), so the
	// idle keeps its pace whatever the rate; AdvanceTime wraps any delta into the loop.
	Time = MwAnimSource::AdvanceTime(Loop, Time, DeltaSeconds);
}

UMwAnimInstance* MwAnimPlay(USkeletalMeshComponent* Component, const TSharedPtr<FMwAnimSource>& Source,
	const FMwAnimBinding& Binding, const FString& Group, float Phase, float FreezeTime, bool bLoopGroup)
{
	if (!Component || !Source.IsValid())
	{
		return nullptr;
	}
	const FString Files = Source->FilesLabel();
	// The component takes the instance only once it is registered and has its mesh (USkeletalMeshComponent::InitAnim).
	Component->SetAnimInstanceClass(UMwAnimInstance::StaticClass());
	UMwAnimInstance* Instance = Cast<UMwAnimInstance>(Component->GetAnimInstance());
	if (!Instance)
	{
		Component->InitializeAnimScriptInstance(true);
		Instance = Cast<UMwAnimInstance>(Component->GetAnimInstance());
	}
	if (!Instance)
	{
		UE_LOG(LogMw, Warning, TEXT("anim %s: the component takes no anim instance"), *Files);
		return nullptr;
	}
	if (!Instance->Play(Source, Binding, Group, Phase, FreezeTime, bLoopGroup))
	{
		// A group none of the layers has (xbase_anim_female.kf has idle4 and idle5, no idle, and the idle of a
		// woman comes from xbase_anim.kf): say it once per model and group, not once per actor.
		static TSet<FString> Warned;
		const FString Key = Files + TEXT("/") + Group;
		if (!Warned.Contains(Key))
		{
			Warned.Add(Key);
			UE_LOG(LogMw, Warning, TEXT("anim %s: no group %s in it"), *Files, *Group);
		}
		return nullptr;
	}
	return Instance;
}
