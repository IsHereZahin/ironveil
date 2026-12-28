#pragma once

#include "CoreMinimal.h"

class USkeletalMeshComponent;
class UWorld;
struct FCollisionQueryParams;
struct FHitResult;

/**
 * Finds the place of a camera that hangs behind a player, so that their head and shoulder stay in the picture whatever wall is near.
 *
 * With room it hangs at its arm's end. A wall behind takes its distance, a wall at the side the way aside; past an edge that
 * only just reaches into the way, and over what is low, it moves aside or up instead of in. It never hangs further out than
 * its arm does with room, nor on the other shoulder: a wall shows a player nothing they would not see in the open.
 *
 * As near as 60 cm the head is a good third of the picture high, and there it is as large as it may be: nearer it covered the
 * picture, and the stick's side of it (movement review 6, 2026-12-28). With a wall right behind somebody there is no such place
 * before it, and the body is not drawn until there is one again (IsHeadTooNear).
 *
 * It goes in before what stands in the way arrives, and comes out only once the longer way has been free for a moment, so
 * nothing that passes behind a runner (a doorway, a post) is a cut; sideways it moves nobody through the picture faster than
 * the eye follows. Only its place waits; where it looks is the player's at once.
 */
class IRONVEIL_API FIronveilCameraRoom
{
public:
	struct FArm
	{
		/** Where the arm begins (at the neck), and the way the picture looks. */
		FVector Pivot = FVector::ZeroVector;
		FQuat View = FQuat::Identity;
		/** The arm with room: how far back, and how far to the right (X) and up (Y) of there. */
		double Back = 0.0;
		FVector2D Aside = FVector2D::ZeroVector;
		/** The middle of the player's head from the pivot, in the world's directions. Unset, the arm only grows shorter. */
		TOptional<FVector> Head;
	};

	/** The camera's place now. Params: what the search leaves out. */
	FVector Find(const UWorld& World, const FArm& Arm, const FCollisionQueryParams& Params, float DeltaSeconds);
	/** The middle of a body's head in the world. */
	static FVector GetHeadMiddle(const USkeletalMeshComponent& Body);
	/** The next place is found afresh, not from the last one. OpenBack: how far back the camera hangs until then. */
	void Forget(double OpenBack)
	{
		LastPivot.Reset();
		Back = OpenBack;
		bHeadTooNear = false;
	}

	/** How far behind the player the camera hangs (cm). */
	double GetBack() const { return Back; }
	/** How much of the picture's height a head takes so many cm ahead of the camera (1: all of it). */
	static double GetHeadShare(double Ahead);
	/** Whether the head would fill the picture: whoever draws it leaves the body out. */
	bool IsHeadTooNear() const { return bHeadTooNear; }

private:
	/** Something that stands in the way, from the pivot in the picture's directions (X ahead, Y right, Z up). */
	struct FWall
	{
		/** Away from its face, and where the ball touched it. */
		FVector Out = FVector::ZeroVector;
		FVector Touched = FVector::ZeroVector;
		/** So far along Out the middle of the ball stays that looks for room, and so far the camera itself, which may come nearer to what it looks away from. */
		double Ball = 0.0;
		double Eye = 0.0;
		/** Past its edges: on this side of one the way is free however far back. Zero where none was met. */
		FVector Past[2] = { FVector::ZeroVector, FVector::ZeroVector };

		bool IsBefore(const FVector& Place, bool bBall) const { return (Place | Out) >= (bBall ? Ball : Eye) - 0.1; }
		bool IsPassed(const FVector& Place) const
		{
			return (!Past[0].IsZero() && (Place | Past[0]) >= -0.1) || (!Past[1].IsZero() && (Place | Past[1]) >= -0.1);
		}
		/** A wall at the side is known from where it was touched on back; it may end before the place, as the door's jamb does. */
		bool IsBehind(const FVector& Place) const { return Out.X < 0.3 && Place.X > Touched.X + 1.0; }
		/** Two faces of one thing (a door's jamb and the wall it stands in): before either of them, a place is free of both. */
		bool IsCornerWith(const FWall& Other) const { return ((Other.Touched - Touched) | Out) < 0.5 && ((Touched - Other.Touched) | Other.Out) < 0.5 && (Out | Other.Out) < 0.9; }
	};
	using FWalls = TArray<FWall, TInlineAllocator<8>>;

