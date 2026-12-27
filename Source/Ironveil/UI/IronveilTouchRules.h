#pragma once

#include "CoreMinimal.h"

struct FIronveilHUDViewData;

/** Every control of the touch layer, in the order ironveil.TouchStates lists them. */
enum class EIronveilTouchControl : uint8
{
	Stick,
	Sprint,
	Fire,
	LeftFire,
	Scope,
	Zoom,
	/** Also the vault over a wall in reach, and getting up from the ground. */
	Jump,
	Crouch,
	Prone,
	Reload,
	/** Beside the grenade while a throw is aimed. */
	CancelThrow,
	Heal,
	/** The other healing items, beside the heal button once it is held. */
	HealChoices,
	Grenade,
	/** The next kind of throwable carried, beside the grenade while there is more than one. */
	NextThrow,
	/** Revive, stop, take, swap, open: in the zoom button's place, and never with it. */
	Interact,
	Backpack,
	PrimaryCard,
	SidearmCard,
	Vitals,
	/** The way down from the plane, in jump's place: out of the door, then faster down. */
	Drop,
	/** Opens the canopy by hand, beside Drop from the height on where it may. */
	OpenCanopy,
	/** The scoreboard and the menu. */
	System,
	/** The tap on the minimap. */
	MapTap,
	/** The spectator's two. */
	Arrows,
	Leave,
	Count
};

enum class EIronveilTouchShow : uint8
{
	/** Gone: it takes no touch, and a finger that is on it only goes on turning the view. */
	Hidden,
	/** Nothing to see, but it keeps its finger and takes a new one: the stick in the plane, from which it steers the fall. */
	Unseen,
	/** A press would do nothing now. It takes one all the same, to say why. */
	Dimmed,
	Shown
};

/** What one control is at one moment. */
struct FIronveilTouchState
{
	EIronveilTouchShow Show = EIronveilTouchShow::Hidden;
	/** What it switches is on. */
	bool bLit = false;
	/** What it looks after is running low. */
	bool bWarning = false;
	/** The one press the moment asks for. Never two controls at once. */
	bool bCalling = false;
	/** How far what it started has come, 0 to 1; below 0 while nothing runs. */
	float Progress = -1.f;
	/** Why a press does nothing, while it is dimmed. May be empty: a moment later it will do something again. */
	FText Reason;

	bool TakesTouch() const { return Show != EIronveilTouchShow::Hidden; }
	bool IsSeen() const { return Show == EIronveilTouchShow::Dimmed || Show == EIronveilTouchShow::Shown; }
};

struct FIronveilTouchStates
{
	FIronveilTouchState& operator[](EIronveilTouchControl Control) { return Controls[static_cast<int32>(Control)]; }
	const FIronveilTouchState& operator[](EIronveilTouchControl Control) const { return Controls[static_cast<int32>(Control)]; }

private:
	FIronveilTouchState Controls[static_cast<int32>(EIronveilTouchControl::Count)];
};

/**
 * Which touch control shows when, and how: the one place that decides it. UTouchHUDWidget only applies the answer. The same
 * rules as a table for people, with what each one is for: Local/Design/Action_Buttons_2026-12-25/Situations.md.
 *
 * Three promises hold everywhere. A control at full strength does something when it is pressed. One that is needed is there
 * before it is needed. And at most one of those that share a place is there at a time.
 */
namespace IronveilTouchRules
{
	/** From nothing but the view data and the player's own choice of a second fire button, so the same moment always gives the same screen. */
	IRONVEIL_API FIronveilTouchStates Evaluate(const FIronveilHUDViewData& Data, bool bLeftFireButton);
	/** The two buttons of the way down alone, for the whole map, which has its own while it covers the layer's. */
	IRONVEIL_API FIronveilTouchState EvaluateDrop(const FIronveilHUDViewData& Data);
	IRONVEIL_API FIronveilTouchState EvaluateOpenCanopy(const FIronveilHUDViewData& Data);
	/** Why a heal would do nothing at this health (a share of all of it): on its button and in the bag in the same words. */
	IRONVEIL_API FText GetHealRefusal(float HealthNormalized);

#if !UE_BUILD_SHIPPING
	IRONVEIL_API const TCHAR* GetName(EIronveilTouchControl Control);
	/** "dimmed, calling, 40 %, 'Magazine full'". */
	IRONVEIL_API FString Describe(const FIronveilTouchState& State);
#endif
}
