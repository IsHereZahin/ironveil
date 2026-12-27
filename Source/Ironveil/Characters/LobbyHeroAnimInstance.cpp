#include "Characters/LobbyHeroAnimInstance.h"

#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "TwoBoneIK.h"
#include "UI/IronveilUIResources.h"

#define LOCTEXT_NAMESPACE "IronveilLobbyHero"

namespace
{
	constexpr float EmoteBlendInSeconds = 0.3f;
	constexpr float EmoteBlendOutSeconds = 0.45f;
	/** Consecutive clips of a chain overlap by this much, the next fading in over the last. */
	constexpr float EmoteChainCrossfadeSeconds = 0.15f;

	constexpr float EmoteWaveSeconds = 2.8f;
	constexpr float EmoteSaluteSeconds = 2.5f;
	constexpr float EmoteCheerSeconds = 2.7f;

	// The mannequins' component space (see FWeaponPresentation::CarryTransform): X to the body's left, Y forward, Z up.
	const FVector MannequinLeft(1.f, 0.f, 0.f);
	const FVector MannequinForward(0.f, 1.f, 0.f);
	const FVector MannequinUp(0.f, 0.f, 1.f);

	float EmoteSmoothStep(float X)
	{
		X = FMath::Clamp(X, 0.f, 1.f);
		return X * X * (3.f - 2.f * X);
	}
}

FText LobbyEmotes::GetName(ELobbyEmote Emote)
{
	switch (Emote)
	{
	case ELobbyEmote::Wave: return LOCTEXT("Wave", "Wave");
	case ELobbyEmote::Salute: return LOCTEXT("Salute", "Salute");
	case ELobbyEmote::Cheer: return LOCTEXT("Cheer", "Cheer");
	case ELobbyEmote::Spar: return LOCTEXT("Spar", "Spar");
	default: return FText::GetEmpty();
	}
}

TCHAR LobbyEmotes::GetIcon(ELobbyEmote Emote)
{
	switch (Emote)
	{
	case ELobbyEmote::Wave: return IronveilIcons::EmoteWave;
	case ELobbyEmote::Salute: return IronveilIcons::EmoteSalute;
	case ELobbyEmote::Cheer: return IronveilIcons::EmoteCheer;
	case ELobbyEmote::Spar: return IronveilIcons::EmoteSpar;
	default: return 0;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Evaluation (any thread).

bool FLobbyHeroAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	EvaluateClipsAndEmote(Output);
	Twist.Apply(Output.Pose);
	return true;
}

void FLobbyHeroAnimInstanceProxy::EvaluateClipsAndEmote(FPoseContext& Output)
{
	if (Pose.Idle)
	{
		FAnimationPoseData IdleData(Output);
		Pose.Idle->GetAnimationPose(IdleData, FAnimExtractContext(static_cast<double>(Pose.IdleTime), false, FDeltaTimeRecord(), true));
	}
	else
	{
		Output.ResetToRefPose();
	}
	if (Pose.Emote == ELobbyEmote::Count || Pose.EmoteWeight <= 0.f)
	{
		return;
	}

	CacheArms();
	FPoseContext Emote(Output);
	if (Pose.Clip)
	{
		EvaluateClips(Emote, Output);
	}
	else
	{
		Emote = Output;
		EvaluateProcedural(Emote);
	}
	FAnimationPoseData OutputData(Output);
	const FAnimationPoseData EmoteData(Emote);
	FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutputData, EmoteData, 1.f - Pose.EmoteWeight);
}

void FLobbyHeroAnimInstanceProxy::EvaluateClips(FPoseContext& Emote, const FPoseContext& Idle) const
{
	FAnimationPoseData EmoteData(Emote);
	Pose.Clip->GetAnimationPose(EmoteData, FAnimExtractContext(static_cast<double>(Pose.ClipTime)));
	if (Pose.PreviousClip && Pose.ClipBlend < 1.f)
	{
		FPoseContext Previous(Emote);
		FAnimationPoseData PreviousData(Previous);
		Pose.PreviousClip->GetAnimationPose(PreviousData, FAnimExtractContext(static_cast<double>(Pose.PreviousClipTime)));
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(EmoteData, PreviousData, Pose.ClipBlend);
	}
	// The hero keeps to its spot on the stage: any travel in a clip's root is replaced by the idle's.
	const FCompactPoseBoneIndex Root(0);
	Emote.Pose[Root] = Idle.Pose[Root];
}

