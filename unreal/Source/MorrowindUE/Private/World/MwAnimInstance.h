#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Data/MwAnimSource.h"
#include "MwAnimInstance.generated.h"

class USkeletalMeshComponent;

// Runtime step 17: the animation of an actor of Morrowind, given to the engine by an AnimInstance of our own.
// There is no AnimBlueprint and no UAnimSequence: the graph of the instance is a single node, which asks
// Data/MwAnimSource.cpp for the local pose of every bone of the mesh at the time the actor has reached and writes
// it to the pose the engine skins the mesh with (FAnimInstanceProxy::GetCustomRootNode is the hook the engine gives
// a C++ instance with no blueprint). The KF data is shared by every actor of the model; an actor carries only its
// time in the group and the phase its reference seeded.

// The node: one KF pose for the whole mesh.
struct FMwAnimNode_KfPose : public FAnimNode_Base
{
	// The instance that owns the state of the animation (the proxy is owned by it, so it lives as long as the node).
	class UMwAnimInstance* Instance = nullptr;

	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;

private:
	// The pose of the frame, per bone of the mesh: scratch of Evaluate_AnyThread, one evaluation at a time.
	TArray<FTransform> LocalPoses;
};

// The proxy of the instance: its root node is ours, and it owns the node.
struct FMwAnimInstanceProxy : public FAnimInstanceProxy
{
	FMwAnimNode_KfPose Node;

	virtual ~FMwAnimInstanceProxy() = default;
	virtual FAnimNode_Base* GetCustomRootNode() override { return &Node; }
	virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override { OutNodes.Add(&Node); }
};

// The animation of one skinned component: the KF it plays, the bones of its mesh the KF drives, and the time of
// the group this actor has reached.
UCLASS()
class UMwAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	// The group to play and the phase of its loop to start at; FreezeTime at or above 0 holds the actor at that
	// time of the group instead of playing (the frames of a cycle are taken that way). bLoopGroup (the default,
	// the way of runtime steps 17-18) repeats the group between its loop keys; false plays it once, from its
	// "name: start" key to its "name: stop" key, and holds the last pose there. False when the KF has no such
	// group.
	bool Play(const TSharedPtr<FMwAnimSource>& InSource, const FMwAnimBinding& InBinding, const FString& InGroup,
		float InPhase, float FreezeTime = -1.0f, bool bLoopGroup = true);

	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FMwAnimInstanceProxy(); }
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	// What the node reads.
	bool HasAnim() const { return bPlaying; }
	const TSharedPtr<FMwAnimSource>& Source() const { return Source_; }
	const FMwAnimBinding& Binding() const { return Binding_; }
	// Which layer of the source the group that plays comes from.
	int32 Layer() const { return LayerIndex; }
	// The time of the group the actor is at, and whether it is held there instead of playing through it.
	float GroupTime() const { return Time; }
	void SetTime(float InTime) { Time = InTime; }
	void SetFrozen(bool bInFrozen) { bFrozen = bInFrozen; }

private:
	TSharedPtr<FMwAnimSource> Source_;
	FMwAnimBinding Binding_;
	// The group that plays and its loop, and where in it the actor is. The loop comes from one layer of the
	// source - the last that has the group (animation.cpp:815) - and LayerIndex says which.
	FString Group;
	MwAnim::FGroup Loop;
	int32 LayerIndex = INDEX_NONE;
	float Time = 0.0f;
	bool bPlaying = false;
	bool bFrozen = false;
	// False: the group plays once (start to stop) and holds its last pose instead of repeating between the loop
	// keys.
	bool bLoopPlayback = true;
};

// The animation of a component of the world: the KF of its model, the group, and the phase seeded by the reference.
// Null when the model has no KF, the KF has no such group, or the component cannot take an anim instance.
UMwAnimInstance* MwAnimPlay(USkeletalMeshComponent* Component, const TSharedPtr<FMwAnimSource>& Source,
	const FMwAnimBinding& Binding, const FString& Group, float Phase, float FreezeTime = -1.0f,
	bool bLoopGroup = true);

// mw.Anim.Idle: 1 (the default) makes every actor of every cell play its idle (runtime step 18; 0 leaves them in
// the reference pose). The group it plays, and the seconds of the game a second of the idle advances by.
bool MwAnimIdleEnabled();
FString MwAnimIdleGroup();

// mw.Anim.URO: 1 (the default) lets the engine update the animation of an actor less often when it is far and not
// at all when it is not drawn (the owner's decision 1 of runtime step 18).
bool MwAnimUroEnabled();

// How an actor's skinned component is given to the engine before it registers. With mw.Anim.URO 1:
// VisibilityBasedAnimTickOption = OnlyTickPoseWhenRendered, so a component the renderer has not drawn for a second
// does not tick its pose at all, and bEnableUpdateRateOptimizations, so the engine (URO) updates the pose of an
// actor every frame while it is big on the screen and every 2nd, 3rd frame as it gets smaller - the two thresholds
// of mw.Anim.Uro.Rate0 and mw.Anim.Uro.Rate1 say where. On its update frames the engine passes the whole time the
// skipped frames cost (USkeletalMeshComponent::TickPose adds FAnimUpdateRateParameters::GetTimeAdjustment), which
// is what our node needs to keep the idle in step with the clock. With mw.Anim.URO 0 the component is ticked the
// plain way: every frame, drawn or not.
void MwAnimConfigureComponent(USkeletalMeshComponent* Component);
