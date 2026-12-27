#pragma once

#include "Animation/Skeleton.h"
#include "CoreMinimal.h"

class UAnimMontage;
class UAnimSequence;

/**
 * What the clips made in code are made with (IronveilRunAnimations, IronveilStanceAnimations, IronveilDropAnimations,
 * IronveilProceduralAnimations): a whole-skeleton pose whose bones are turned and whose limbs reach in component space, how
 * a leg strides and the arms carry a weapon, and the clip and montage such poses are written into.
 * Everything lands in /Game/Characters/Animations.
 */
namespace IronveilPoseCraft
{
	inline const FString MannequinAnims = TEXT("/Game/Characters/Mannequins/Anims");
	inline constexpr int32 FramesPerSecond = 30;

	/**
	 * A whole-skeleton pose: every bone's transform relative to its parent (what a clip stores) and in component space
	 * (where poses are easy to reason about: X to the body's left, Y forward, Z up on the mannequin's rest pose).
	 */
	class FPose
	{
	public:
		explicit FPose(const FReferenceSkeleton& InBones);

		/** The pose a clip holds at Time. */
		void TakeFrom(const UAnimSequence& Clip, double Time);

		/** The pose a key holds. */
		void TakeFrom(const TArray<FTransform>& InLocal);

		int32 Find(FName Bone) const;

		FVector Position(FName Bone) const { return Component[Find(Bone)].GetLocation(); }

		/** Turns Bone, and so everything it carries, by Rotation about the bone's own position, in component space. */
		void Turn(FName Bone, const FQuat& Rotation);

		/** Sets Bone's facing in component space, carrying what hangs from it. */
		void Orient(FName Bone, const FQuat& Rotation);

		/** Takes the parent-relative pose of everything under Bone (not Bone itself) from Other: a hand's grip. */
		void CopyBelow(FName Bone, const FPose& Other);

		const FTransform& Transform(FName Bone) const { return Component[Find(Bone)]; }

		/** Moves Bone, and everything it carries, by Offset in component space. */
		void Shift(FName Bone, const FVector& Offset);

		/**
		 * Two-bone IK: the limb Upper-Lower-End reaches for Target with its middle joint toward JointTarget; the end
		 * bone keeps its angle to the limb (a wrist stays a wrist).
		 */
		void Reach(FName Upper, FName Lower, FName End, const FVector& Target, const FVector& JointTarget);

		const TArray<FTransform>& GetLocal() const { return Local; }

	private:
		void SetComponent(int32 Index, const FTransform& Transform);

		void UpdateComponent();

		const FReferenceSkeleton* Bones;
		TArray<FTransform> Local;
		TArray<FTransform> Component;
	};

	struct FKeyPose
	{
		float Time = 0.f;
		TArray<FTransform> Local;
	};

	/** Eases in and out, so a move between key poses starts and stops softly. */
	float Ease(float Alpha);

	/** How fast a value goes through the key between two slopes: no faster than keeps it between its keys, and not at all where it turns back or is held. */
	double SlopeThrough(double Before, double After);

	/** How a clip goes from key pose to key pose. */
	enum class EBetweenKeys : uint8
	{
		/** Coming to rest at each. */
		Rest,
		/** On through them without slowing, unless the pose is held or the move turns back there. */
		Through,
	};

	/** Samples the key poses at Rate frames a second into a new clip. */
	UAnimSequence* WriteClip(const FString& Name, USkeleton* Skeleton, const TArray<FKeyPose>& Keys, int32 Rate = FramesPerSecond, EBetweenKeys Between = EBetweenKeys::Rest);

	struct FMontageSection
	{
		FName Name;
		float Start = 0.f;
		/** The section played after this one; itself for a loop, none to end the montage. */
		FName Next;
	};

	/** Slot: which of the body graph's slots plays it. */
	UAnimMontage* MakeSectionedMontage(const FString& Name, UAnimSequence* Clip, USkeleton* Skeleton, const TArray<FMontageSection>& Sections, FName Slot = TEXT("DefaultSlot"), float BlendIn = 0.12f, float BlendOut = 0.2f);

	UAnimSequence* LoadClip(const FString& PackageName);

	/** Mirrors a component-space offset across the body's middle (X runs to the body's left). */
	FVector Side(const FVector& Offset, bool bLeft);

	/** Turns forward (+Y) up by Degrees, about the body's side-to-side axis. */
	FQuat Lift(float Degrees);

	/** Rolls the body's left side (+X) up by Degrees, about the forward axis. */
	FQuat Roll(float Degrees);

	/** Turns the body's left side forward by Degrees (to the right, seen from above). */
	FQuat Twist(float Degrees);

	/** The bone of that side: thigh, true is thigh_l. */
	FName Sided(const TCHAR* Bone, bool bLeft);