void FLobbyHeroAnimInstanceProxy::EvaluateProcedural(FPoseContext& Emote) const
{
	if (!RightArm.IsValid() || !LeftArm.IsValid())
	{
		return;
	}
	FCSPose<FCompactPose> Body;
	Body.InitPose(Emote.Pose);
	const float Time = Pose.EmoteTime;
	const FVector RightShoulder = Body.GetComponentSpaceTransform(RightArm.Upper).GetLocation();
	const FVector LeftShoulder = Body.GetComponentSpaceTransform(LeftArm.Upper).GetLocation();
	const FVector HeadBase = Head.IsValid() ? Body.GetComponentSpaceTransform(Head).GetLocation() : (RightShoulder + LeftShoulder) * 0.5f + MannequinUp * 15.f;
	const FVector Right = -MannequinLeft;

	switch (Pose.Emote)
	{
	case ELobbyEmote::Wave:
	{
		// The right hand up beside the head, open, swinging side to side from the elbow.
		const float Swing = FMath::Sin(UE_TWO_PI * 1.7f * (Time - 0.25f)) * EmoteSmoothStep((Time - 0.25f) / 0.35f);
		const float Tilt = FMath::DegreesToRadians(18.f * Swing);
		FArmGoal Goal;
		Goal.Hand = RightShoulder + Right * (26.f + 8.f * Swing) + MannequinUp * 42.f + MannequinForward * 12.f;
		Goal.Elbow = RightShoulder + Right * 46.f - MannequinUp * 14.f - MannequinForward * 6.f;
		Goal.Fingers = (MannequinUp * FMath::Cos(Tilt) + Right * FMath::Sin(Tilt)).GetSafeNormal();
		Goal.Thumb = MannequinLeft;
		Goal.ShoulderLift = 12.f;
		PoseArm(Body, RightArm, Goal);
		break;
	}
	case ELobbyEmote::Salute:
	{
		// The right hand flat at the brow, elbow out to the side, held.
		FArmGoal Goal;
		Goal.Hand = HeadBase + MannequinUp * 9.f + MannequinForward * 15.f + Right * 18.f;
		Goal.Elbow = RightShoulder + Right * 40.f + MannequinForward * 24.f - MannequinUp * 6.f;
		Goal.Fingers = (MannequinLeft * 0.9f + MannequinUp * 0.35f - MannequinForward * 0.1f).GetSafeNormal();
		Goal.Thumb = (-MannequinForward * 0.4f - MannequinUp * 0.9f).GetSafeNormal();
		Goal.ShoulderLift = 6.f;
		PoseArm(Body, RightArm, Goal);
		break;
	}
	case ELobbyEmote::Cheer:
	{
		// Both fists thrown up, pumping.
		const float Pump = 0.5f - 0.5f * FMath::Cos(UE_TWO_PI * 1.4f * Time);
		for (const FArm* Arm : { &RightArm, &LeftArm })
		{
			const FVector Out = Arm->Side > 0.f ? Right : MannequinLeft;
			const FVector Shoulder = Arm->Side > 0.f ? RightShoulder : LeftShoulder;
			FArmGoal Goal;
			Goal.Hand = Shoulder + Out * 17.f + MannequinUp * (40.f + 7.f * Pump) + MannequinForward * 5.f;
			Goal.Elbow = Shoulder + Out * 46.f + MannequinUp * 10.f - MannequinForward * 8.f;
			Goal.Fingers = (MannequinUp + Out * 0.15f).GetSafeNormal();
			Goal.Thumb = -Out;
			Goal.ShoulderLift = 16.f;
			Goal.FingerCurl = 72.f;
			PoseArm(Body, *Arm, Goal);
		}
		break;
	}
	default:
		break;
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Body), Emote.Pose);
}

