#include "Weapons/WeaponTracer.h"

#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "TimerManager.h"

namespace
{
	/** Engine basic shapes are 100 units across. */
	constexpr float BasicShapeSize = 100.f;

	UStaticMeshComponent* CreateCosmeticPart(AActor* Owner, FName Name, UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetStaticMesh(Mesh);
		Part->SetCastShadow(false);
		IronveilPlaceholderArt::MakeCosmetic(Part);
		return Part;
	}
}

AWeaponTracer::AWeaponTracer()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Beam = CreateCosmeticPart(this, TEXT("Beam"), IronveilPlaceholderArt::Cylinder());
	Beam->SetupAttachment(GetRootComponent());

	ImpactMarker = CreateCosmeticPart(this, TEXT("ImpactMarker"), IronveilPlaceholderArt::Sphere());
	ImpactMarker->SetupAttachment(GetRootComponent());
	ImpactMarker->SetRelativeScale3D(FVector(0.06f));
}

void AWeaponTracer::Initialize(const FVector& Start, const FVector& End, bool bShowImpact)
{
	const FVector Delta = End - Start;
	const double Length = Delta.Size();
	if (Length > 1.0)
	{
		// The cylinder's axis is Z, so align Z with the shot and stretch it to the shot length.
		Beam->SetWorldLocationAndRotation(Start + Delta * 0.5f, FRotationMatrix::MakeFromZ(Delta / Length).Rotator());
		Beam->SetWorldScale3D(FVector(0.015f, 0.015f, Length / BasicShapeSize));
		IronveilPlaceholderArt::Tint(Beam, FLinearColor(1.f, 0.8f, 0.3f));
	}
	else
	{
		Beam->SetVisibility(false);
	}

	ImpactMarker->SetWorldLocation(End);
	ImpactMarker->SetVisibility(bShowImpact);
	IronveilPlaceholderArt::Tint(ImpactMarker, FLinearColor(1.f, 0.45f, 0.1f));

	GetWorldTimerManager().SetTimer(BeamTimer, this, &ThisClass::HideBeam, FMath::Max(BeamDuration, 0.01f), false);
	SetLifeSpan(bShowImpact ? ImpactLifetime : BeamDuration + 0.05f);
}

void AWeaponTracer::HideBeam()
{
	Beam->SetVisibility(false);
}
