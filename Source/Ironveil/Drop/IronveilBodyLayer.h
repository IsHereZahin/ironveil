#pragma once

#include "BoneIndices.h"
#include "CoreMinimal.h"

struct FBoneContainer;
struct FCompactPose;

/**
 * What is added to the clips of a body between the airfield and the ground, at one moment: worked out on the game thread
 * (IronveilBoardingSteps, FIronveilSeated, FIronveilFalling, FIronveilTouchdown), put on the pose wherever that is made.
 * Places are in the body's space: X to its left, Y ahead, Z up (cm). A turn is three angles (degrees): to the right seen
 * from above, forward, the left side up.
 */
struct FIronveilBodyTouch
{
	/** A hand taken off what the clip has it do. */
	struct FHand
	{
		/** So far it keeps to where the clip has it, 0 to 1, when the trunk moves: on the thigh or round the seat's frame. Else it goes along with the chest. */
		float Stays = 0.f;
		/** How far it has gone from there to a place of its own, 0 to 1. */
		float Share = 0.f;
		/** That place, and all the ways below, are those of the body at rest, and go along with the chest. */
		bool bOnChest = false;
		FVector Wrist = FVector::ZeroVector;
		/** How far round it goes on its way. */
		FVector Arc = FVector::ZeroVector;
		/** The ways the elbow goes from the shoulder, and the fingers and the thumb point. */
		FVector Elbow = FVector::ZeroVector;
		FVector Fingers = FVector::ZeroVector;
		FVector Thumb = FVector::ZeroVector;
		/** The shoulder comes up with it (degrees), and the fingers close farther than in the clip: 1 is a fist. */
		float Shoulder = 0.f;
		float Grip = 0.f;
	};

	/** An arm or a leg with nothing under it. All of it goes by the trunk, as if that stood upright, however it lies in the air. */
	struct FLimb
	{
		/** It is as the clip has it. */
		bool bOff = true;
		/** By this share the hand or the ankle goes here instead of where the clip has it, the elbow or the knee toward Joint: from the shoulder or the hip, X out to its own side. */
		float Share = 0.f;
		FVector End = FVector::ZeroVector;
		FVector Joint = FVector::ZeroVector;
		/** And from there so much farther. */
		FVector Shift = FVector::ZeroVector;
		/** Then the whole of it, all below the elbow or the knee, and the hand or the foot are turned. */
		FVector Upper = FVector::ZeroVector;
		FVector Lower = FVector::ZeroVector;
		FVector Tip = FVector::ZeroVector;
	};

	/** A foot put somewhere else than the clip has it. */
	struct FFoot
	{
		float Share = 0.f;
		/** Where the ball of the foot is, Z over the ground; and the heel over it (degrees). */
		FVector Ball = FVector::ZeroVector;
		float Heel = 0.f;
	};

	/** Nothing is added. */
	bool bOff = true;
	/** Nothing is under the feet: the legs hang. Else they stand, whatever the hips do. */
	bool bInAir = false;
	/** They stand on the transport's floor, not on the level. */
	bool bAboard = false;

	/** Where the body is along the standing transport (IronveilBoardingSteps::GetAlong), and in its own space the ways to that nose and up. */
	double Along = 0.0;
	FVector Nose = FVector(0.0, 1.0, 0.0);
	FVector Up = FVector::UpVector;
	/** The feet go this share as far ahead and back as in the clip. */
	float Stride = 1.f;

	/** The hips are this much higher and farther ahead, but no higher than HipsMost over the ground, and turned over the legs. */
	float HipsUp = 0.f;
	float HipsAhead = 0.f;
	float HipsMost = 10000.f;
	FVector Hips = FVector::ZeroVector;
	/** The chest's turn over the hips, more than the clip's; and the head's, which else keeps looking where the clip has it look. */
	FVector Chest = FVector::ZeroVector;
	FVector Head = FVector::ZeroVector;
	/** Both shoulders come up, more than in the clip (degrees). */
	float Shoulders = 0.f;
	/** By this share the face turns this way instead of the clip's, seen from the body's own. */
	float Looks = 0.f;
	FVector LooksAt = FVector::ZeroVector;

	FHand LeftHand;
	FHand RightHand;

	/** The way up from the ground, for the feet and the hands put on it: a slope. */
	FVector Ground = FVector::UpVector;
	FFoot LeftFoot;
	FFoot RightFoot;

