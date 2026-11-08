#include "Input/IronveilInputConfig.h"

#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"

namespace
{
	/** Degrees per second at full stick deflection, before the controller's look sensitivity (default 2.5). */
	constexpr float GamepadLookRate = 72.f;

	/** Holding the crouch stick this long lies down, as in the console shooters (a tap still crouches). */
	constexpr float GamepadProneHoldSeconds = 0.45f;

	UInputAction* MakeAction(UObject* Outer, const TCHAR* Name, EInputActionValueType ValueType)
	{
		UInputAction* Action = NewObject<UInputAction>(Outer, MakeUniqueObjectName(Outer, UInputAction::StaticClass(), Name), RF_Transient);
		Action->ValueType = ValueType;
		return Action;
	}

	template <typename ModifierT>
	ModifierT* AddModifier(UInputMappingContext* Context, FEnhancedActionKeyMapping& Mapping)
	{
		ModifierT* Modifier = NewObject<ModifierT>(Context);
		Mapping.Modifiers.Add(Modifier);
		return Modifier;
	}

	template <typename TriggerT>
	TriggerT* AddTrigger(UInputMappingContext* Context, FEnhancedActionKeyMapping& Mapping)
	{
		TriggerT* Trigger = NewObject<TriggerT>(Context);
		Mapping.Triggers.Add(Trigger);
		return Trigger;
	}

	/** Maps a digital key onto one direction of a 2D axis (X = right, Y = forward). */
	void MapDirectionalKey(UInputMappingContext* Context, const UInputAction* Action, const FKey& Key, bool bOntoForwardAxis, bool bNegative)
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(Action, Key);
		if (bOntoForwardAxis)
		{
			// The default YXZ order moves the key's X value into Y.
			AddModifier<UInputModifierSwizzleAxis>(Context, Mapping);
		}
		if (bNegative)
		{
			AddModifier<UInputModifierNegate>(Context, Mapping);
		}
	}
}