void FLobbyHeroAnimInstanceProxy::PoseArm(FCSPose<FCompactPose>& Body, const FArm& Arm, const FArmGoal& Goal)
{
	// The collarbone first: a raised arm with a still shoulder looks bolted on.
	if (Goal.ShoulderLift != 0.f)
	{
		FTransform Clavicle = Body.GetComponentSpaceTransform(Arm.Clavicle);
		Clavicle.SetRotation(FQuat(MannequinForward, FMath::DegreesToRadians(Goal.ShoulderLift * Arm.Side)) * Clavicle.GetRotation());
		Body.SafeSetCSBoneTransforms({ FBoneTransform(Arm.Clavicle, Clavicle) });
	}

	// The way the fingers and the thumb leave the wrist, in the hand's own frame, as this skeleton has them.
	FTransform Upper = Body.GetComponentSpaceTransform(Arm.Upper);
	FTransform Lower = Body.GetComponentSpaceTransform(Arm.Lower);
	FTransform Hand = Body.GetComponentSpaceTransform(Arm.Hand);
	const FVector FingersInHand = Hand.InverseTransformVectorNoScale(Body.GetComponentSpaceTransform(Arm.Middle).GetLocation() - Hand.GetLocation()).GetSafeNormal();
	const FVector ThumbInHand = Hand.InverseTransformVectorNoScale(Body.GetComponentSpaceTransform(Arm.Thumb).GetLocation() - Hand.GetLocation()).GetSafeNormal();

	AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Goal.Elbow, Goal.Hand, /*bAllowStretching*/ false, 1.0, 1.0);
	// Turn the hand so its fingers and thumb point where the goal says.
	const FQuat HandFrame = FRotationMatrix::MakeFromXY(FingersInHand, ThumbInHand).ToQuat();
	const FQuat GoalFrame = FRotationMatrix::MakeFromXY(Goal.Fingers, Goal.Thumb).ToQuat();
	Hand.SetRotation(GoalFrame * HandFrame.Inverse());
	Body.SafeSetCSBoneTransforms({ FBoneTransform(Arm.Upper, Upper), FBoneTransform(Arm.Lower, Lower), FBoneTransform(Arm.Hand, Hand) });

	if (Goal.FingerCurl > 0.f)
	{
		// A fist: every finger joint turns toward the palm, knuckle first, so the curl adds up along each finger.
		const FVector PalmOut = FVector::CrossProduct(Goal.Fingers, Goal.Thumb).GetSafeNormal() * Arm.Side;
		const FQuat Curl(FVector::CrossProduct(Goal.Fingers, PalmOut).GetSafeNormal(), FMath::DegreesToRadians(Goal.FingerCurl));
		for (const FCompactPoseBoneIndex& Joint : Arm.Fingers)
		{
			FTransform JointTransform = Body.GetComponentSpaceTransform(Joint);
			JointTransform.SetRotation(Curl * JointTransform.GetRotation());
			Body.SafeSetCSBoneTransforms({ FBoneTransform(Joint, JointTransform) });
		}
	}
}

