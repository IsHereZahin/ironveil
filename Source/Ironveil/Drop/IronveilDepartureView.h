#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

class AIronveilCharacter;
class UWorld;
struct FIronveilBoarder;
struct FMinimalViewInfo;

/** The shots between the call to board and the flight over the land. */
enum class EIronveilDepartureShot : uint8
{
	/** Without a cut: close behind the own running body, up the ramp and in over the heads, and round it as it sits down. */
	Aboard,
	/** Low beside the runway: the aircraft comes, passes and leaves the ground. */
	Runway,
	/** Along with it in the climb, from beside it round to behind it, into the cloud. */
	Climb,
};

/** What the camera shows at one moment. */
struct FIronveilDepartureFrame
{
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	/** Degrees, as cameras give it: across a 16:9 picture. */
	float FieldOfView = 90.f;
};

/** Somebody else on the apron, as the chasing lens has to mind them. */
struct FIronveilDepartureNeighbour
{
	FVector Feet = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
};

/** Who goes aboard after the own body. */
struct FIronveilDepartureCompany
{
	/** So many of them have a seat nearer the ramp. */
	int32 After = 0;
	/** The next one's foot is on the ramp so long after the own (s); as much as this when nobody follows. */
	double Gap = 1.0;
};

/** Where the camera stands from the call to board until the flight, by the clock alone (IronveilDeparture's seconds). */
namespace IronveilDepartureView
{
	EIronveilDepartureShot ShotAt(double Seconds);

	/** Still out on the tarmac, before the lens goes up to the ramp behind the body. */
	bool IsOnApron(const FIronveilBoarder& Boarder, double Seconds);

	/**
	 * The shot's picture at a time. Look: how far the viewer has turned their own view aside; Raised: how far the
	 * chase has risen over the heads round it, 0 low behind the body to 1 (Crowding).
	 */
	FIronveilDepartureFrame FrameAt(EIronveilDepartureShot Shot, const FIronveilBoarder& Boarder, const FIronveilDepartureCompany& Company, double Seconds, const FRotator& Look, double Raised);

	/** 0 with room round the low chasing lens and a free sight of the own body in the next moments, 1 with somebody in the way. */
	double Crowding(const FIronveilBoarder& Boarder, double Seconds, TConstArrayView<FIronveilDepartureNeighbour> Others);

	/** How much of the picture is cloud, 0 to 1: it closes over the climb, and is torn open over the land after Ends. */
	float CloudAt(double Seconds);
	/** How far off the cloud still is, falling as the view flies through it: what it is made of grows toward the edges. */
	float CloudDistanceAt(double Seconds);
}

/** Films one boarding player for one viewer: the way from the shoulder into the first shot, the cuts, the look round. */
class FIronveilDepartureCamera
{
public:
	/** There is a way aboard to film. */
	static bool CanFilm(const AIronveilCharacter& Watched);

	/**
	 * This frame's picture into Frame. Looking: the viewer's own control rotation; Before: what they saw last. Returns
	 * true when it does not follow from the last one, so that the renderer has to be told of a cut.
	 */
	bool Film(const AIronveilCharacter& Watched, const FRotator& Looking, float DeltaSeconds, const FIronveilDepartureFrame& Before, FIronveilDepartureFrame& Frame);

	/** How the eye follows from the sun into the hold and out again, for the picture just filmed. */
	void AdaptEye(FMinimalViewInfo& View) const;

	/** No boarding to film. Returns true when there was until now: the next picture is somewhere else. */
	bool End();

private:
	void Join(const AIronveilCharacter& Watched, const FVector& Feet, const FIronveilDepartureFrame& Before);
	/** The shot and the time to show now. Returns true at a cut. */
	bool Advance(const AIronveilCharacter& Watched, bool bJoins, float DeltaSeconds);
	/** The viewer's own look round, within its limits; it comes back by itself. */
	void TurnLook(const FRotator& Looking, float DeltaSeconds, bool bAfresh);
	static FIronveilDepartureCompany CompanyOf(const AIronveilCharacter& Watched);
	void FollowCrowd(const AIronveilCharacter& Watched, float DeltaSeconds);
	/** The first moments of the chase: round the body from where the view was to where it is going. */
	void BlendIn(const FVector& Feet, FIronveilDepartureFrame& Frame);

	TWeakObjectPtr<const AIronveilCharacter> Target;
	EIronveilDepartureShot Shot = EIronveilDepartureShot::Aboard;
	double ShotSeconds = 0.0;
	FIronveilDepartureCompany Company;
	/** The own foot is on the ramp or farther: in the aircraft's shade. */
	bool bInside = false;
	/** This is the last picture in the hold. */
	bool bLeavesHold = false;

	/** The view as it was when boarding began, its place taken from the feet; for how long that has been left; how far round the body the way from it leads. */
	FIronveilDepartureFrame JoinedFrom;
	double JoinedFor = 0.0;
	double JoinTurn = 0.0;

	FRotator LastLooking = FRotator::ZeroRotator;
	FRotator Look = FRotator::ZeroRotator;
	/** How long it has not been touched. */
	float LookRested = 0.f;

	double Raised = 0.0;
	double RaisedRate = 0.0;
};

/** The cloud over the end of the climb and the first moments over the land: the whole screen, under everything the HUD draws. */
class FIronveilDepartureCloud
{
public:
	/** Every frame. bFilming: somebody's way aboard is being filmed; the cloud is there for whoever saw that. */
	void Update(const UWorld& World, bool bFilming);
	void Clear();

private:
	struct FPicture;
	TSharedPtr<FPicture> Picture;
	bool bAhead = false;
	/** The opening's time as the cloud shows it: the clock's, followed evenly. */
	double Seconds = 0.0;
};
