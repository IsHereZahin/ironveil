#include "Weapons/WeaponTracer.h"

#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "TimerManager.h"

namespace
{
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
	Beam->SetVisibility(false);
}

void AWeaponTracer::Show(const FVector& Start, const FVector& End)
{
	Rest();
	const FVector Delta = End - Start;
	const double Length = Delta.Size();
	if (Length <= 1.0)
	{
		return;
	}
	// The cylinder's axis is Z, so align Z with the shot and stretch it to the shot length.
	Beam->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Delta / Length).Rotator(), Start + Delta * 0.5f,
		FVector(0.015f, 0.015f, Length / IronveilPlaceholderArt::BasicShapeSize)));
	IronveilPlaceholderArt::Tint(Beam, FLinearColor(1.f, 0.8f, 0.3f));
	Beam->SetVisibility(true);
	GetWorldTimerManager().SetTimer(RestTimer, this, &ThisClass::Rest, FMath::Max(BeamDuration, 0.01f), false);
}

bool AWeaponTracer::IsShowing() const
{
	return GetWorldTimerManager().IsTimerActive(RestTimer);
}

void AWeaponTracer::Rest()
{
	GetWorldTimerManager().ClearTimer(RestTimer);
	// Forgets where it was, or the next shot's beam would blur across the picture from here.
	Beam->ResetSceneVelocity();
	Beam->SetVisibility(false);
}
