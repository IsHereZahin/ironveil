#include "Core/IronveilTestCommands.h"

#include "Core/IronveilLog.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	TAutoConsoleVariable<FString> CVarTestCommands(
		TEXT("ironveil.TestCommands"),
		TEXT(""),
		TEXT("Development builds only. 'Seconds:Command;...' console commands the local player runs after each spawn, ")
		TEXT("so network play can be tested unattended. Example: 1:Input.+key W;4:Input.-key W"));

	TAutoConsoleVariable<FString> CVarHUDTestCommands(
		TEXT("ironveil.HUDTestCommands"),
		TEXT(""),
		TEXT("Development builds only. 'Seconds:Command;...' console commands run when the main menu or a match HUD opens, ")
		TEXT("before any spawn, so menus and pre-match screens can be captured unattended."));

	void ScheduleSteps(APlayerController* Controller, const FString& Commands)
	{
		TArray<FString> Steps;
		Commands.ParseIntoArray(Steps, TEXT(";"));
		for (const FString& Step : Steps)
		{
			FString Delay;
			FString Command;
			if (!Step.Split(TEXT(":"), &Delay, &Command) || Command.TrimStartAndEnd().IsEmpty())
			{
				UE_LOG(LogIronveil, Warning, TEXT("Test commands: ignoring malformed step '%s'."), *Step);
				continue;
			}

			FTimerHandle Handle;
			Controller->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Controller, [Controller, TrimmedCommand = Command.TrimStartAndEnd()]()
			{
				UE_LOG(LogIronveil, Log, TEXT("Test command: %s"), *TrimmedCommand);
				Controller->ConsoleCommand(TrimmedCommand);
			}), FMath::Max(FCString::Atof(*Delay), 0.01f), false);
		}
	}

	// One-shot timers that re-arm themselves: a looping timer cleared from its own callback would destroy the
	// callback's captures while it is still running.
	void PollForHUDScript(APlayerController* Controller, int32 ChecksLeft)
	{
		const FString Commands = CVarHUDTestCommands.GetValueOnGameThread();
		if (!Commands.IsEmpty())
		{
			ScheduleSteps(Controller, Commands);
			return;
		}
		if (ChecksLeft <= 0)
		{
			return;
		}

		FTimerHandle Handle;
		Controller->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Controller, [Controller, ChecksLeft]()
		{
			PollForHUDScript(Controller, ChecksLeft - 1);
		}), 0.1f, false);
	}
}
#endif

void IronveilTestCommands::Schedule(APlayerController* Controller, EScript Script)
{
#if !UE_BUILD_SHIPPING
	if (!Controller)
	{
		return;
	}

	if (Script == EScript::Match)
	{
		ScheduleSteps(Controller, CVarTestCommands.GetValueOnGameThread());
		return;
	}

	// -ExecCmds sets the variables only after the first map has begun play, which is when the first HUD opens, so
	// the HUD script is looked for again for a moment. Its times count from when it is found.
	PollForHUDScript(Controller, 20);
#endif
}
