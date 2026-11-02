#include "IronveilBotBrainCommandlet.h"

#include "AI/IronveilBotController.h"
#include "AI/IronveilBotStateTree.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "IronveilEditorAssets.h"
#include "Misc/PackageName.h"
#include "StateTree.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorModule.h"
#include "StateTreeEditorSchema.h"
#include "StateTreeState.h"
#include "UObject/UnrealType.h"

namespace
{
	const FString BotTreePackage = TEXT("/Game/AI/ST_Bot");

	struct FBotActivityState
	{
		const TCHAR* Name;
		EIronveilBotActivity Activity;
	};

	/** Highest priority first: Root tries its children in order. */
	const FBotActivityState BotActivityStates[] = {
		{ TEXT("TakeCover"), EIronveilBotActivity::TakeCover },
		{ TEXT("Engage"), EIronveilBotActivity::Engage },
		{ TEXT("Heal"), EIronveilBotActivity::Heal },
		{ TEXT("Loot"), EIronveilBotActivity::Loot },
		{ TEXT("Roam"), EIronveilBotActivity::Roam },
	};

	/** The schema lets the tree's bindings see our controller's properties; it is protected, so set by reflection. */
	void SetSchemaControllerClass(UStateTreeSchema& Schema)
	{
		if (FClassProperty* Property = FindFProperty<FClassProperty>(Schema.GetClass(), TEXT("AIControllerClass")))
		{
			Property->SetObjectPropertyValue_InContainer(&Schema, AIronveilBotController::StaticClass());
		}
		else
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("StateTree AI schema has no AIControllerClass; the tree runs on any AI controller."));
		}
	}

	UStateTree* MakeBotTree()
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(BotTreePackage, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UStateTree* Tree = NewObject<UStateTree>(Package, *FPackageName::GetShortName(BotTreePackage), RF_Public | RF_Standalone | RF_Transactional);

		// The same setup the StateTree asset factory does for a new asset of this schema.
		const TSubclassOf<UStateTreeSchema> SchemaClass = UStateTreeAIComponentSchema::StaticClass();
		const FStateTreeEditorModule& EditorModule = FStateTreeEditorModule::GetModule();
		UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(Tree, EditorModule.GetEditorDataClass(SchemaClass.Get()), NAME_None, RF_Transactional);
		Tree->EditorData = EditorData;
		EditorData->Schema = NewObject<UStateTreeSchema>(EditorData, SchemaClass, NAME_None, RF_Transactional);
		EditorData->EditorSchema = NewObject<UStateTreeEditorSchema>(EditorData, EditorModule.GetEditorSchemaClass(SchemaClass.Get()), NAME_None, RF_Transactional);
		SetSchemaControllerClass(*EditorData->Schema);

		UStateTreeState& Root = EditorData->AddRootState();
		for (const FBotActivityState& Entry : BotActivityStates)
		{
			UStateTreeState& State = Root.AddChildState(Entry.Name);
			State.AddEnterCondition<FIronveilBotActivityCondition>().GetNode().Activity = Entry.Activity;
			State.AddTask<FIronveilBotActivityTask>().GetNode().Activity = Entry.Activity;
			// Succeeded (the activity is over) or failed (it could not start): choose again from the top.
			State.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		}

		FStateTreeCompilerLog Log;
		if (!UStateTreeEditingSubsystem::CompileStateTree(Tree, Log))
		{
			Log.DumpToLog(LogIronveilContent);
			UE_LOG(LogIronveilContent, Error, TEXT("ST_Bot failed to compile."));
			return nullptr;
		}
		return Tree;
	}
}

UIronveilBotBrainCommandlet::UIronveilBotBrainCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UIronveilBotBrainCommandlet::Main(const FString& Params)
{
	const bool bOk = IronveilEditorAssets::SaveAsset(MakeBotTree());
	UE_LOG(LogIronveilContent, Display, TEXT("IronveilBotBrain %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}
