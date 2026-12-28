#include "IronveilLobbyAnimations.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"

namespace IronveilLobbyAnimationsDetail
{
	using namespace IronveilPoseCraft;

	constexpr float LoopSeconds = 10.f;
	/** Whole ones, so that the loop closes; the sway goes over and back once. */
	constexpr float BreathsInLoop = 3.f;
	/** The look aside, a small one: when the head sets off and turns back, and how long each takes it. */
	constexpr float LookFrom = 3.6f;
	constexpr float LookSeconds = 1.1f;
	constexpr float LookBackFrom = 6.2f;
	constexpr float LookBackSeconds = 1.3f;

	/** The hips over the right foot, which carries him, and a little sunk. */
	const FVector Hips(-3.6, -1.0, -1.8);
	/** His eyes are on the player's: the lobby's camera stands low, thirteen degrees under them, and the lids do a little of it. */
	constexpr float EyesDown = 9.f;
	/** The left wrist, its hand on the belt with the fingers forward and down. */
	const FVector HandOnHip(17.3, -3.0, 100.5);
	const FHandShape Easy = { { { 0.f, { 14.f, 16.f, 8.f } }, { 0.f, { 16.f, 18.f, 8.f } }, { 0.f, { 18.f, 20.f, 9.f } }, { 0.f, { 20.f, 22.f, 10.f } } },
		10.f, -6.f, { 4.f, 4.f }, 0.f };

	/** The hand's bone turned for its fingers to point Along and its palm to look Palm. */
	FQuat HandAt(const FPose& Rest, bool bLeft, const FVector& Along, const FVector& Palm)
	{
		const FHandAxes Open(Rest, bLeft);
		const FQuat Held = FRotationMatrix::MakeFromXZ(Open.Along, Open.Palm).ToQuat();
		return FRotationMatrix::MakeFromXZ(Along, Palm).ToQuat() * Held.Inverse() * Rest.Transform(Sided(TEXT("hand"), bLeft)).GetRotation();
	}

