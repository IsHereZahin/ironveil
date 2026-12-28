#include "Combat/LagCompensation.h"

#include "Components/CapsuleComponent.h"
#include "Core/IronveilSettings.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

ULagCompensationComponent::ULagCompensationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// After movement, so each sample is where the character ended the frame.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void ULagCompensationComponent::SetHitboxes(const TArray<UPrimitiveComponent*>& InHitboxes)
{
	Hitboxes.Reset();
	History.Reset();
	for (UPrimitiveComponent* Hitbox : InHitboxes)
	{
		if (Hitbox)
		{
			Hitboxes.Add(Hitbox);
		}
	}
}

void ULagCompensationComponent::BeginPlay()
{
	Super::BeginPlay();

	// Only the server resolves hits, so only the server keeps history.
	if (GetOwner()->HasAuthority())
	{
		SetComponentTickEnabled(true);
		if (UIronveilLagCompensationSubsystem* Subsystem = GetWorld()->GetSubsystem<UIronveilLagCompensationSubsystem>())
		{
			Subsystem->Register(this);
		}
	}
}

void ULagCompensationComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UIronveilLagCompensationSubsystem* Subsystem = World->GetSubsystem<UIronveilLagCompensationSubsystem>())
		{
			Subsystem->Unregister(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void ULagCompensationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const double Now = GetWorld()->GetTimeSeconds();
	FSample& Sample = History.AddDefaulted_GetRef();
	Sample.Time = Now;
	Sample.Hitboxes.Reserve(Hitboxes.Num());
	for (const TWeakObjectPtr<UPrimitiveComponent>& Hitbox : Hitboxes)
	{
		Sample.Hitboxes.Add({ Hitbox.IsValid() ? Hitbox->GetComponentTransform() : FTransform::Identity, GetCapsuleSize(Hitbox.Get()) });
	}

	// A second of samples at server frame rate is a few dozen entries, so trimming from the front stays cheap.
	const double Oldest = Now - GetDefault<UIronveilSettings>()->LagCompensationHistorySeconds;
	int32 FirstKept = 0;
	while (FirstKept < History.Num() - 1 && History[FirstKept].Time < Oldest)
	{
		++FirstKept;
	}
	if (FirstKept > 0)
	{
		History.RemoveAt(0, FirstKept, EAllowShrinking::No);
	}
}

FVector2f ULagCompensationComponent::GetCapsuleSize(const UPrimitiveComponent* Hitbox)
{
	const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Hitbox);
	return Capsule ? FVector2f(Capsule->GetUnscaledCapsuleRadius(), Capsule->GetUnscaledCapsuleHalfHeight()) : FVector2f::ZeroVector;
}

void ULagCompensationComponent::SetCapsuleSize(UPrimitiveComponent& Hitbox, const FVector2f& Size)
{
	// Only where somebody has just lain down or got up: a new size costs more than a move.
	if (UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(&Hitbox); Capsule && GetCapsuleSize(Capsule) != Size)
	{
		Capsule->SetCapsuleSize(Size.X, Size.Y, /*bUpdateOverlaps*/ false);
	}
}

bool ULagCompensationComponent::GetHitboxesAt(double ServerTime, TArray<FHitboxState>& OutStates) const
{
	if (History.IsEmpty())
	{
		return false;
	}
	if (ServerTime <= History[0].Time)
	{
		OutStates = History[0].Hitboxes;
		return true;
	}
	if (ServerTime >= History.Last().Time)
	{
		OutStates = History.Last().Hitboxes;
		return true;
	}

	for (int32 Index = 1; Index < History.Num(); ++Index)
	{
		const FSample& After = History[Index];
		if (After.Time >= ServerTime)
		{
			const FSample& Before = History[Index - 1];
			const double Span = After.Time - Before.Time;
			const float Alpha = Span > 0.0 ? static_cast<float>((ServerTime - Before.Time) / Span) : 1.f;
			const int32 Count = FMath::Min(Before.Hitboxes.Num(), After.Hitboxes.Num());
			OutStates.SetNum(Count);
			for (int32 Hitbox = 0; Hitbox < Count; ++Hitbox)
			{
				const FTransform& From = Before.Hitboxes[Hitbox].Transform;
				const FTransform& To = After.Hitboxes[Hitbox].Transform;
				OutStates[Hitbox].Transform = FTransform(FQuat::Slerp(From.GetRotation(), To.GetRotation(), Alpha),
					FMath::Lerp(From.GetLocation(), To.GetLocation(), Alpha), To.GetScale3D());
				OutStates[Hitbox].CapsuleSize = After.Hitboxes[Hitbox].CapsuleSize;
			}
			return true;
		}
	}
	OutStates = History.Last().Hitboxes;
	return true;
}

void ULagCompensationComponent::MoveHitboxesTo(const TArray<FHitboxState>& WorldStates)
{
	SavedStates.Reset();
	for (int32 Index = 0; Index < Hitboxes.Num(); ++Index)
	{
		UPrimitiveComponent* Hitbox = Hitboxes[Index].Get();
		SavedStates.Add({ Hitbox ? Hitbox->GetRelativeTransform() : FTransform::Identity, GetCapsuleSize(Hitbox) });
		if (Hitbox && WorldStates.IsValidIndex(Index))
		{
			SetCapsuleSize(*Hitbox, WorldStates[Index].CapsuleSize);
			Hitbox->SetWorldTransform(WorldStates[Index].Transform, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
}

void ULagCompensationComponent::RestoreHitboxes()
{
	for (int32 Index = 0; Index < Hitboxes.Num() && Index < SavedStates.Num(); ++Index)
	{
		if (UPrimitiveComponent* Hitbox = Hitboxes[Index].Get())
		{
			SetCapsuleSize(*Hitbox, SavedStates[Index].CapsuleSize);
			Hitbox->SetRelativeTransform(SavedStates[Index].Transform, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	SavedStates.Reset();
}

void UIronveilLagCompensationSubsystem::Register(ULagCompensationComponent* Component)
{
	Components.AddUnique(Component);
}

void UIronveilLagCompensationSubsystem::Unregister(ULagCompensationComponent* Component)
{
	Components.Remove(Component);
}

bool UIronveilLagCompensationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

FLagCompensationScope::FLagCompensationScope(const UWorld* World, double RewindToTime, const AActor* Shooter)
{
	const UIronveilLagCompensationSubsystem* Subsystem = World ? World->GetSubsystem<UIronveilLagCompensationSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	for (const TWeakObjectPtr<ULagCompensationComponent>& Entry : Subsystem->GetComponents())
	{
		ULagCompensationComponent* Component = Entry.Get();
		TArray<ULagCompensationComponent::FHitboxState> Past;
		if (Component && Component->GetOwner() != Shooter && Component->GetHitboxesAt(RewindToTime, Past))
		{
			Component->MoveHitboxesTo(Past);
			Rewound.Add(Component);
		}
	}
}

FLagCompensationScope::~FLagCompensationScope()
{
	for (const TWeakObjectPtr<ULagCompensationComponent>& Entry : Rewound)
	{
		if (ULagCompensationComponent* Component = Entry.Get())
		{
			Component->RestoreHitboxes();
		}
	}
}