	FLimb LeftArm;
	FLimb RightArm;
	FLimb LeftLeg;
	FLimb RightLeg;

	/** How far the ground is over or under the body's feet, there (cm). */
	double GetRise(const FVector& Place) const { return -(Ground.X * Place.X + Ground.Y * Place.Y) / Ground.Z; }
};

/**
 * Puts a touch on a finished pose: each foot where the clip has it, but on the floor's real shape, or where it is put; the
 * hips, the back and the head; a hand to where it is taken; arms and legs in the air as they are blown about.
 */
class FIronveilBodyLayer
{
public:
	/** Finds the bones again when they have changed (another body or level of detail). Any thread. */
	void Apply(FCompactPose& Pose, const FIronveilBodyTouch& Touch);

private:
	/** A leg or an arm. The numbers are places in Bones. */
	struct FLimb
	{
		int32 Upper = INDEX_NONE;
		int32 Lower = INDEX_NONE;
		int32 End = INDEX_NONE;
		/** The ball of the foot, or the collarbone. */
		int32 Other = INDEX_NONE;
	};

	/** The joints of the fingers, and what they turn about to close, in their own space. */
	struct FFinger
	{
		FCompactPoseBoneIndex Bone = FCompactPoseBoneIndex(INDEX_NONE);
		FVector Hinge = FVector::ZeroVector;
		float Bends = 0.f;
	};

	struct FHandAtRest
	{
		/** The way its fingers and thumb point, in its own space. */
		FQuat Open = FQuat::Identity;
		TArray<FFinger, TInlineAllocator<14>> Fingers;
	};

	/** Where a foot is to stand, and the way from the hip to the knee in the clip. */
	struct FFooting
	{
		FVector Ankle;
		FQuat Foot;
		FVector Knee;
	};

	void CacheBones(const FCompactPose& Pose);
	void CacheHand(const FCompactPose& Pose, bool bLeft);

	FFooting GetFooting(const FLimb& Leg, const FIronveilBodyTouch& Touch, const FIronveilBodyTouch::FFoot& Foot) const;
	/** The same as the clip has it, on the transport's floor. */
	FFooting GetFootingAboard(const FLimb& Leg, const FIronveilBodyTouch& Touch) const;
	void Stand(const FLimb& Leg, const FFooting& Footing);
	void Hang(const FLimb& Limb, const FIronveilBodyTouch::FLimb& Hangs, const FQuat& Trunk, bool bLeft);
	void MoveTrunk(const FIronveilBodyTouch& Touch);
	/** Back to where it was before the trunk moved, the elbow on the same side. */
	void KeepHand(const FLimb& Arm, const FTransform& Was, const FVector& Elbow, float Share);
	void TakeHand(FCompactPose& Pose, bool bLeft, const FIronveilBodyTouch::FHand& Hand);

	/** Puts a bone somewhere, with all that hangs on it. */
	void Place(int32 Index, const FTransform& Transform);
	void Turn(int32 Index, const FQuat& Rotation);
	/** The way from the shoulder or the hip to what it is to reach, no longer than the limb. */
	FVector GetWithinReach(const FLimb& Limb, const FVector& Way) const;
	/** The end keeps its angle to the limb. */
	void Reach(const FLimb& Limb, const FVector& Target, const FVector& Joint);

	/** The bones it moves and all that these hang on, parents first; none if some are missing. */
	TArray<FCompactPoseBoneIndex, TInlineAllocator<32>> Bones;
	TArray<int32, TInlineAllocator<32>> Parents;
	/** Where they are now, in the body's space. */
	TArray<FTransform, TInlineAllocator<32>> Placed;

	int32 Pelvis = INDEX_NONE;
	int32 Back[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
	int32 Neck = INDEX_NONE;
	int32 Head = INDEX_NONE;
	/** Where the hips, the chest and the head are on the body at rest. */
	FTransform HipsAtRest;
	FTransform ChestAtRest;
	FTransform HeadAtRest;
	/** The soles, the right one first: how high the ball of the foot stands, and the foot's turn. */
	double BallHeight[2] = { 0.0, 0.0 };
	FQuat FootAtRest[2] = { FQuat::Identity, FQuat::Identity };
	/** The right one, then the left one. */
	FLimb Legs[2];
	FLimb Arms[2];
	FHandAtRest Hands[2];
	uint16 CachedBonesSerial = MAX_uint16;
};
