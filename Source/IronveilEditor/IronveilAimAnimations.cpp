#include "IronveilAimAnimations.h"

#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace IronveilAimAnimationsDetail
{
	using namespace IronveilPoseCraft;

	constexpr float AimBreathSeconds = 3.4f;

	/** The right eye in the rest pose. */
	const FVector EyeAtRest(-3.3, 8.34, 161.7);

	/** How hand_r is turned for the weapon to point straight ahead. */
	constexpr float HandToWeapon = -90.f;

	/** A foot flat on the ground: its ball to its own side of the middle and ahead, its toes out, and which way the knee goes from the hip. */
	struct FStand
	{
		FVector Ball;
		float ToesOut;
		FVector Knee;
	};

	/** Lengths in cm, angles in degrees; places along the weapon are from its grip to the left, ahead and up. */
	struct FAim
	{
		FVector Hips;
		/** To the right, so that the left side goes ahead; and the whole lean of the trunk. */
		float HipsTurn;
		float ChestTurn;
		float Trunk;
		/** From where the chest takes the neck; the head's from looking straight ahead. */
		FQuat Neck;
		FQuat Head;
		FQuat LeftShoulder;
		FQuat RightShoulder;
		FStand Left;
		FStand Right;
		/** The right eye from the grip, along the weapon. */
		FVector Eye;
		/** Which way the elbows go from the shoulders. */
		FVector LeftElbow;
		FVector RightElbow;
		/** The left wrist from the grip along the weapon, and how the hand is turned there, from fingers ahead and palm up. */
		FVector LeftWrist;
		FQuat LeftTurn;
		FHandShape LeftHand;
		FHandShape RightHand;
	};

	/**
	 * Stock in the shoulder, which comes up to meet it; the neck comes forward and the head leans over to the sights, so
	 * that the butt is out on the shoulder and not at the jaw. The left hand goes across under the guard: the four fingers side
	 * by side round its right side, their ends on it, and the thumb along its left. The same hand serves every long weapon, all
	 * their guards being boxes of the same width: only its place under each differs (FWeaponPresentation::LeftHandShift).
	 */
	FAim AimLong()
	{
		FAim Aim;
		Aim.Hips = FVector(-1.f, -1.f, -3.5f);
		Aim.HipsTurn = 30.f;
		Aim.ChestTurn = 51.f;
		Aim.Trunk = 12.f;
		Aim.Neck = Roll(28.f) * Lift(-30.f) * Twist(-17.f);
		Aim.Head = Twist(6.f) * Roll(16.f) * Lift(-1.f);
		Aim.LeftShoulder = FQuat::Identity;
		Aim.RightShoulder = Twist(-18.f) * Roll(-34.f);
		Aim.Left = { FVector(15.f, 18.f, 0.f), 8.f, FVector(9.f, 120.f, 10.f) };
		Aim.Right = { FVector(15.f, -16.f, 0.f), 30.f, FVector(26.f, 110.f, 10.f) };
		Aim.Eye = FVector(0.6f, -12.5f, 16.2f);
		Aim.LeftElbow = FVector(36.f, 8.f, -30.f);
		Aim.RightElbow = FVector(-34.f, -14.f, -32.f);
		Aim.LeftWrist = FVector(6.55f, 26.2f, 2.75f);
		Aim.LeftTurn = Twist(64.5f) * Lift(4.f) * Roll(16.f);
		Aim.LeftHand = { { { -10.5f, { 8.f, 39.f, 16.f } }, { -7.f, { 12.f, 40.f, 18.f } }, { -3.f, { 16.f, 32.f, 16.f } }, { 3.f, { 17.f, 28.f, 17.f } } },
			-1.5f, -38.5f, { -27.5f, -12.5f }, 0.f };
		// The index along the trigger, the others round the grip.
		Aim.RightHand = { { { 0.f, { 0.f, 14.f, 12.f } }, { 0.f, { 55.f, 38.f, 19.f } }, { 0.f, { 52.f, 26.f, 20.f } }, { 0.f, { 36.f, 16.f, 17.f } } },
			-12.f, 4.f, { 37.f, 33.f }, 10.f };
		return Aim;
	}

	/** Both arms out toward it, the chest nearly square, the left hand closed round the right one's fingers. */
	FAim AimShort()
	{
		FAim Aim;
		Aim.Hips = FVector(0.f, -1.f, -3.5f);
		Aim.HipsTurn = 16.f;
		Aim.ChestTurn = 12.f;
		Aim.Trunk = 11.f;
		Aim.Neck = Roll(2.f) * Lift(-8.f) * Twist(-3.f);
		Aim.Head = Twist(2.f) * Roll(2.f) * Lift(-1.f);
		Aim.LeftShoulder = Twist(10.f) * Roll(3.f);
		Aim.RightShoulder = Twist(10.f) * Roll(-3.f);
		Aim.Left = { FVector(13.5f, 16.f, 0.f), 10.f, FVector(9.f, 120.f, 10.f) };
		Aim.Right = { FVector(13.5f, -14.f, 0.f), 26.f, FVector(20.f, 115.f, 10.f) };
		Aim.Eye = FVector(0.f, -41.f, 12.6f);
		Aim.LeftElbow = FVector(40.f, 0.f, -30.f);
		Aim.RightElbow = FVector(-22.f, -6.f, -40.f);
		Aim.LeftWrist = FVector(5.03f, -1.85f, 1.68f);
		Aim.LeftTurn = Twist(21.1f) * Lift(-25.5f) * Roll(73.6f);
		Aim.LeftHand = { { { 6.f, { 34.f, 44.f, 37.f } }, { 2.f, { 61.f, 47.f, 27.f } }, { -1.f, { 51.f, 49.f, 31.f } }, { -5.f, { 44.f, 73.f, 43.f } } },
			17.f, -45.f, { -3.f, 27.f }, 8.f };
		Aim.RightHand = { { { 0.f, { 14.f, 34.f, 16.f } }, { -1.f, { 48.f, 37.f, 22.f } }, { 0.f, { 39.f, 31.f, 24.f } }, { 0.f, { 20.f, 17.f, 20.f } } },
			8.f, -4.f, { 45.f, -6.f }, 10.f };
		return Aim;
	}

	/**
	 * The same over bent knees: the whole trunk goes forward from the hips, which sit back under it, so that a low body is not
	 * an upright one on short legs. The neck comes up again and the head stays as it is, and with the eye the weapon.
	 */
	FAim Crouched(FAim Aim)
	{
		constexpr float Further = 32.f;
		constexpr float NeckTakesBack = 18.f;
		Aim.Trunk += Further;
		Aim.Neck = Lift(NeckTakesBack) * Aim.Neck;
		return Aim;
	}

	/** Breath: from -1 (out) to 1 (in). Pitch: up. The weapon hangs from the eye, whatever the body under it does. */
	FPose AimPose(const FReferenceSkeleton& Bones, const FAim& Aim, float Pitch, float Breath, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.Shift(TEXT("pelvis"), Aim.Hips);
		Pose.Turn(TEXT("pelvis"), Twist(Aim.HipsTurn) * Lift(-Aim.Trunk * (1.f - BackShare)));
		BendBack(Pose, Aim.Trunk - 0.6f * Breath, Aim.ChestTurn, Aim.HipsTurn, 0.f);
		Pose.Turn(TEXT("neck_01"), Aim.Neck);
		Pose.Orient(TEXT("head"), Aim.Head * Rest.Transform(TEXT("head")).GetRotation());
		Pose.Turn(TEXT("clavicle_l"), Roll(0.7f * Breath) * Aim.LeftShoulder);
		Pose.Turn(TEXT("clavicle_r"), Roll(-0.7f * Breath) * Aim.RightShoulder);
		for (const bool bLeft : { true, false })
		{
			const FStand& Stand = bLeft ? Aim.Left : Aim.Right;
			const FSole Sole(Rest, bLeft, Stand.ToesOut);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(Stand.Ball, bLeft), 0.f), Side(Stand.Knee, bLeft), Short);
			Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(0.f));
		}

		// Up and down: about half in the back, a little more of it bending down, and the rest in the neck and the head.
		const float InBack = Pitch * (Pitch > 0.f ? 0.45f : 0.55f);
		Pose.Turn(TEXT("spine_01"), Lift(InBack * 0.28f));
		Pose.Turn(TEXT("spine_03"), Lift(InBack * 0.34f));
		Pose.Turn(TEXT("spine_05"), Lift(InBack * 0.38f));
		Pose.Turn(TEXT("neck_01"), Lift((Pitch - InBack) * 0.55f));
		Pose.Turn(TEXT("head"), Lift((Pitch - InBack) * 0.45f));

		const FQuat Sights = Lift(Pitch);
		// The elbows go round with the weapon, or an arm would turn over on the way. Upward the ribs hold them back.
		const FQuat Elbows = Lift(Pitch * (Pitch > 0.f ? 0.4f : 0.85f));
		const FTransform& Head = Pose.Transform(TEXT("head"));
		const FTransform& RestHead = Rest.Transform(TEXT("head"));
		const FVector Eye = Head.GetLocation() + Head.GetRotation() * RestHead.GetRotation().Inverse() * (EyeAtRest - RestHead.GetLocation());
		const FVector Grip = Eye - Sights * Aim.Eye;

		const FQuat RightHand = Sights * Twist(HandToWeapon);
		ShapeHand(Pose, false, Aim.RightHand);
		PlaceArm(Pose, false, Grip - RightHand * SocketInHand, Elbows * Aim.RightElbow, Short);
		Pose.Orient(TEXT("hand_r"), RightHand);

		ShapeHand(Pose, true, Aim.LeftHand);
		PlaceArm(Pose, true, Grip + Sights * Aim.LeftWrist, Elbows * Aim.LeftElbow, Short);
		Pose.Orient(TEXT("hand_l"), HandFromPalmUp(Rest, true, Sights * Aim.LeftTurn));
		return Pose;
	}

	/** One breath with the weapon held up as Aim has it. */
	UAnimSequence* WriteBreathing(const FString& Name, USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FAim& Aim)
	{
		FShortfall Short;
		TArray<FKeyPose> Breathing;
		constexpr int32 Steps = 16;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Share = static_cast<float>(Step) / Steps;
			Breathing.Add({ Share * AimBreathSeconds, AimPose(Bones, Aim, 0.f, FMath::Sin(2.f * UE_PI * Share), Short).GetLocal() });
		}
		const FPose Level = AimPose(Bones, Aim, 0.f, 0.f, Short);
		UE_LOG(LogIronveilContent, Display, TEXT("Aim|%s|head at %s, right hand at %s, left at %s|%s"), *Name, *Level.Position(TEXT("head")).ToCompactString(),
			*Level.Position(TEXT("hand_r")).ToCompactString(), *Level.Position(TEXT("hand_l")).ToCompactString(), *Short.ToString());
		return WriteClip(Name, Skeleton, Breathing, FramesPerSecond, EBetweenKeys::Through);
	}

	UBlendSpace* MakeLook(const FString& Name, USkeleton* Skeleton, const TArray<TPair<float, UAnimSequence*>>& Looks)
	{
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(TEXT("/Game/Characters/Animations") / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UAimOffsetBlendSpace* const Blend = NewObject<UAimOffsetBlendSpace>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		Blend->SetSkeleton(Skeleton);
		// The axis settings are protected; the editor's details panel edits them through reflection too.
		FStructProperty* const AxesProperty = FindFProperty<FStructProperty>(UBlendSpace::StaticClass(), TEXT("BlendParameters"));
		FBlendParameter* const Axes = AxesProperty ? AxesProperty->ContainerPtrToValuePtr<FBlendParameter>(Blend) : nullptr;
		if (!Axes)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("UBlendSpace has no BlendParameters property."));
			return nullptr;
		}
		// Every sample stands on one line up the pitch axis: the body turns as a whole to look aside.
		Axes[0].DisplayName = TEXT("Yaw");
		Axes[0].Min = -1.f;
		Axes[0].Max = 1.f;
		Axes[0].GridNum = 2;
		Axes[1].DisplayName = TEXT("Pitch");
		Axes[1].Min = -1.f;
		Axes[1].Max = 1.f;
		Axes[1].GridNum = 12;
		bool bOk = true;
		for (const TPair<float, UAnimSequence*>& Look : Looks)
		{
			bOk &= Look.Value && Blend->AddSample(Look.Value, FVector(0.f, Look.Key, 0.f)) != INDEX_NONE;
		}
		Blend->ResampleData();
		if (!bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: could not add every pitch."), *Name);
		}
		return bOk && IronveilEditorAssets::SaveAsset(Blend) ? Blend : nullptr;
	}
}

