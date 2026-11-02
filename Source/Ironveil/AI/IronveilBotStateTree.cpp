#include "AI/IronveilBotStateTree.h"

#include "StateTreeExecutionContext.h"

namespace
{
	AIronveilBotController* GetBotController(const FStateTreeExecutionContext& Context)
	{
		// ST_Bot uses the AI component schema, so the owner is the controller running it.
		return Cast<AIronveilBotController>(Context.GetOwner());
	}
}

bool FIronveilBotActivityCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const AIronveilBotController* Bot = GetBotController(Context);
	return Bot && Bot->CanStartActivity(Activity);
}

EStateTreeRunStatus FIronveilBotActivityTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	AIronveilBotController* Bot = GetBotController(Context);
	return Bot && Bot->BeginActivity(Activity) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FIronveilBotActivityTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	AIronveilBotController* Bot = GetBotController(Context);
	return Bot && Bot->TickActivity(Activity, DeltaTime) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Succeeded;
}

void FIronveilBotActivityTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (AIronveilBotController* Bot = GetBotController(Context))
	{
		Bot->EndActivity(Activity);
	}
}