	/** 1 at 0, -1 half a cycle on. */
	float Wave(float Phase);

	/** Where poses failed, for the log: a limb that could not reach is drawn straight and off its mark, a joint too low is in the ground. */
	struct FShortfall
	{
		float Leg = 0.f;
		float Arm = 0.f;
		/** The lowest the middle of a knee, an ankle or an elbow has been, and the ball of a foot. */
		float LowestJoint = 1000.f;
		float LowestToe = 1000.f;

		void NoteGround(const FPose& Pose);
		FString ToString() const;
	};

	/** A foot turned out by ToesOut from the way it points, with its heel over its toes, and where the ankle then is for the ball to be somewhere. */
	class FSole
	{
	public:
		/** Pointing: to the right of ahead (degrees). */
		FSole(const FPose& Rest, bool bLeft, float ToesOut, float Pointing = 0.f);

		FQuat Rotation(float Heel) const;

		/** Ball: where the ball of the foot is over the ground, Z from where it stands. */
		FVector AnkleOver(const FVector& Ball, float Heel) const;

	private:
		FQuat RestFoot;
		FVector FromAnkle;
		float BallHeight;
		FQuat Straight;
	};

	/** The knee goes toward Knee, from the hip. */
	void ReachLeg(FPose& Pose, bool bLeft, const FVector& Ankle, const FVector& Knee, FShortfall& Short);

	/** Elbow: which way it goes, from the shoulder. */
	void PlaceArm(FPose& Pose, bool bLeft, const FVector& Hand, const FVector& Elbow, FShortfall& Short);

	/** Swings a knee or an elbow that has come under the ground out to its own side, about the line from the hip to the ankle, until it rests on it; and lifts a foot whose toes are under it. */
	void RestJoints(FPose& Pose);

	/** Turns the hand palm down on something level, its fingers ahead and FingersOut degrees to its own side. */
	void LayPalm(FPose& Pose, const FPose& Rest, bool bLeft, float FingersOut);

	/** Bends every finger into the palm (or out flat, below 0), the thumb over them: 1 is a fist. */
	void CloseHand(FPose& Pose, bool bLeft, float Share);

	/** How the feet go through one cycle, along a line through the body. Lengths in cm, angles in degrees. */
	struct FStride
	{
		/** The ground covered in a cycle, and the share of it each foot stands. */
		float Pace = 0.f;
		float Contact = 0.25f;
		/** Where the ball of the foot comes down, ahead of the middle the way the body goes. */
		float Front = 0.f;
		/** How far the ankle is picked up on its way. */
		float Kick = 0.f;
		/** Off the line, less than the hips are wide: runners' feet come down almost on one line. */
		float Track = 6.5f;
		float ToesOut = 5.f;
		float KneeOut = 4.f;
		/** The heel over the toes as the foot comes down, and as the toes leave the ground. */
		float LandingHeel = 4.f;
		float LeavingHeel = 50.f;
		/** The line, and where the toes and knees point: to the right of ahead. */
		float Line = 0.f;
		float Pointing = 0.f;
		/** Going the other way along it. */
		bool bBackward = false;
	};

	/** The leg at Phase of its own cycle: 0 as its foot comes down. A foot on the ground goes back exactly as fast as the body goes on. */
	void StrideLeg(FPose& Pose, const FPose& Rest, const FStride& Stride, bool bLeft, float Phase, FShortfall& Short);

	/** Elbows bent square, each arm against the leg of its own side: 0 is the left foot coming down. */
	void PumpArms(FPose& Pose, float Phase, float Pump, FShortfall& Short);

	/** Where a weapon is carried: its muzzle from straight ahead to the left and up, and the right hand from between the shoulders. */
	struct FCarried
	{
		float ToLeft = 0.f;
		float Up = 0.f;
		FVector Grip = FVector::ZeroVector;
	};

	/** Both hands on it, as Hold holds it. */
	void CarryWeapon(FPose& Pose, const FPose& Hold, bool bLong, const FCarried& Carried, FShortfall& Short);

	/** The trunk's lean is mostly the back's. */
	inline constexpr float BackShare = 0.7f;

	/** Bends the back over the hips, which already took their own part of Trunk and all of HipsTurn. */
	void BendBack(FPose& Pose, float Trunk, float ChestTurn, float HipsTurn, float ChestRoll);

	/**
	 * Rate poses a second through the keys without slowing, by where the hands, feet, elbows and knees are rather than by
	 * how the joints turn: a hand or a foot that stays in one place from key to key stays there between them too.
	 */
	TArray<FKeyPose> SampleByLimbs(const FReferenceSkeleton& Bones, const TArray<FKeyPose>& Keys, int32 Rate);
}
