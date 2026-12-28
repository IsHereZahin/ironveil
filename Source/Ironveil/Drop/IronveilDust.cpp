#include "Drop/IronveilDust.h"

#include "Algo/AnyOf.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "UObject/SoftObjectPath.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	/** So many players land within the same half second at the most. */
	constexpr int32 MostClouds = 8;
	/** The mesh is this wide when its puff has grown to the full (cm). */
	constexpr float CloudWidth = 100.f;
	/** From this many of its own widths away a puff is under ten pixels wide: not worth a draw. */
	constexpr float SeenFromWidths = 80.f;
	/** The ground is looked for from this far over the place given to this far under it (cm). */
	constexpr float LookFromOver = 40.f;
	constexpr float LookToUnder = 120.f;
	/** Steeper than this it is a wall that was hit, not the ground. */
	constexpr float LeastUpright = 0.5f;
	/** The cards turn to the eye, past the box the mesh was saved with. */
	constexpr float CardsReach = 1.4f;
	/** The air stops a puff: of its first speed it goes this many seconds' way at the most (M_DropDust's own sum). */
	constexpr float DriftShare = 0.37f;

	/** Of the ground's hue no channel is taken as less or more than this share of its lightness. */
	const FVector2f HueRange(0.35f, 2.4f);

	/** The roads' tarmac (IronveilMapGround, IronveilMapArt), concrete and paving, by what their materials are called. */
	const TCHAR* const PavedNames[] = { TEXT("M_SL_Road"), TEXT("M_BD_RoadPaved"), TEXT("M_BD_RoadLocal"), TEXT("Concrete"), TEXT("Paving"), TEXT("Pavers") };

	/** The two heaps lie beside whoever threw them up, but not twice alike: turned this far either way at the most (degrees). */
	constexpr float HeapsTurned = 14.f;

	/** The unseen puff: how long it is drawn (seconds), and how small. */
	constexpr float DustRehearsalSeconds = 1.f;
	constexpr float DustRehearsalScale = 0.01f;

	bool IsPaved(const UMaterialInterface& Look)
	{
		const UMaterial* const Base = Look.GetMaterial();
		return Algo::AnyOf(PavedNames, [Own = Look.GetName(), From = Base ? Base->GetName() : FString()](const TCHAR* Paved) { return Own.Contains(Paved) || From.Contains(Paved); });
	}

	/**
	 * The puff's colour off what lies under it, and in A its thickness. What is built names its paint in the parameter Tint
	 * (IronveilMapArt): its dust is grey, as light as HardColor, and leans to that paint. What names none is open ground. On
	 * tarmac and concrete, as grey and nearly as light as that dust, it would be lost: theirs is PavedColor.
	 */
	FLinearColor TakeColor(const UWorld& World, const IronveilDust::FPuff& Puff)
	{
		const FLinearColor OnOpenGround = Puff.Color.CopyWithNewOpacity(Puff.Thickness);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DustHue), /*bTraceComplex*/ true);
		Params.bReturnFaceIndex = true;
		FHitResult Hit;
		if (!World.LineTraceSingleByObjectType(Hit, Puff.Where + FVector(0.0, 0.0, LookFromOver), Puff.Where - FVector(0.0, 0.0, LookToUnder), FCollisionObjectQueryParams(ECC_WorldStatic), Params) || !Hit.GetComponent())
		{
			return OnOpenGround;
		}
		int32 Section = 0;
		const UMaterialInterface* const Face = Hit.GetComponent()->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section);
		const UMaterialInterface* const Look = Face ? Face : Hit.GetComponent()->GetMaterial(0);
		if (!Look)
		{
			return OnOpenGround;
		}
		if (IsPaved(*Look))
		{
			return Puff.PavedColor.CopyWithNewOpacity(Puff.PavedThickness);
		}
		FLinearColor Tint;
		if (!Look->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), Tint, /*bOveriddenOnly*/ true))
		{
			return OnOpenGround;
		}
		const FLinearColor& Own = Puff.HardColor;
		const float TintLight = FMath::Max(Tint.GetLuminance(), 0.02f);
		const float OwnLight = Own.GetLuminance();
		auto Lean = [&](float OwnPart, float TintPart) { return FMath::Lerp(OwnPart, OwnLight * FMath::Clamp(TintPart / TintLight, HueRange.X, HueRange.Y), Puff.GroundHue); };
		// Dust all the same: off green paint it may turn paler or darker, but never greener than it is.
		const float Red = Lean(Own.R, Tint.R);
		return FLinearColor(Red, FMath::Min(Lean(Own.G, Tint.G), Red * Own.G / FMath::Max(Own.R, 0.01f)), Lean(Own.B, Tint.B), Puff.Thickness);
	}

	/** Turned to lie on either side of a body that faces that way, the one heap on the left as often as on the right. */
	double TurnHeaps(const FVector& Facing)
	{
		return Facing.IsNearlyZero() ? FMath::FRandRange(0.0, 360.0)
			: FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X)) + (FMath::RandBool() ? 180.0 : 0.0) + FMath::FRandRange(-HeapsTurned, HeapsTurned);
	}

	/** The ground under Where, the way it faces and the heaps turned on it; Where itself and up if there is none to be found. */
	FTransform FindDustGround(const UWorld& World, const FVector& Where, const FVector& Facing)
	{
		FHitResult Hit;
		const bool bFound = World.LineTraceSingleByObjectType(Hit, Where + FVector(0.0, 0.0, LookFromOver), Where - FVector(0.0, 0.0, LookToUnder),
			FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(DustGround), /*bTraceComplex*/ false));
		const bool bGround = bFound && !Hit.bStartPenetrating && Hit.ImpactNormal.Z > LeastUpright;
		const FQuat Turned(FVector::UpVector, FMath::DegreesToRadians(TurnHeaps(Facing)));
		return FTransform((bGround ? FQuat::FindBetweenNormals(FVector::UpVector, Hit.ImpactNormal) : FQuat::Identity) * Turned, bGround ? Hit.ImpactPoint : Where);
	}
}

