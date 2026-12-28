#include "Combat/AimFollow.h"

#include "Characters/IronveilCharacter.h"
#include "CollisionQueryParams.h"
#include "Core/IronveilSettings.h"
#include "Engine/World.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	/** Bullets fly through smoke, but the view must not find anybody the player cannot see in it (AIronveilAreaEffect). */
	bool IsSeen(const AIronveilCharacter& Shooter, const FVector& Eyes, const FAssistTarget& Target)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilAimFollowSight), /*bTraceComplex*/ false, &Shooter);
		FHitResult Hit;
		return !Shooter.GetWorld()->LineTraceSingleByChannel(Hit, Eyes, Target.Point, ECC_Visibility, Params) || Hit.GetActor() == Target.Enemy;
	}
}

void FIronveilAimFollow::Press()
{
	bHeld = true;
	CatchLeft = GetDefault<UIronveilSettings>()->AimFollow.CatchSeconds;
}

FRotator FIronveilAimFollow::Update(const AIronveilCharacter& Shooter, const FVector& ViewLocation, const FRotator& View, float TouchSpeed, float DeltaTime)
{
	const bool bCatching = CatchLeft > 0.f;
	CatchLeft = FMath::Max(CatchLeft - DeltaTime, 0.f);
	// Held on a gun that no longer fires, it is a thumb resting on the screen.
	if (!bCatching && !(bHeld && Shooter.IsSlowedByFire()))
	{
		return FRotator::ZeroRotator;
	}
	const FAimFollowSettings& Settings = GetDefault<UIronveilSettings>()->AimFollow;
	const AIronveilWeapon* Weapon = Shooter.GetEquipment()->GetActiveWeapon();
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	if (!Settings.bEnabled || !IronveilShotAssist::IsOn() || !Definition || Definition->Accuracy.ShotAssistScale <= 0.f
		|| Weapon->GetWeaponState() != EWeaponState::Idle || Weapon->IsOutOfRounds())
	{
		return FRotator::ZeroRotator;
	}

	// From level with the eyes on the crosshair's own line: behind the shoulder the camera sees every angle smaller than the
	// view has to turn. A magnified picture jumps as much further for the same turn, so there it reaches less far.
	const FVector Eyes = Shooter.GetPawnViewLocation();
	const FVector Aim = View.Vector();
	const FVector Level = ViewLocation + Aim * FMath::Max((Eyes - ViewLocation) | Aim, 0.0);
	const float MaxRange = Definition->Firing.MaxRange;
	FAssistTarget Target;
	if (!IronveilShotAssist::FindTarget(Shooter, Eyes, Level, Aim, MaxRange, Settings.MaxAngle / Shooter.GetScopeZoom(), Memory, Target)
		|| !IsSeen(Shooter, Eyes, Target))
	{
		return FRotator::ZeroRotator;
	}

	const float Yielded = FMath::SmoothStep(static_cast<float>(Settings.YieldSpeed.X), static_cast<float>(Settings.YieldSpeed.Y), TouchSpeed);
	const float Rate = (bCatching ? Settings.CatchRate : Settings.FollowRate * IronveilShotAssist::GetEdgeShare(Target))
		* IronveilShotAssist::GetRangeShare(Target, MaxRange) * FMath::Min(Definition->Accuracy.ShotAssistScale, 1.f) * (1.f - Yielded);
	const FRotator Left = ((Target.Point - Level).Rotation() - View).GetNormalized();
	return FRotator(Left.Pitch, Left.Yaw, 0.0) * (1.f - FMath::Exp(-Rate * DeltaTime));
}
