#include "Characters/LimbTwist.h"

#include "BoneContainer.h"
#include "BonePose.h"

namespace
{
	/** A hand's roll taken by the forearm's bones: the one at the wrist, then the one below the elbow. */
	constexpr float WristShare = 0.67f;
	constexpr float ForearmShare = 0.33f;
	/** An upper arm's roll taken back at the shoulder, then half way down: the sleeve's seam stays where it is. */
	constexpr float ShoulderShare = -0.75f;
	constexpr float UpperArmShare = -0.4f;

	/** The turn about a bone's length (X, on every bone of the clips) in a rotation, -PI to PI. */
	double GetRoll(const FQuat& Rotation)
	{
		return FMath::UnwindRadians(2.0 * FMath::Atan2(Rotation.X, Rotation.W));
	}
}

void FLimbTwist::Apply(FCompactPose& Pose)
{
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	if (Bones.GetSerialNumber() != CachedBonesSerial)
	{
		CacheBones(Bones);
	}
	for (const FTwist& Twist : Twists)
	{
		const FQuat Posed = Pose[Twist.Source].GetRotation();
		const FQuat AtRest = Pose.GetRefPose(Twist.Source).GetRotation();
		const double Roll = GetRoll(Twist.bInParentSpace ? Posed * AtRest.Inverse() : AtRest.Inverse() * Posed);
		for (const FShare& Share : Twist.Shares)
		{
			if (Share.Bone.IsValid())
			{
				Pose[Share.Bone].SetRotation(FQuat(FVector::XAxisVector, Roll * Share.Share) * Pose.GetRefPose(Share.Bone).GetRotation());
			}
		}
	}
}

void FLimbTwist::CacheBones(const FBoneContainer& Bones)
{
	CachedBonesSerial = Bones.GetSerialNumber();
	Twists.Reset();
	auto Find = [&Bones](const TCHAR* Name, const TCHAR* Side)
	{
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(FName(*FString::Printf(TEXT("%s_%s"), Name, Side)));
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
	{
		const FTwist Forearm{ Find(TEXT("hand"), Side), true, { { Find(TEXT("lowerarm_twist_01"), Side), WristShare }, { Find(TEXT("lowerarm_twist_02"), Side), ForearmShare } } };
		const FTwist UpperArm{ Find(TEXT("upperarm"), Side), false, { { Find(TEXT("upperarm_twist_01"), Side), ShoulderShare }, { Find(TEXT("upperarm_twist_02"), Side), UpperArmShare } } };
		for (const FTwist& Twist : { Forearm, UpperArm })
		{
			if (Twist.Source.IsValid() && (Twist.Shares[0].Bone.IsValid() || Twist.Shares[1].Bone.IsValid()))
			{
				Twists.Add(Twist);
			}
		}
	}
}
