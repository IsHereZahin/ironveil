#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class UMaterialParameterCollection;
class UWorld;

/**
 * What the local player's camera does of itself on the way down, so that they always have their own body in the picture. It
 * only moves the eye: the way the player looks is theirs, and stick, aim and buttons know nothing of any of this.
 */
struct IRONVEIL_API FIronveilDropView
{
	/** Out of the plane, which is this far from the body now: the eye goes over from the one to the other. Flight: the way it flies. */
	void Leave(const FVector& Plane, const FRotator& View, const FVector& Flight);
	/** How far from its place behind the body the eye still is, so many seconds after that; it was Farther (cm) from the plane than it is from the body. */
	FVector GetStillBehind(float Seconds, const FRotator& View, float Farther) const;

	/** The canopy opens: from here the arm and its side draw back. */
	void Open(float InArm, const FVector& InOffset);
	/** While it draws back, brings both to where they are so many seconds after that and says so; then leaves them alone. */
	bool DrawBack(float Seconds, float& Arm, FVector& Offset) const;

	/** Once a picture while the canopy flies: how fast it takes the body along, which a landing ends at once. */
	void NoteFlight(const FVector& Body, float DeltaSeconds);
	/**
	 * Down, once a picture in place of that: the eye comes in along Way (as the view has it, cm) to the shoulder. It keeps the
	 * speed the body has lost, so what the player sees slows down evenly to the pace of the body. bHurried: they fight, or the
	 * eye stands close already. Returns how much of the way is behind it, 0 to 1.
	 */
	float ComeIn(const FVector& Body, const FVector& Way, const FRotator& View, bool bHurried, float DeltaSeconds);

	/**
	 * Along the flight with the eye, out past the wing's nose or its tail, when the wing comes between it and the wearer: as it
	 * does where the canopy flies far off the view and noses up, or the player looks steeply down. Wing: where the canopy
	 * hangs; Eye: where the eye stands without this. LookLeftFor: how long the player has left the view alone; while they turn
	 * it themselves the eye only follows slowly. Returns the way out as the view has it (ahead, right, up; cm).
	 */
	FVector KeepWingAside(const FTransform& Wing, const FVector& Eye, const FRotator& View, float LookLeftFor, float DeltaSeconds);
	const FVector& GetWingAside() const { return WingAside; }

	/** The body shakes in the rushing air, and the eye with it: a hair, more the faster it falls (cm/s). */
	static FRotator GetShake(double Seconds, float Speed);

	/** The leaves between the eye and the body and those round the eye thin away, so much (0 to 1): no crown may stand before a player who lands. */
	void ClearLeaves(float Much) { LeavesClear = Much; }
	/** Tells the leaves, once a frame, where the eye sees the body it follows, so that nothing green stands before it; bFollows false: nobody. */
	void TellLeaves(UWorld& World, const FVector& Body, const FVector& Eye, const FRotator& View, bool bFollows);

private:
	FVector FromBody = FVector::ZeroVector;
	bool bGoesOver = false;
	float OpenedArm = 0.f;
	FVector OpenedOffset = FVector::ZeroVector;
	/** The body in the last picture: where it was, and how fast it went over the ground (cm/s). */
	FVector BodyWas = FVector::ZeroVector;
	FVector BodyWent = FVector::ZeroVector;
	/** The eye coming in to the shoulder: for how long (seconds), how much of the way (0 to 1) and how fast (cm/s). */
	float ComesInFor = 0.f;
	float CameIn = 0.f;
	float ComesInAt = 0.f;
	/** How far along the flight the eye has got out from behind the wing (cm), and that as the view has it. */
	float WingPast = 0.f;
	FVector WingAside = FVector::ZeroVector;
	/** Which side it is getting out to: 1 past the wing's nose, -1 past its tail, 0 neither. */
	int32 WingSide = 0;
	float LeavesClear = 0.f;
	/** The leaves were last told of somebody; where the eye was then, the way from it to the body, and that way as the bowing plants have it. */
	bool bLeavesTold = false;
	FVector ToldEye = FVector::ZeroVector;
	FVector ToldWay = FVector::ZeroVector;
	FVector BowedWay = FVector::ZeroVector;
	/** Asked for once: a map made before there was one has none. */
	TWeakObjectPtr<UMaterialParameterCollection> Sight;
	bool bLookedForSight = false;
};

/** What the leaves' materials read to keep clear of the player the view follows (FIronveilMaterialGraph::SeenPlayer makes it once). */
namespace IronveilSight
{
	inline const TCHAR* const Asset = TEXT("/Game/Maps/MPC_Sight.MPC_Sight");
	/** The body as the eye sees it: to the right, up and ahead (cm; 0 when nobody is followed), and how much the leaves before it and round the eye are thinned for a landing (0 to 1). */
	inline const TCHAR* const Player = TEXT("Player");
	/**
	 * From the eye to the body as the world lies (cm), and 1 while somebody is followed, coming a little after a turn of the view;
	 * how far off the true way that is (cm); and both as they were in the last picture.
	 */
	inline const TCHAR* const Way = TEXT("Way");
	inline const TCHAR* const WayWas = TEXT("WayWas");
	inline const TCHAR* const Lag = TEXT("Lag");
	inline const TCHAR* const LagWas = TEXT("LagWas");
}
