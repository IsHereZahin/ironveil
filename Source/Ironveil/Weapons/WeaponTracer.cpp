#include "Weapons/WeaponTracer.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	/** So long is it for the way it flies, within these (cm). Its picture is soft: what glows white is a third of the width. */
	constexpr double BoltShare = 0.12;
	constexpr double BoltShortest = 150.0;
	constexpr double BoltLongest = 400.0;
	constexpr double BoltWidth = 9.0;
	/** Slower than a bullet, or nobody would see it; but there in two pictures close by and in five far off. */
	constexpr double BoltSpeed = 60000.0;
	constexpr double FlightShortest = 0.03;
	constexpr double FlightLongest = 0.09;
}

AWeaponTracer::AWeaponTracer()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = false;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Bolt = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Bolt"));
	Bolt->SetStaticMesh(IronveilPlaceholderArt::Plane());
	Bolt->SetCastShadow(false);
	IronveilPlaceholderArt::MakeCosmetic(Bolt);
	Bolt->SetupAttachment(GetRootComponent());
	Bolt->SetVisibility(false);
}

void AWeaponTracer::BeginPlay()
{
	Super::BeginPlay();
	// The flash's own picture drawn out along the flight: it glows in shade and sun alike, and is there already.
	Bolt->SetMaterial(0, IronveilWeaponEffects::MuzzleFlashMaterial());
}

void AWeaponTracer::Show(const FVector& Start, const FVector& End)
{
	Rest();
	const FVector Delta = End - Start;
	Distance = Delta.Size();
	if (Distance <= 1.0)
	{
		return;
	}
	From = Start;
	Way = Delta / Distance;
	Length = FMath::Min(FMath::Clamp(Distance * BoltShare, BoltShortest, BoltLongest), Distance);
	Flight = static_cast<float>(FMath::Clamp(Distance / BoltSpeed, FlightShortest, FlightLongest));
	Age = 0.f;
	FirstFrame = GFrameCounter;
	Place();
	Bolt->SetVisibility(true);
	SetActorTickEnabled(true);
}

void AWeaponTracer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GFrameCounter == FirstFrame)
	{
		return;
	}
	Age += DeltaSeconds;
	if (Age >= Flight)
	{
		Rest();
		return;
	}
	Place();
}

void AWeaponTracer::Place()
{
	const FVector Middle = From + Way * (Length * 0.5 + (Distance - Length) * (Age / Flight));
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	const FVector ToViewer = Viewer && Viewer->PlayerCameraManager ? Viewer->PlayerCameraManager->GetCameraLocation() - Middle : FVector::UpVector;
	// The plane lies in XY and faces +Z: Y along the flight, Z to the viewer as nearly as that allows.
	Bolt->SetWorldTransform(FTransform(FRotationMatrix::MakeFromYZ(Way, ToViewer).ToQuat(), Middle,
		FVector(BoltWidth, Length, IronveilPlaceholderArt::BasicShapeSize) / IronveilPlaceholderArt::BasicShapeSize));
}

void AWeaponTracer::Rest()
{
	SetActorTickEnabled(false);
	// Forgets where it was, or the next shot's bolt would blur across the picture from here.
	Bolt->ResetSceneVelocity();
	Bolt->SetVisibility(false);
}
