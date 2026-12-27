#pragma once

#include "CoreMinimal.h"
#include "BoneIndices.h"

struct FBoneContainer;
struct FCompactPose;

/**
 * Spreads the roll of the arms along them, as skin and sleeves follow it, on the twist bones the clips leave alone.
 * Without it a hand turned over wrings the wrist and an arm raised wrings the shoulder. Run on a finished pose, in
 * whatever way it was made (a body's animation blueprint, the lobby's clips).
 */
class FLimbTwist
{
public:
	/** Finds the bones again when they have changed (another body or level of detail), then turns them. Any thread. */
	void Apply(FCompactPose& Pose);

private:
	/** A twist bone and the share of its source's roll it takes; a negative share takes it back out. */
	struct FShare
	{
		FCompactPoseBoneIndex Bone = FCompactPoseBoneIndex(INDEX_NONE);
		float Share = 0.f;
	};

	struct FTwist
	{
		FCompactPoseBoneIndex Source = FCompactPoseBoneIndex(INDEX_NONE);
		/** The roll is measured in the parent's space (a hand against its forearm) or in the bone's own (an upper arm about itself). */
		bool bInParentSpace = false;
		FShare Shares[2];
	};

	void CacheBones(const FBoneContainer& Bones);

	TArray<FTwist, TInlineAllocator<4>> Twists;
	uint16 CachedBonesSerial = MAX_uint16;
};
