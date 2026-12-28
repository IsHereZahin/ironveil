#include "IronveilFireAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"
#include "Weapons/WeaponDefinition.h"

namespace IronveilFireAnimationsDetail
{
	using namespace IronveilPoseCraft;

	/** A shot is over in a tenth of a second: twice the other clips' frames. */
	constexpr int32 KickFramesPerSecond = 60;
	/** Hardly any: the clip starts at rest, and a longer one would swallow the blow. */
	constexpr float KickBlendIn = 0.02f;

	/** Lengths in cm, angles in degrees: how far a shot throws the weapon and the body behind it, where each is farthest. */
	struct FKick
	{
		const UWeaponDefinition* Definition;
		/** The weapon straight back and up; its muzzle over the line of the sights. */
		float Back = 0.f;
		float Up = 0.f;
		float Rise = 0.f;
		/** The right shoulder and the chest turned back by the stock, and the chest lifted. */
		float ShoulderBack = 0.f;
		float ChestBack = 0.f;
		float ChestUp = 0.f;
		/** How long the weapon takes to be thrown back; the body behind it takes twice that. */
		float Peak = 0.f;
		/** Until all is at rest, if the gun cannot fire again sooner. */
		float Seconds = 0.f;
	};

	TArray<FKick> Kicks()
	{
		return {
			{ GetDefault<UWeaponDef_AssaultRifle>(), 2.f, 0.2f, 1.f, 4.f, 1.2f, 0.8f, 0.017f, 0.12f },
			{ GetDefault<UWeaponDef_SMG>(), 1.3f, 0.1f, 0.7f, 2.5f, 0.8f, 0.5f, 0.017f, 0.12f },
			{ GetDefault<UWeaponDef_DMR>(), 3.2f, 0.4f, 2.2f, 6.f, 2.2f, 1.6f, 0.025f, 0.25f },
			{ GetDefault<UWeaponDef_Sniper>(), 5.f, 0.8f, 4.f, 8.f, 4.5f, 3.2f, 0.033f, 0.5f },
			{ GetDefault<UWeaponDef_Shotgun>(), 4.5f, 0.8f, 4.5f, 8.f, 4.f, 3.f, 0.033f, 0.42f },
			// No stock: it goes up over the hands more than back.
			{ GetDefault<UWeaponDef_Pistol>(), 1.6f, 1.f, 5.5f, 2.f, 0.5f, 0.8f, 0.017f, 0.2f },
		};
	}

	/** From 0 to 1 at Peak and back to 0 at the End: thrown there, and then let down, the last of it slowest. */
	float Thrown(float Time, float Peak, float End)
	{
		if (Time < Peak)
		{
			return Ease(Time / Peak);
		}
		const float Left = 1.f - FMath::Clamp((Time - Peak) / (End - Peak), 0.f, 1.f);
		return FMath::Cube(Left) * (4.f - 3.f * Left);
	}

	/** Aim: how the hold style aims, the weapon straight ahead. Weapon and Body: how far each is thrown, 0 to 1. */
	FPose PoseAt(const FReferenceSkeleton& Bones, const FPose& Aim, const FKick& Kick, float Weapon, float Body, FShortfall& Short)
	{
		FPose Pose(Bones);
		Pose.TakeFrom(Aim.GetLocal());
		for (const TCHAR* Bone : { TEXT("spine_03"), TEXT("spine_05") })
		{
			Pose.Turn(Bone, Twist(0.5f * Kick.ChestBack * Body) * Lift(0.5f * Kick.ChestUp * Body));
		}
		Pose.Orient(TEXT("head"), Aim.Transform(TEXT("head")).GetRotation());
		// The stock is in this shoulder, and it goes with the weapon.
		Pose.Turn(TEXT("clavicle_r"), Twist(Kick.ShoulderBack * Weapon));

		const FQuat Turned = Lift(Kick.Rise * Weapon);
		const FVector AimedGrip = Aim.Transform(TEXT("hand_r")).TransformPositionNoScale(SocketInHand);
		const FVector Grip = AimedGrip + FVector(0.f, -Kick.Back, Kick.Up) * Weapon;
		for (const bool bLeft : { false, true })
		{
			const FTransform& Aimed = Aim.Transform(Sided(TEXT("hand"), bLeft));
			const FVector Elbow = Aim.Position(Sided(TEXT("lowerarm"), bLeft)) - Aim.Position(Sided(TEXT("upperarm"), bLeft));
			PlaceArm(Pose, bLeft, Grip + Turned * (Aimed.GetLocation() - AimedGrip), Elbow, Short);
			Pose.Orient(Sided(TEXT("hand"), bLeft), Turned * Aimed.GetRotation());
		}
		return Pose;
	}

	bool BuildKick(USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FKick& Kick)
	{
		const FWeaponPresentation& Presentation = Kick.Definition->Presentation;
		const FString Name = Presentation.FireMontage.GetAssetName();
		UAnimSequence* const AimClip = LoadClip(FString::Printf(TEXT("/Game/Characters/Animations/A_%s_Aim"), *Presentation.HoldStyle.ToString()));
		if (!AimClip || Name.IsEmpty())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s names no fire montage or no hold."), *Kick.Definition->GetName());
			return false;
		}
		FPose Aim(Bones);
		Aim.TakeFrom(*AimClip, 0.0);

		// Whole frames, or the next shot would cut the last one off.
		const int32 Frames = FMath::Max(FMath::FloorToInt32(FMath::Min(Kick.Seconds, Kick.Definition->Firing.GetShotInterval()) * KickFramesPerSecond + 0.01f), 2);
		const float End = static_cast<float>(Frames) / KickFramesPerSecond;
		FShortfall Short;
		TArray<FKeyPose> Keys;
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Time = static_cast<float>(Frame) / KickFramesPerSecond;
			Keys.Add({ Time, PoseAt(Bones, Aim, Kick, Thrown(Time, Kick.Peak, End), Thrown(Time, 2.f * Kick.Peak, End), Short).GetLocal() });
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Fire|%s|%.3f s|%s"), *Name, End, *Short.ToString());
		UAnimSequence* const Clip = WriteClip(Name + TEXT("_Clip"), Skeleton, Keys, KickFramesPerSecond);
		return Clip && MakeAdditive(*Clip, *AimClip)
			&& MakeSectionedMontage(Name, Clip, Skeleton, { { TEXT("Fire"), 0.f, NAME_None } }, TEXT("DefaultSlot"), KickBlendIn, 0.f) != nullptr;
	}
}

bool IronveilFireAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilFireAnimationsDetail;

	if (!Skeleton)
	{
		return false;
	}
	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	bool bOk = true;
	for (const FKick& Kick : Kicks())
	{
		bOk &= BuildKick(Skeleton, Bones, Kick);
	}
	return bOk;
}