	/**
	 * Lengths in cm, angles in degrees. The feet stay where they are for the whole loop; everything over them moves by slow
	 * waves that end as they began.
	 */
	FPose WaitingPose(const FReferenceSkeleton& Bones, float Seconds, FShortfall& Short)
	{
		const float Round = 2.f * UE_PI * Seconds / LoopSeconds;
		const float Breath = FMath::Sin(Round * BreathsInLoop);
		const float Sway = FMath::Sin(Round);
		const float Look = Ease((Seconds - LookFrom) / LookSeconds) - Ease((Seconds - LookBackFrom) / LookBackSeconds);

		const FPose Rest(Bones);
		FPose Pose(Bones);
		const FVector Swayed(-0.7f * Sway, 0.35f * FMath::Sin(Round + 1.f), -0.12f * Sway);
		Pose.Shift(TEXT("pelvis"), Hips + Swayed);
		// The hip of the leg that carries him stands higher, and that shoulder comes down to it: the line of a man at ease.
		Pose.Turn(TEXT("pelvis"), Twist(-6.f + 0.8f * Sway) * Roll(-5.f - 0.6f * Sway));
		for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
		{
			Pose.Turn(Bone, Twist(4.f - 0.27f * Sway + 0.6f * Look) * Roll(3.f + 0.3f * Sway) * Lift(-0.6f + 0.35f * Breath));
		}
		const float Shoulders = -1.6f + 0.9f * Breath;
		Pose.Turn(TEXT("clavicle_l"), Roll(Shoulders));
		Pose.Turn(TEXT("clavicle_r"), Roll(-Shoulders));
		Pose.Turn(TEXT("neck_01"), Twist(3.f * Look) * Roll(-1.5f) * Lift(-0.45f * EyesDown - 0.5f * Breath));
		Pose.Orient(TEXT("head"), Twist(1.f + 8.f * Look) * Roll(-2.f - Look) * Lift(-EyesDown) * Rest.Transform(TEXT("head")).GetRotation());

		for (const bool bLeft : { true, false })
		{
			// The free foot out to its side and ahead, its knee bent.
			const FVector Ball = bLeft ? FVector(17.0, 25.0, 0.0) : FVector(11.0, 8.0, 0.0);
			const FSole Sole(Rest, bLeft, bLeft ? 25.f : 14.f);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(Ball, bLeft), 0.f), Side(FVector(14.0, 120.0, 10.0), bLeft), Short);
			Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(0.f));
		}

		PlaceArm(Pose, true, HandOnHip + Swayed, FVector(60.0, -34.0, -6.0), Short);
		Pose.Orient(TEXT("hand_l"), HandAt(Rest, true, FVector(-0.30, 0.42, -0.85), FVector(-1.0, -0.05, -0.12)));
		ShapeHand(Pose, true, Easy);

		// The other arm hangs, its loose hand before the pistol on the thigh and clear of it.
		PlaceArm(Pose, false, Pose.Position(TEXT("upperarm_r")) + FVector(-12.f, 8.f + 0.4f * Breath, -53.3f), FVector(-32.0, -58.0, -20.0), Short);
		LoosenHand(Pose, false);
		Short.NoteGround(Pose);
		return Pose;
	}

	/** One hand of the emote: the wrist, which way the elbow goes from the shoulder, the way its fingers point and its palm looks, and how far it is closed. */
	struct FHandDoes
	{
		FVector Wrist;
		FVector Elbow;
		FVector Along;
		FVector Palm;
		float Closed;
	};

	/** What differs from waiting. A hand with nothing to do is where it waits. */
	struct FGesture
	{
		float Time;
		/** The chest to the right and lifted, the head down from where it looks and to the left, either shoulder up. */
		float ChestTurn = 0.f;
		float ChestUp = 0.f;
		float HeadDown = 0.f;
		float HeadLeft = 0.f;
		float LeftShoulder = 0.f;
		float RightShoulder = 0.f;
		TOptional<FHandDoes> Left;
		TOptional<FHandDoes> Right;
	};

	/** He pulls his left glove tight and closes that hand, tugs the strap on his chest down, and puts his fist to his heart with a nod. */
	TArray<FGesture> GearUp()
	{
		return {
			{ 0.f },
			// The left forearm across before the belly; the right hand takes its cuff from above and pulls it up the arm.
			{ 0.42f, -4.f, -3.f, 16.f, 6.f, 0.f, 0.f,
				FHandDoes{ FVector(6.f, 27.f, 110.f), FVector(40.f, -10.f, -40.f), FVector(-0.75f, 0.6f, 0.25f), FVector(0.1f, -0.3f, -1.f), 0.15f },
				FHandDoes{ FVector(-1.f, 34.f, 114.5f), FVector(-40.f, 6.f, -34.f), FVector(0.9f, -0.35f, -0.25f), FVector(-0.2f, -0.2f, -1.f), 0.45f } },
			{ 0.72f, -6.f, -3.f, 18.f, 6.f, 0.f, 0.f,
				FHandDoes{ FVector(3.f, 31.f, 111.f), FVector(40.f, -10.f, -40.f), FVector(-0.75f, 0.6f, 0.25f), FVector(0.1f, -0.3f, -1.f), 0.1f },
				FHandDoes{ FVector(6.f, 31.f, 112.5f), FVector(-40.f, 6.f, -30.f), FVector(0.9f, -0.35f, -0.25f), FVector(-0.2f, -0.2f, -1.f), 0.6f } },
			{ 1.f, -3.f, -2.f, 16.f, 5.f, 0.f, 0.f,
				FHandDoes{ FVector(9.f, 30.f, 112.f), FVector(44.f, -10.f, -40.f), FVector(-0.6f, 0.7f, 0.35f), FVector(-0.2f, -0.4f, -1.f), 0.9f },
				FHandDoes{ FVector(-8.f, 30.f, 116.f), FVector(-44.f, 0.f, -34.f), FVector(0.8f, 0.3f, 0.1f), FVector(0.3f, -0.8f, -0.5f), 0.3f } },
			// Up to the strap and down with it, the shoulders settling under it.
			{ 1.45f, 3.f, 1.f, 4.f, 2.f, 3.f, 2.f, {},
				FHandDoes{ FVector(-3.5f, 22.f, 131.f), FVector(-44.f, 8.f, -26.f), FVector(0.75f, -0.25f, 0.62f), FVector(-0.35f, -1.f, 0.f), 0.45f } },
			{ 1.75f, 6.f, -2.f, 6.f, 2.f, -4.f, -2.f, {},
				FHandDoes{ FVector(-5.f, 24.f, 120.f), FVector(-44.f, 4.f, -30.f), FVector(0.8f, -0.25f, 0.5f), FVector(-0.35f, -1.f, 0.f), 0.7f } },
			// The fist drawn back, and on his heart; the nod after it.
			{ 2.12f, -4.f, 2.f, -2.f, 0.f, 1.f, 2.f, {},
				FHandDoes{ FVector(-6.f, 34.f, 129.f), FVector(-46.f, 10.f, -22.f), FVector(1.f, -0.15f, 0.12f), FVector(-0.15f, -1.f, 0.f), 1.f } },
			{ 2.36f, 3.f, 2.f, 3.f, 0.f, 2.f, 3.f, {},
				FHandDoes{ FVector(1.5f, 19.5f, 129.f), FVector(-46.f, 8.f, -24.f), FVector(1.f, -0.12f, 0.12f), FVector(-0.12f, -1.f, 0.f), 1.f } },
			{ 2.62f, 3.f, 1.f, 9.f, 0.f, 1.f, 2.f, {},
				FHandDoes{ FVector(1.5f, 19.5f, 128.5f), FVector(-46.f, 8.f, -26.f), FVector(1.f, -0.12f, 0.12f), FVector(-0.12f, -1.f, 0.f), 1.f } },
			{ 2.92f, 2.f, 1.f, 0.f, 0.f, 0.f, 0.f, {},
				FHandDoes{ FVector(-1.f, 21.f, 126.f), FVector(-46.f, 6.f, -28.f), FVector(1.f, -0.12f, 0.05f), FVector(-0.12f, -1.f, 0.f), 0.9f } },
			{ 3.36667f },
		};
	}

	FPose GesturePose(const FReferenceSkeleton& Bones, const FGesture& Gesture, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose = WaitingPose(Bones, 0.f, Short);
		// The arms are placed anew from where the chest then is.
		const FVector Waits[] = { Pose.Position(TEXT("hand_l")), Pose.Position(TEXT("hand_r")) };
		const FQuat Head = Twist(-Gesture.HeadLeft) * Lift(-Gesture.HeadDown) * Pose.Transform(TEXT("head")).GetRotation();
		for (const TCHAR* Bone : { TEXT("spine_03"), TEXT("spine_05") })
		{
			Pose.Turn(Bone, Twist(0.5f * Gesture.ChestTurn) * Lift(0.5f * Gesture.ChestUp));
		}
		Pose.Turn(TEXT("neck_01"), Twist(-0.4f * Gesture.HeadLeft) * Lift(-0.4f * Gesture.HeadDown));
		Pose.Orient(TEXT("head"), Head);
		Pose.Turn(TEXT("clavicle_l"), Roll(Gesture.LeftShoulder));
		Pose.Turn(TEXT("clavicle_r"), Roll(-Gesture.RightShoulder));
		for (const bool bLeft : { true, false })
		{
			const TOptional<FHandDoes>& Does = bLeft ? Gesture.Left : Gesture.Right;
			const FName Hand = Sided(TEXT("hand"), bLeft);
			const FQuat Turned = Does ? HandAt(Rest, bLeft, Does->Along, Does->Palm) : Pose.Transform(Hand).GetRotation();
			PlaceArm(Pose, bLeft, Does ? Does->Wrist : Waits[bLeft ? 0 : 1], Does ? Does->Elbow : (bLeft ? FVector(60.0, -34.0, -6.0) : FVector(-32.0, -58.0, -20.0)), Short);
			Pose.Orient(Hand, Turned);
			if (Does)
			{
				Pose.CopyBelow(Hand, Rest);
				ShapeHand(Pose, bLeft, Easy);
				CloseHand(Pose, bLeft, Does->Closed);
			}
		}
		return Pose;
	}
}

