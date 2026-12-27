#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Characters/LimbTwist.h"
#include "BoneIndices.h"
#include "LobbyHeroAnimInstance.generated.h"

class UAnimSequence;

/** The lobby hero's emotes, in the order the emote picker shows them. */
enum class ELobbyEmote : uint8
{
	Wave,
	Salute,
	Cheer,
	Spar,
	Count
};

namespace LobbyEmotes
{
	FText GetName(ELobbyEmote Emote);
	TCHAR GetIcon(ELobbyEmote Emote);
}

/** What the game thread hands the evaluation each frame: the clips and their times, and how much of the emote shows. */
struct FLobbyHeroPose
{
	const UAnimSequence* Idle = nullptr;
	float IdleTime = 0.f;

	ELobbyEmote Emote = ELobbyEmote::Count;
	/** Seconds into the emote, and its weight over the idle (blending in and out). */
	float EmoteTime = 0.f;
	float EmoteWeight = 0.f;

	/** Clip emotes: the clip playing, and the previous one of a chain still fading out under it. */
	const UAnimSequence* Clip = nullptr;
	float ClipTime = 0.f;
	const UAnimSequence* PreviousClip = nullptr;
	float PreviousClipTime = 0.f;
	/** Clip's weight over PreviousClip. */
	float ClipBlend = 1.f;
};

/**
 * Evaluates the lobby hero without an animation graph: the idle, then the emote on top. Clip emotes sample motion-
 * captured clips; the others pose the arms from the idle with two-bone IK (a hand raised to wave, to the brow, fists in
 * the air), reading every direction from the skeleton itself rather than assuming its bone axes.
 */
USTRUCT()
struct FLobbyHeroAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FLobbyHeroAnimInstanceProxy() = default;
	explicit FLobbyHeroAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	/** Written on the game thread during the instance's update, read during evaluation. */
	FLobbyHeroPose Pose;

protected:
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	struct FArm
	{
		FCompactPoseBoneIndex Clavicle = FCompactPoseBoneIndex(INDEX_NONE);
		FCompactPoseBoneIndex Upper = FCompactPoseBoneIndex(INDEX_NONE);
		FCompactPoseBoneIndex Lower = FCompactPoseBoneIndex(INDEX_NONE);
		FCompactPoseBoneIndex Hand = FCompactPoseBoneIndex(INDEX_NONE);
		FCompactPoseBoneIndex Middle = FCompactPoseBoneIndex(INDEX_NONE);
		FCompactPoseBoneIndex Thumb = FCompactPoseBoneIndex(INDEX_NONE);
		/** Each finger's three joints, knuckle first, for a fist. */
		TArray<FCompactPoseBoneIndex, TInlineAllocator<12>> Fingers;
		/** +1 for the right arm, -1 for the left: which way is outward. */
		float Side = 1.f;

		bool IsValid() const { return Clavicle.IsValid() && Upper.IsValid() && Lower.IsValid() && Hand.IsValid() && Middle.IsValid() && Thumb.IsValid(); }
	};

	/** How a procedural emote places one arm this frame, in component space. */
	struct FArmGoal
	{
		FVector Hand;
		FVector Elbow;
		/** The way the fingers and the thumb point once there. */
		FVector Fingers;
		FVector Thumb;
		/** Degrees the shoulder lifts, and each finger joint curls. */
		float ShoulderLift = 0.f;
		float FingerCurl = 0.f;
	};

	/** The idle with the emote on it, before the arms' roll is spread along them. */
	void EvaluateClipsAndEmote(FPoseContext& Output);
	void CacheArms();
	void EvaluateClips(FPoseContext& Emote, const FPoseContext& Idle) const;
	void EvaluateProcedural(FPoseContext& Emote) const;
	static void PoseArm(FCSPose<FCompactPose>& Pose, const FArm& Arm, const FArmGoal& Goal);

	FArm RightArm;
	FArm LeftArm;
	FCompactPoseBoneIndex Head = FCompactPoseBoneIndex(INDEX_NONE);
	FLimbTwist Twist;
	uint16 CachedBonesSerial = MAX_uint16;
};

/**
 * The lobby hero's animation: a looping idle, and an emote on request that blends in, plays and blends back out.
 * Native, with no animation blueprint: AFrontendHUD's ALobbyHero hands it the clips.
 */
UCLASS(Transient, NotBlueprintable)
class IRONVEIL_API ULobbyHeroAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** The idle, and the clips the spar emote chains (any may be missing; the emote is then skipped). */
	void SetClips(UAnimSequence* InIdle, const TArray<UAnimSequence*>& InSparChain);

	/** Starts an emote, cutting short one already playing. False if it cannot play (its clips are missing). */
	bool PlayEmote(ELobbyEmote Emote);
	bool IsPlayingEmote() const { return Current.Emote != ELobbyEmote::Count; }
	static bool IsAvailable(ELobbyEmote Emote, int32 SparClipCount);

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	float GetEmoteDuration(ELobbyEmote Emote) const;
	void UpdateClipChain();

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> Idle;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> SparChain;

	FLobbyHeroPose Current;
	float EmoteDuration = 0.f;
};