UIronveilInputConfig* UIronveilInputConfig::CreateDefault(UObject* Outer)
{
	UIronveilInputConfig* Config = NewObject<UIronveilInputConfig>(Outer, MakeUniqueObjectName(Outer, StaticClass(), TEXT("DefaultInputConfig")), RF_Transient);

	Config->Move = MakeAction(Config, TEXT("IA_Move"), EInputActionValueType::Axis2D);
	Config->Look = MakeAction(Config, TEXT("IA_Look"), EInputActionValueType::Axis2D);
	Config->Jump = MakeAction(Config, TEXT("IA_Jump"), EInputActionValueType::Boolean);
	Config->Sprint = MakeAction(Config, TEXT("IA_Sprint"), EInputActionValueType::Boolean);
	Config->Aim = MakeAction(Config, TEXT("IA_Aim"), EInputActionValueType::Boolean);
	Config->Fire = MakeAction(Config, TEXT("IA_Fire"), EInputActionValueType::Boolean);
	Config->Reload = MakeAction(Config, TEXT("IA_Reload"), EInputActionValueType::Boolean);
	Config->Menu = MakeAction(Config, TEXT("IA_Menu"), EInputActionValueType::Boolean);
	Config->AimToggle = MakeAction(Config, TEXT("IA_AimToggle"), EInputActionValueType::Boolean);
	Config->SprintToggle = MakeAction(Config, TEXT("IA_SprintToggle"), EInputActionValueType::Boolean);
	Config->Scoreboard = MakeAction(Config, TEXT("IA_Scoreboard"), EInputActionValueType::Boolean);
	Config->ScoreboardToggle = MakeAction(Config, TEXT("IA_ScoreboardToggle"), EInputActionValueType::Boolean);
	Config->NextWeapon = MakeAction(Config, TEXT("IA_NextWeapon"), EInputActionValueType::Boolean);
	Config->EquipPrimary = MakeAction(Config, TEXT("IA_EquipPrimary"), EInputActionValueType::Boolean);
	Config->EquipSidearm = MakeAction(Config, TEXT("IA_EquipSidearm"), EInputActionValueType::Boolean);
	Config->Interact = MakeAction(Config, TEXT("IA_Interact"), EInputActionValueType::Boolean);
	Config->Heal = MakeAction(Config, TEXT("IA_Heal"), EInputActionValueType::Boolean);
	Config->Crouch = MakeAction(Config, TEXT("IA_Crouch"), EInputActionValueType::Boolean);
	Config->Prone = MakeAction(Config, TEXT("IA_Prone"), EInputActionValueType::Boolean);
	Config->Zoom = MakeAction(Config, TEXT("IA_Zoom"), EInputActionValueType::Boolean);
	Config->Throw = MakeAction(Config, TEXT("IA_Throw"), EInputActionValueType::Boolean);
	Config->NextThrowable = MakeAction(Config, TEXT("IA_NextThrowable"), EInputActionValueType::Boolean);
	Config->Bag = MakeAction(Config, TEXT("IA_Bag"), EInputActionValueType::Boolean);
	Config->Map = MakeAction(Config, TEXT("IA_Map"), EInputActionValueType::Boolean);

	UInputMappingContext* Context = NewObject<UInputMappingContext>(Config, MakeUniqueObjectName(Config, UInputMappingContext::StaticClass(), TEXT("IMC_Gameplay")), RF_Transient);
	Config->GameplayContext = Context;

	MapDirectionalKey(Context, Config->Move, EKeys::W, /*bOntoForwardAxis*/ true, /*bNegative*/ false);
	MapDirectionalKey(Context, Config->Move, EKeys::S, true, true);
	MapDirectionalKey(Context, Config->Move, EKeys::D, false, false);
	MapDirectionalKey(Context, Config->Move, EKeys::A, false, true);
	{
		FEnhancedActionKeyMapping& Stick = Context->MapKey(Config->Move, EKeys::Gamepad_Left2D);
		AddModifier<UInputModifierDeadZone>(Context, Stick);
	}

	// Mouse deltas are already per-frame; the stick is a rate, so it is scaled by frame time.
	Context->MapKey(Config->Look, EKeys::Mouse2D);
	{
		FEnhancedActionKeyMapping& Stick = Context->MapKey(Config->Look, EKeys::Gamepad_Right2D);
		AddModifier<UInputModifierDeadZone>(Context, Stick);
		AddModifier<UInputModifierScaleByDeltaTime>(Context, Stick);
		AddModifier<UInputModifierScalar>(Context, Stick)->Scalar = FVector(GamepadLookRate, GamepadLookRate, 1.0);
	}

	Context->MapKey(Config->Jump, EKeys::SpaceBar);
	Context->MapKey(Config->Jump, EKeys::Gamepad_FaceButton_Bottom);

	Context->MapKey(Config->Sprint, EKeys::LeftShift);
	Context->MapKey(Config->Sprint, EKeys::Gamepad_LeftThumbstick);

	Context->MapKey(Config->Aim, EKeys::RightMouseButton);
	Context->MapKey(Config->Aim, EKeys::Gamepad_LeftTrigger);

	Context->MapKey(Config->Fire, EKeys::LeftMouseButton);
	Context->MapKey(Config->Fire, EKeys::Gamepad_RightTrigger);

	Context->MapKey(Config->Reload, EKeys::R);
	Context->MapKey(Config->Reload, EKeys::Gamepad_FaceButton_Left);

	// Escape ends Play-in-Editor sessions, so M is the editor-friendly alternative.
	Context->MapKey(Config->Menu, EKeys::Escape);
	Context->MapKey(Config->Menu, EKeys::Gamepad_Special_Right);

	// The touch controls press these (touch buttons send gamepad keys); on a gamepad they are Y and LB.
	Context->MapKey(Config->AimToggle, EKeys::Gamepad_FaceButton_Top);
	Context->MapKey(Config->SprintToggle, EKeys::Gamepad_LeftShoulder);

	// Held on a keyboard; on a gamepad (View) and the touch button it toggles, so no finger has to stay on it.
	Context->MapKey(Config->Scoreboard, EKeys::Tab);
	Context->MapKey(Config->ScoreboardToggle, EKeys::Gamepad_Special_Left);

	// The touch switch, pick-up and heal buttons press the gamepad keys here (RB, B, D-pad up).
	Context->MapKey(Config->NextWeapon, EKeys::Q);
	Context->MapKey(Config->NextWeapon, EKeys::MouseScrollUp);
	Context->MapKey(Config->NextWeapon, EKeys::MouseScrollDown);
	Context->MapKey(Config->NextWeapon, EKeys::Gamepad_RightShoulder);
	Context->MapKey(Config->EquipPrimary, EKeys::One);
	Context->MapKey(Config->EquipSidearm, EKeys::Two);
	Context->MapKey(Config->Interact, EKeys::E);
	Context->MapKey(Config->Interact, EKeys::Gamepad_FaceButton_Right);
	Context->MapKey(Config->Heal, EKeys::H);
	Context->MapKey(Config->Heal, EKeys::Gamepad_DPad_Up);

	// Both toggle; the touch crouch and zoom buttons press the gamepad keys (right stick click, D-pad right).
	Context->MapKey(Config->Crouch, EKeys::C);
	Context->MapKey(Config->Crouch, EKeys::LeftControl);
	Context->MapKey(Config->Crouch, EKeys::Gamepad_RightThumbstick);
	AddTrigger<UInputTriggerPressed>(Context, Context->MapKey(Config->Prone, EKeys::X));
	UInputTriggerHold* ProneHold = AddTrigger<UInputTriggerHold>(Context, Context->MapKey(Config->Prone, EKeys::Gamepad_RightThumbstick));
	ProneHold->HoldTimeThreshold = GamepadProneHoldSeconds;
	ProneHold->bIsOneShot = true;
	Context->MapKey(Config->Zoom, EKeys::Z);
	Context->MapKey(Config->Zoom, EKeys::Gamepad_DPad_Right);

	// Held to aim, released to throw.
	Context->MapKey(Config->Throw, EKeys::G);
	Context->MapKey(Config->Throw, EKeys::Gamepad_DPad_Left);
	Context->MapKey(Config->NextThrowable, EKeys::T);
	Context->MapKey(Config->Bag, EKeys::I);
	Context->MapKey(Config->Bag, EKeys::Gamepad_DPad_Down);
	AddTrigger<UInputTriggerPressed>(Context, Context->MapKey(Config->Map, EKeys::M));
	UInputTriggerHold* MapHold = AddTrigger<UInputTriggerHold>(Context, Context->MapKey(Config->Map, EKeys::Gamepad_Special_Left));
	MapHold->HoldTimeThreshold = GamepadProneHoldSeconds;
	MapHold->bIsOneShot = true;

	return Config;
}

bool UIronveilInputConfig::IsComplete() const
{
	return GameplayContext && Move && Look && Jump && Sprint && Aim && Fire && Reload && Menu;
}
