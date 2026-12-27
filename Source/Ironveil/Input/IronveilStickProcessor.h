#pragma once

#include "CoreMinimal.h"

/** The move stick's finger, as UTouchStickWidget reports it on every touch event. */
struct FIronveilStickSample
{
	bool bHeld = false;
	/** The thumb's offset from the base's centre in base radii: X right, Y forward (up the screen), length at most 1. */
	FVector2D Deflection = FVector2D::ZeroVector;
	/** The finger is up past the base's top: lifting it now locks a hands-free run. */
	bool bLockArmed = false;
};

/** The character this frame, as far as the stick's sprint rules care. AIronveilPlayerController fills it. */
struct FIronveilStickContext
{
	/** World time in seconds (the move log's clock). */
	double Now = 0.0;
	/** Holding fire, scoped, or aiming a grenade: auto-sprint waits out its cooldown after this ends. */
	bool bInCombat = false;
	/** A sprint that starts by itself would cut nothing short: able to act, standing, not healing. */
	bool bCanAutoSprint = false;
};

/** What the stick asks of the character this frame. */
struct FIronveilStickOutput
{
	/** X right, Y forward, for AIronveilCharacter::MoveInput. Its length is the share of the stance's speed. */
	FVector2D Move = FVector2D::ZeroVector;
	bool bSprint = false;
};

/** Why the stick sprints, if it does: one state, so two kinds of sprint can never disagree. */
enum class EIronveilStickSprint : uint8
{
	None,
	/** Let go past the top, or the sprint button with the stick free: straight ahead, hands-free, until it is touched. */
	Locked,
	/** The sprint button with the thumb on the stick, also when Auto had begun: sprints wherever the thumb points, until it lifts. */
	Steered,
	/** The thumb held at the top of the rim: sprints until it leaves. */
	Auto,
};

/**
 * The touch move stick's rules, apart from its drawing: a dead zone, a walk band and a run zone, and the three ways to
 * sprint with their cancel rules. AIronveilPlayerController owns one. The widget sends it a sample on every touch event,
 * and the controller runs Update in PlayerTick, before the character's movement ticks, so a thumb that moved before this
 * frame's world tick (a phone's touches always do) moves the body in this frame. Plain logic: no engine state, no
 * allocation.
 */
class IRONVEIL_API FIronveilStickProcessor
{
public:
	/** The response curve: how far the thumb is out (0 to 1) to the share of the stance's speed. */
	static float GetSpeedShare(float Deflection);

	/** A touch event: down, a move, a lift or a release. The same sample again changes nothing. */
	void SetSample(const FIronveilStickSample& NewSample);
	/** Advances auto-sprint and gives this frame's move and sprint. */
	FIronveilStickOutput Update(const FIronveilStickContext& Context);

	/** The sprint button: ends a sprint the player asked for, and keeps one that began by itself; otherwise sprints while steering, or locks a hands-free run. */
	void ToggleSprint();
	/** Fire, scope, crouch, prone, a grenade, a heal, or something else ending the run: any sprint ends. */
	void CancelSprint();
	/** A shot just ended (even a tap too short for a frame to see): auto-sprint waits out its cooldown from now. */
	void NoteCombat(double Now) { LastCombatTime = Now; }
	/** As if no finger had touched it: death, a menu taking the screen. */
	void Reset();

	bool IsSprintRequested() const { return Sprint != EIronveilStickSprint::None; }
	bool IsLocked() const { return Sprint == EIronveilStickSprint::Locked; }

private:
	void UpdateAutoSprint(const FIronveilStickContext& Context);
	/** Held at least MinDeflection out and at most MaxDegrees off straight up the screen. */
	bool IsAtRimTop(float MinDeflection, float MaxDegrees) const;
	void SetSprint(EIronveilStickSprint NewSprint);

	FIronveilStickSample Sample;
	EIronveilStickSprint Sprint = EIronveilStickSprint::None;
	/** When the thumb reached the rim's top with auto-sprint free to start; unset while it is not there. */
	TOptional<double> RimSince;
	/** The last moment of combat (FIronveilStickContext::bInCombat, NoteCombat). */
	TOptional<double> LastCombatTime;
	/** The sprint button ended a sprint with the thumb up: auto-sprint waits until the thumb leaves the rim's top. */
	bool bAutoSuppressed = false;
};