IronveilAimAnimations::FClips IronveilAimAnimations::Build(USkeleton* Skeleton, const FString& StyleName, bool bLong)
{
	using namespace IronveilAimAnimationsDetail;

	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	const FAim Aim = bLong ? AimLong() : AimShort();
	const FString Name = FString::Printf(TEXT("A_%s_Aim"), *StyleName);
	FClips Clips;
	Clips.Aim = WriteBreathing(Name, Skeleton, Bones, Aim);
	Clips.CrouchedAim = WriteBreathing(Name + TEXT("_Crouched"), Skeleton, Bones, Crouched(Aim));
	if (!Clips.Aim || !Clips.CrouchedAim)
	{
		return Clips;
	}

	TArray<TPair<float, UAnimSequence*>> Looks;
	// Closer together where most aiming is: between two of them the eye is a few millimetres off the sights.
	for (const int32 Pitch : { -90, -60, -30, -15, 0, 15, 30, 60, 90 })
	{
		FShortfall Here;
		const TArray<FTransform> Pose = AimPose(Bones, Aim, static_cast<float>(Pitch), 0.f, Here).GetLocal();
		UE_LOG(LogIronveilContent, Display, TEXT("Aim|%s looking %d up|%s"), *StyleName, Pitch, *Here.ToString());
		const FString LookName = Name + (Pitch < 0 ? TEXT("_Down") : (Pitch > 0 ? TEXT("_Up") : TEXT("_Level"))) + (Pitch == 0 ? FString() : FString::FromInt(FMath::Abs(Pitch)));
		// Two frames alike: a clip has at least a first and a last one.
		UAnimSequence* const Clip = WriteClip(LookName, Skeleton, { { 0.f, Pose }, { 1.f / FramesPerSecond, Pose } });
		Looks.Emplace(Pitch / 90.f, Clip && MakeAdditive(*Clip, *Clips.Aim) ? Clip : nullptr);
	}
	Clips.Look = MakeLook(FString::Printf(TEXT("AO_%s_Look"), *StyleName), Skeleton, Looks);
	return Clips;
}