bool IronveilLobbyAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilLobbyAnimationsDetail;

	if (!Skeleton)
	{
		return false;
	}
	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	FShortfall Short;
	TArray<FKeyPose> Keys;
	// Every frame posed: between fewer keys the feet would creep by a hair, and here the camera stands before them.
	const int32 Frames = FMath::RoundToInt(LoopSeconds * FramesPerSecond);
	Keys.Reserve(Frames + 1);
	for (int32 Frame = 0; Frame <= Frames; ++Frame)
	{
		const float Seconds = static_cast<float>(Frame) / FramesPerSecond;
		Keys.Add({ Seconds, WaitingPose(Bones, Seconds, Short).GetLocal() });
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Lobby|waiting|%s"), *Short.ToString());

	FShortfall ShortInGesture;
	TArray<FKeyPose> Gestures;
	for (const FGesture& Gesture : GearUp())
	{
		Gestures.Add({ Gesture.Time, GesturePose(Bones, Gesture, ShortInGesture).GetLocal() });
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Lobby|gear up|%s"), *ShortInGesture.ToString());
	return WriteClip(TEXT("A_Lobby_Idle"), Skeleton, Keys) != nullptr
		&& WriteClip(TEXT("A_Lobby_GearUp"), Skeleton, SampleByLimbs(Bones, Gestures, FramesPerSecond)) != nullptr;
}
