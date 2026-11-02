#pragma once

#include "CoreMinimal.h"
#include "AI/IronveilBotController.h"
#include "StateTreeConditionBase.h"
#include "StateTreeTaskBase.h"
#include "IronveilBotStateTree.generated.h"

/**
 * The StateTree nodes for ST_Bot. They hold no logic of their own: each asks the owning AIronveilBotController, so the
 * tree only decides which activity runs and the controller stays the one place that knows how to fight or move.
 */

/** The nodes keep their state on the controller; StateTree still requires every node to declare instance data. */
USTRUCT()
struct IRONVEIL_API FIronveilBotNodeInstanceData
{
	GENERATED_BODY()
};

/** True when the bot could start Activity now (Engage: an enemy is in sight; Loot: something useful is near; ...). */
USTRUCT(meta = (DisplayName = "Ironveil Bot Can Start Activity", Category = "Ironveil"))
struct IRONVEIL_API FIronveilBotActivityCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FIronveilBotNodeInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	UPROPERTY(EditAnywhere, Category = "Parameter")
	EIronveilBotActivity Activity = EIronveilBotActivity::Roam;

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

/** Runs Activity until it is over, then succeeds so the tree picks again; fails when it cannot start. */
USTRUCT(meta = (DisplayName = "Ironveil Bot Run Activity", Category = "Ironveil"))
struct IRONVEIL_API FIronveilBotActivityTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FIronveilBotNodeInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	UPROPERTY(EditAnywhere, Category = "Parameter")
	EIronveilBotActivity Activity = EIronveilBotActivity::Roam;

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