	/** What a look round from one pivot found. */
	struct FFound
	{
		FWalls Walls;
		/** The best way back among them, and the furthest there is. */
		double Best = 0.0;
		double Furthest = 0.0;
		/** Where the ball was seen to have a free way to. */
		TOptional<FVector> Free;
	};

	/** One picture's search. */
	struct FSearch
	{
		const UWorld& World;
		const FCollisionQueryParams& Params;
		const FArm& Arm;
		FVector Pivot;
		/** The arm's end with room, and the head's middle, both in the picture's directions. */
		FVector Open;
		TOptional<FVector> Head;
		/** The pivot at the last picture, for the windows. */
		FVector CameFrom;
		bool bPanes = true;
	};

	void Look(const FSearch& Search, FFound& Found);
	/** Whether something stops the ball on its way from the pivot to a place, and what. */
	bool IsBlocked(const FSearch& Search, const FVector& To, FWall& Wall);
	/** What stopped the ball only reaches into its way near the player, far from the camera (the top of a low wall behind them): it hides nothing of them. */
	static bool OnlyBrushes(const FSearch& Search, const FVector& End, const FHitResult& Hit);
	/** Whether a place has room for the ball and sees the player's head past whatever the ball would brush on its way. */
	static bool SeesHeadFrom(const FSearch& Search, const FVector& End);
	static FWall WallAt(const FSearch& Search, const FHitResult& Hit);
	static void Add(FWalls& Walls, const FWall& Wall);

	/** As far aside as it hangs so far back. */
	static double WidestAt(const FSearch& Search, double Behind);
	/** The camera's place so far back; false where the walls leave none. Worth: how good the picture is from there. */
	static bool Stand(const FSearch& Search, const FWalls& Walls, double Behind, FVector& Place, double& Worth);
	static void Weigh(const FSearch& Search, FFound& Found);
	/** Whether one of the walls leaves a place free. bBall: for the ball, else for the camera. */
	static bool LetsStand(const FWalls& Walls, const FWall& Wall, const FVector& Place, bool bBall);
	/** Out of the walls it stands too near to. */
	static FVector KeepOff(const FWalls& Walls, FVector Place, bool bBall);
	/** The way back that will be left in a moment, as the player moves and the view turns. */
	double LookAhead(const FSearch& Search, const FFound& Now, float DeltaSeconds) const;
	/** The way back the last moment left at every time in it. */
	double LeastOfLate(double Now, float DeltaSeconds, bool bAfresh);
	/** Takes the way to another place aside or up in steps no longer than the eye follows. Head: its middle, Place: where the camera is to go (both from the pivot in the picture's directions). */
	void Slide(const FVector& Head, FVector& Place, float DeltaSeconds, bool bAfresh);
	/** The last word on it: where a wall takes the place away in one picture, the camera goes there no faster than the eye follows, for as long as it sees the head on its way. */
	void Soften(const FSearch& Search, const FVector& Head, FVector& Place, float DeltaSeconds) const;
	void NoteHead(const FVector& Head, const FVector& Place, float DeltaSeconds, bool bAfresh);
	/** Hidden the picture it comes too near, and shown again once it has been far enough for a moment: at the limit it would flicker. */
	void NoteTooNear(double Distance, double Hidden, double Drawn, float DeltaSeconds, bool bAfresh);
	/** How far beside and over the head a place is, as shares of its distance. */
	static FVector2D GetAcross(const FVector& Head, const FVector& Place);

	static constexpr int32 LateParts = 5;
	double Late[LateParts] = {};
	float LateAge = 0.f;

	double Back = 0.0;
	bool bHeadTooNear = false;
	float ClearFor = 0.f;
	/** The arm's whole length the last time, and how fast the camera is coming out (cm/s). */
	double LastWhole = 0.0;
	double OutSpeed = 0.0;
	/** Where it was to hang the last time, and what is left of the way there from another place: how far across the picture that moves the head, as a share of its distance. */
	FVector Wanted = FVector::ZeroVector;
	FVector2D Slides = FVector2D::ZeroVector;
	/** Where the last picture had it. */
	FVector2D Shown = FVector2D::ZeroVector;
	/** The head from the pivot in the world, without its quick turns: what the camera hangs by where it is near. */
	FVector SteadyHead = FVector::ZeroVector;

	TOptional<FVector> LastPivot;
	FQuat LastView = FQuat::Identity;
	/** The camera follows the player through a window: until it is through as well, no pane stops it (IronveilCollision::CameraPane). */
	bool bThroughWindow = false;
	bool bPaneMet = false;
};