void IronveilDust::Throw(UWorld& World, const FPuff& Puff)
{
	if (UIronveilDustPool* const Pool = World.GetSubsystem<UIronveilDustPool>())
	{
		Pool->Throw(Puff);
	}
}

void IronveilDust::Rehearse(UWorld& World, const FVector& Where)
{
	if (UIronveilDustPool* const Pool = World.GetSubsystem<UIronveilDustPool>())
	{
		Pool->Rehearse(Where);
	}
}

bool UIronveilDustPool::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* const World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->GetNetMode() != NM_DedicatedServer;
}

bool UIronveilDustPool::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UIronveilDustPool::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// Read now, and one cloud made: the first landing must wait for neither the disk nor the shaders.
	Mesh = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Items/Models/SM_Drop_Dust.SM_Drop_Dust")).TryLoad());
	if (Mesh)
	{
		Clouds.Add(MakeCloud());
		Ends.Add(0.0);
	}
}

void UIronveilDustPool::Deinitialize()
{
	for (UStaticMeshComponent* const Cloud : Clouds)
	{
		if (IsValid(Cloud))
		{
			Cloud->DestroyComponent();
		}
	}
	Clouds.Reset();
	Ends.Reset();
	Super::Deinitialize();
}

UStaticMeshComponent* UIronveilDustPool::MakeCloud()
{
	UStaticMeshComponent* const Cloud = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Cloud->SetMobility(EComponentMobility::Movable);
	Cloud->SetStaticMesh(Mesh);
	IronveilPlaceholderArt::MakeCosmetic(Cloud);
	Cloud->SetCastShadow(false);
	Cloud->SetReceivesDecals(false);
	Cloud->SetVisibility(false);
	Cloud->RegisterComponentWithWorld(GetWorld());
	return Cloud;
}

int32 UIronveilDustPool::Take()
{
	const double Now = GetWorld()->GetTimeSeconds();
	int32 First = 0;
	for (int32 Index = 1; Index < Ends.Num(); ++Index)
	{
		First = Ends[Index] < Ends[First] ? Index : First;
	}
	if (Ends[First] > Now && Clouds.Num() < MostClouds)
	{
		Clouds.Add(MakeCloud());
		return Ends.Add(0.0);
	}
	return First;
}

void UIronveilDustPool::Throw(const IronveilDust::FPuff& Puff)
{
	UWorld& World = *GetWorld();
	if (Clouds.IsEmpty() || Puff.Size <= 0.f || Puff.Seconds <= 0.f || !IronveilWeaponEffects::IsNearLocalView(&World, Puff.Where, Puff.Size * SeenFromWidths))
	{
		return;
	}
	const int32 Index = Take();
	UStaticMeshComponent& Cloud = *Clouds[Index];
	const double Now = World.GetTimeSeconds();
	Ends[Index] = Now + Puff.Seconds;

	FTransform Place = FindDustGround(World, Puff.Where, Puff.Facing);
	Place.SetScale3D(FVector(Puff.Size / CloudWidth));
	Cloud.SetWorldTransform(Place);
	Cloud.SetBoundsScale(CardsReach + 2.f * static_cast<float>(Puff.Drift.Size()) * Puff.Seconds * DriftShare / Puff.Size);
	Cloud.SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Start), static_cast<float>(Now));
	Cloud.SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Seconds), Puff.Seconds);
	Cloud.SetCustomPrimitiveDataVector3(static_cast<int32>(EData::Drift), Puff.Drift);
	const FLinearColor Color = TakeColor(World, Puff);
	Cloud.SetCustomPrimitiveDataVector3(static_cast<int32>(EData::Color), FVector(Color.R, Color.G, Color.B));
	Cloud.SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Thickness), Color.A);
	Cloud.SetVisibility(true);
	RestFinished();
}

void UIronveilDustPool::Rehearse(const FVector& Where)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Clouds.IsEmpty() || Ends[0] > Now)
	{
		return;
	}
	// A finger wide at the feet and without any thickness, in bounds that no body hides.
	UStaticMeshComponent& Cloud = *Clouds[0];
	Ends[0] = Now + DustRehearsalSeconds;
	Cloud.SetWorldTransform(FTransform(FQuat::Identity, Where, FVector(DustRehearsalScale)));
	Cloud.SetBoundsScale(1.f / DustRehearsalScale);
	Cloud.SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Start), static_cast<float>(Now));
	Cloud.SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Seconds), DustRehearsalSeconds);
	Cloud.SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Thickness), 0.f);
	Cloud.SetVisibility(true);
	RestFinished();
}

void UIronveilDustPool::RestFinished()
{
	const double Now = GetWorld()->GetTimeSeconds();
	double Next = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Clouds.Num(); ++Index)
	{
		if (Ends[Index] > Now)
		{
			Next = FMath::Min(Next, Ends[Index]);
		}
		else if (Clouds[Index]->GetVisibleFlag())
		{
			Clouds[Index]->SetVisibility(false);
		}
	}
	if (Next < TNumericLimits<double>::Max())
	{
		// A little later than its end: at the end itself the clock may still read a hair before it.
		GetWorld()->GetTimerManager().SetTimer(RestTimer, this, &ThisClass::RestFinished, static_cast<float>(Next - Now) + 0.02f, /*bLoop*/ false);
	}
}
