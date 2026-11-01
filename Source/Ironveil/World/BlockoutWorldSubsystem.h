#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "BlockoutWorldSubsystem.generated.h"

/**
 * Spawns the code-generated test range in maps listed in UIronveilSettings::BlockoutMaps, unless the map already
 * contains one. Runs on every machine because the geometry is local, non-replicated level content.
 */
UCLASS()
class IRONVEIL_API UBlockoutWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
};
