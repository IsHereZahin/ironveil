#include "Combat/LagCompensation.h"

#include "Components/PrimitiveComponent.h"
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
	HitboxOffsets.Reset();

	const FTransform OwnerTransform = GetOwner()->GetActorTransform();
	for (UPrimitiveComponent* Hitbox : InHitboxes)
	{
		if (Hitbox)
		{
			Hitboxes.Add(Hitbox);
			HitboxOffsets.Add(Hitbox->GetComponentTransform().GetRelativeTransform(OwnerTransform));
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
	Sample.Transform = GetOwner()->GetActorTransform();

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

bool ULagCompensationComponent::GetOwnerTransformAt(double ServerTime, FTransform& OutTransform) const
{
	if (History.IsEmpty())
	{
		return false;
	}
	if (ServerTime <= History[0].Time)
	{
		OutTransform = History[0].Transform;
		return true;
	}
	if (ServerTime >= History.Last().Time)
	{
		OutTransform = History.Last().Transform;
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
			OutTransform.SetLocation(FMath::Lerp(Before.Transform.GetLocation(), After.Transform.GetLocation(), Alpha));
			OutTransform.SetRotation(FQuat::Slerp(Before.Transform.GetRotation(), After.Transform.GetRotation(), Alpha));
			OutTransform.SetScale3D(After.Transform.GetScale3D());
			return true;
		}
	}
	OutTransform = History.Last().Transform;
	return true;
}

void ULagCompensationComponent::MoveHitboxesFor(const FTransform& OwnerTransform)
{
	SavedRelativeTransforms.Reset();
	for (int32 Index = 0; Index < Hitboxes.Num(); ++Index)
	{
		UPrimitiveComponent* Hitbox = Hitboxes[Index].Get();
		SavedRelativeTransforms.Add(Hitbox ? Hitbox->GetRelativeTransform() : FTransform::Identity);
		if (Hitbox)
		{
			Hitbox->SetWorldTransform(HitboxOffsets[Index] * OwnerTransform, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
}

void ULagCompensationComponent::RestoreHitboxes()
{
	for (int32 Index = 0; Index < Hitboxes.Num() && Index < SavedRelativeTransforms.Num(); ++Index)
	{
		if (UPrimitiveComponent* Hitbox = Hitboxes[Index].Get())
		{
			Hitbox->SetRelativeTransform(SavedRelativeTransforms[Index], /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	SavedRelativeTransforms.Reset();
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
		FTransform PastTransform;
		if (Component && Component->GetOwner() != Shooter && Component->GetOwnerTransformAt(RewindToTime, PastTransform))
		{
			Component->MoveHitboxesFor(PastTransform);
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