void FLobbyHeroAnimInstanceProxy::CacheArms()
{
	const FBoneContainer& Bones = GetRequiredBones();
	if (Bones.GetSerialNumber() == CachedBonesSerial)
	{
		return;
	}
	CachedBonesSerial = Bones.GetSerialNumber();

	auto Find = [&Bones](const FString& Name)
	{
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(FName(*Name));
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	auto FillArm = [&Find](FArm& Arm, const TCHAR* Suffix, float Side)
	{
		Arm.Side = Side;
		Arm.Clavicle = Find(FString::Printf(TEXT("clavicle_%s"), Suffix));
		Arm.Upper = Find(FString::Printf(TEXT("upperarm_%s"), Suffix));
		Arm.Lower = Find(FString::Printf(TEXT("lowerarm_%s"), Suffix));
		Arm.Hand = Find(FString::Printf(TEXT("hand_%s"), Suffix));
		Arm.Middle = Find(FString::Printf(TEXT("middle_01_%s"), Suffix));
		Arm.Thumb = Find(FString::Printf(TEXT("thumb_01_%s"), Suffix));
		Arm.Fingers.Reset();
		for (const TCHAR* Finger : { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") })
		{
			for (int32 Joint = 1; Joint <= 3; ++Joint)
			{
				const FCompactPoseBoneIndex Index = Find(FString::Printf(TEXT("%s_%02d_%s"), Finger, Joint, Suffix));
				if (Index.IsValid())
				{
					Arm.Fingers.Add(Index);
				}
			}
		}
	};
	FillArm(RightArm, TEXT("r"), 1.f);
	FillArm(LeftArm, TEXT("l"), -1.f);
	Head = Find(TEXT("head"));
}

// ---------------------------------------------------------------------------------------------------------------------
// The instance (game thread).

void ULobbyHeroAnimInstance::SetClips(UAnimSequence* InIdle, const TArray<UAnimSequence*>& InSparChain)
{
	Idle = InIdle;
	SparChain.Reset();
	for (UAnimSequence* Clip : InSparChain)
	{
		if (Clip)
		{
			SparChain.Add(Clip);
		}
	}
}

bool ULobbyHeroAnimInstance::IsAvailable(ELobbyEmote Emote, int32 SparClipCount)
{
	return Emote != ELobbyEmote::Count && (Emote != ELobbyEmote::Spar || SparClipCount > 0);
}

bool ULobbyHeroAnimInstance::PlayEmote(ELobbyEmote Emote)
{
	if (!IsAvailable(Emote, SparChain.Num()))
	{
		return false;
	}
	Current.Emote = Emote;
	Current.EmoteTime = 0.f;
	Current.EmoteWeight = 0.f;
	EmoteDuration = GetEmoteDuration(Emote);
	UpdateClipChain();
	return true;
}

float ULobbyHeroAnimInstance::GetEmoteDuration(ELobbyEmote Emote) const
{
	switch (Emote)
	{
	case ELobbyEmote::Wave: return EmoteWaveSeconds;
	case ELobbyEmote::Salute: return EmoteSaluteSeconds;
	case ELobbyEmote::Cheer: return EmoteCheerSeconds;
	case ELobbyEmote::Spar:
	{
		float Total = 0.f;
		for (const UAnimSequence* Clip : SparChain)
		{
			Total += Clip->GetPlayLength();
		}
		return FMath::Max(Total - EmoteChainCrossfadeSeconds * (SparChain.Num() - 1), 0.1f);
	}
	default: return 0.f;
	}
}

void ULobbyHeroAnimInstance::UpdateClipChain()
{
	Current.Clip = nullptr;
	Current.PreviousClip = nullptr;
	Current.ClipBlend = 1.f;
	if (Current.Emote != ELobbyEmote::Spar)
	{
		return;
	}
	// Clip i starts where clip i - 1 ends, less the crossfade: find the last one started.
	float Start = 0.f;
	float PreviousStart = 0.f;
	for (int32 Index = 0; Index < SparChain.Num(); ++Index)
	{
		const UAnimSequence* Clip = SparChain[Index];
		const bool bLast = Index == SparChain.Num() - 1;
		const float NextStart = Start + Clip->GetPlayLength() - EmoteChainCrossfadeSeconds;
		if (bLast || Current.EmoteTime < NextStart)
		{
			const float IntoClip = Current.EmoteTime - Start;
			Current.Clip = Clip;
			Current.ClipTime = FMath::Clamp(IntoClip, 0.f, Clip->GetPlayLength());
			if (Index > 0 && IntoClip < EmoteChainCrossfadeSeconds)
			{
				const UAnimSequence* Previous = SparChain[Index - 1];
				Current.PreviousClip = Previous;
				Current.PreviousClipTime = FMath::Min(Current.EmoteTime - PreviousStart, Previous->GetPlayLength());
				Current.ClipBlend = FMath::Clamp(IntoClip / EmoteChainCrossfadeSeconds, 0.f, 1.f);
			}
			return;
		}
		PreviousStart = Start;
		Start = NextStart;
	}
}

void ULobbyHeroAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	Current.Idle = Idle;
	if (Idle)
	{
		Current.IdleTime = FMath::Fmod(Current.IdleTime + DeltaSeconds, FMath::Max(Idle->GetPlayLength(), UE_KINDA_SMALL_NUMBER));
	}
	if (IsPlayingEmote())
	{
		Current.EmoteTime += DeltaSeconds;
		if (Current.EmoteTime >= EmoteDuration)
		{
			Current.Emote = ELobbyEmote::Count;
			Current.EmoteWeight = 0.f;
			UpdateClipChain();
		}
		else
		{
			Current.EmoteWeight = EmoteSmoothStep(Current.EmoteTime / EmoteBlendInSeconds) * EmoteSmoothStep((EmoteDuration - Current.EmoteTime) / EmoteBlendOutSeconds);
			UpdateClipChain();
		}
	}
	GetProxyOnGameThread<FLobbyHeroAnimInstanceProxy>().Pose = Current;
}

FAnimInstanceProxy* ULobbyHeroAnimInstance::CreateAnimInstanceProxy()
{
	return new FLobbyHeroAnimInstanceProxy(this);
}

void ULobbyHeroAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FLobbyHeroAnimInstanceProxy*>(InProxy);
}

#undef LOCTEXT_NAMESPACE
