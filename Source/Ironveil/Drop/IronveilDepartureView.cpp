#include "Drop/IronveilDepartureView.h"

#include "Camera/CameraTypes.h"
#include "Characters/IronveilCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Drop/IronveilDeparture.h"
#include "Engine/AssetManager.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameModes/IronveilGameState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"

namespace IronveilDepartureView
{
namespace
{
	// -- The chase.

	/** So far behind the body, farther at a run; beside it, on the side of the other file; over its feet. */
	constexpr double ChaseBehind = 200.0;
	constexpr double ChaseBehindRunning = 50.0;
	constexpr double ChaseAside = 72.0;
	constexpr double ChaseHeight = 108.0;
	/** It looks past the body at a point so far ahead and so high. */
	constexpr double ChaseLooksAhead = 650.0;
	constexpr double ChaseLooksUp = 165.0;
	constexpr double ChaseWide = 90.0;
	constexpr double ChaseWiderRunning = 6.0;
	/** The way ahead is taken from where the body will be so much later: its small turns do not swing the view. */
	constexpr double ChaseLeads = 0.9;
	/** The run is felt in the hand that holds the camera: three steps a second, so many cm. */
	constexpr double StepsPerSecond = 3.0;
	constexpr double StepRise = 2.6;
	/** What they run at (IronveilWaysAboard), and how far from the ramp's middle their two files go up it. */
	constexpr double ChaseFullRun = 760.0;
	constexpr double ChaseFileAt = 55.0;

	/** With people about to run into the lens or before it, it goes up over their heads and closer to the own body, and looks down on it. */
	constexpr double LiftBy = 135.0;
	constexpr double LiftComesCloser = 40.0;
	constexpr double LiftLooksDown = 70.0;
	/** Closer than the first of these to the lens, or to the line from it to the body, somebody is in the way; from the second on not. */
	const FVector2D RoomRound(45.0, 90.0);
	/** The same for whoever is within the picture's sides, where a head fills a third of it: these sides, as the cosine of the angle from its middle. */
	const FVector2D RoomBefore(110.0, 190.0);
	constexpr double PictureSides = 0.62;
	/** Whoever is this close to the own body does not hide it. */
	constexpr double ChaseBesideBody = 70.0;

	// -- The way in: on behind the body along the middle line, over the heads of those who go in with it.

	/** The chase becomes the way in from so long before the own foot is on the ramp until so long after (s): before the tail's edge. */
	const FVector2D EntersOver(-0.75, 0.15);
	/**
	 * So far behind the body, by how many seconds behind it the next one comes: whoever follows in the own file stays beside
	 * the lens, or behind it. Within these, and closer as the body stops.
	 */
	constexpr double InsideBehind = 36.0;
	constexpr double InsideBehindPerSecond = 250.0;
	const FVector2D InsideBehindWithin(76.0, 110.0);
	/** As much as this when nobody does. */
	constexpr double NobodyFollows = 1.0;
	constexpr double InsideBehindStopped = 72.0;
	constexpr double InsideStopsOver = 0.9;
	/** Over the floor under the lens: heads end at 180, and the tail's edge is 228 over the paving. On the ramp first, then in the hold. */
	const FVector2D InsideHeight(188.0, 200.0);
	const FVector2D InsidePitch(-9.0, -13.0);
	const FVector2D InsideWide(92.0, 88.0);
	/** The hold begins this far before and after the ramp's hinge; the bends of the floor are evened out over this. */
	constexpr double HoldBegins = 160.0;
	constexpr double FloorEvened = 70.0;
	/** A step is felt in full from this speed on (cm/s). */
	constexpr double FullStep = 400.0;

	// -- At the seat. The lens stands farther in, where nobody passes it any more, and looks back at the body and the ramp behind it.

	/** Beside its seat the body turns for so long before it sits down (IronveilDeparture): from there on it is seen as it does. */
	constexpr double TurnsBeforeSitting = 0.55;
	/**
	 * The whole of it at first: from the seat along the hold, across the middle, over the floor. They sit down from the front on,
	 * two seats of a wall 0.3 s apart: this far in everybody is off the aisle by then, and their heads are clear of the lens.
	 */
	constexpr double SeeAlong = 200.0;
	constexpr double SeeAside = 20.0;
	constexpr double SeeHeight = 160.0;
	constexpr double SeeWide = 90.0;
	/** Once it sits the lens comes closer, in this time from its standing there (s). */
	const FVector2D WatchComes(1.7, 4.2);
	/**
	 * Then it creeps on, from the first of each pair to the second as the view leaves: so close that whoever sits next to the body
	 * farther in is beside the picture, not before it, and looking down enough for its hands and belt. Never into the front wall.
	 */
	const FVector2D WatchAlong(80.0, 68.0);
	const FVector2D WatchAside(24.0, 32.0);
	const FVector2D WatchHeight(145.0, 137.0);
	const FVector2D WatchPitch(-16.0, -14.0);
	const FVector2D WatchWide(76.0, 70.0);
	constexpr double WatchFarthest = 585.0;
	/** The body has one side of the picture, the hold the other: so far off the middle at first, and close by (degrees). */
	const FVector2D WatchGives(7.0, 17.0);
	/** A late comer sits by the ramp from the first, and everybody walks past: until the aisle is clear the lens is over their heads. */
	constexpr double WatchOverHeads = 200.0;
	/** So long after the ramp has begun to rise, and after it is shut, nobody walks along the hold any more. */
	constexpr double AisleClearsAfter = 0.5;
	/** The body's middle over its feet, and how far behind the seat's edge it is once seated. */
	constexpr double BodyMiddle = 98.0;
	constexpr double SeatedBack = 18.0;
	/** As the aircraft pulls away the hand is left behind: so far toward the tail (cm), and looking down (degrees). */
	constexpr double PullTakes = 10.0;
	constexpr double PullDips = 1.2;
	constexpr double FullPull = 485.0;

	// -- Beside the strip.

	/**
	 * In the bunker's space: on the strip's left, a few steps before the place where the wheels leave the ground. So close to
	 * the paving that this and not the grass fills the foreground, and a few metres clear of the wing that goes by over it.
	 */
	const FVector2D OperatorAt(27000.0, -1850.0);
	constexpr double OperatorHeight = 250.0;
	/** The lens keeps so much round the aircraft's middle in the picture (cm to each side), within these fields of view. */
	constexpr double OperatorFrames = 1900.0;
	constexpr double OperatorWidest = 84.0;
	constexpr double OperatorLongest = 12.0;
	/** At first it creeps closer, from here and for this long. */
	constexpr double OperatorBegins = 16.0;
	constexpr double OperatorCreeps = 3.5;
	/** The hand is this far behind the aircraft (s), and holds a little over its middle (cm). */
	constexpr double OperatorLags = 0.08;
	constexpr double OperatorLooksOver = 90.0;
	/** The ground shakes within about this distance (cm). */
	constexpr double GroundShakes = 2600.0;
	/** The haze through it: this share of the map's at a lens so long, all of it at one so wide (degrees). Set again only for a change that can be seen. */
	constexpr float LongLensHaze = 0.33f;
	const FVector2f HazeLens(16.f, 50.f);
	constexpr float HazeStep = 0.04f;

	// -- In the climb. It ends exactly as the view of the flight over the land begins (AIronveilCharacter::UpdateDropView), so
	// that the aircraft stands in the same place of the picture when the cloud opens.

	/** Round from before its left wing to its tail (degrees from its nose), and from a little under it to over it. */
	constexpr double ClimbFromSide = 72.0;
	constexpr double ClimbToTail = 180.0;
	constexpr double ClimbLooksUp = 5.0;
	constexpr double ClimbLooksDown = -22.0;
	constexpr double ClimbNear = 2400.0;
	constexpr double ClimbFar = 3000.0;
	constexpr double ClimbLong = 74.0;
	constexpr double ClimbWide = 90.0;
	/** The way round is done this long after the cloud has begun to close. */
	constexpr double ClimbSettles = 0.7;

	// -- One viewer's film of it.

	/** From the view the viewer had into the chase. */
	constexpr double JoinSeconds = 0.7;
	/** The middle of that turn is over the body's chest; the farther round it goes, the more it rises on the way, over whoever stands there. */
	constexpr double JoinPivot = 130.0;
	constexpr double JoinRises = 80.0;
	/** A view farther off than this was another picture altogether. */
	constexpr double JoinWithin = 1200.0;
	/** How far the viewer may turn their head (degrees). */
	constexpr double LookAside = 35.0;
	constexpr double LookUpDown = 15.0;
	/** Left alone for this long, it comes back by itself: more and more over the second of these, then by its half in the third (s). */
	constexpr float LookRests = 0.5f;
	constexpr float LookLetsGoOver = 0.8f;
	constexpr float LookHalves = 0.4f;
	/** How long the lens takes over somebody's head, and down again (s). */
	constexpr float LiftSeconds = 0.22f;
	constexpr float LowerSeconds = 0.57f;
	/** The server's clock is set right by a little now and then: the film never runs back for less than this (s). */
	constexpr double ClockSetsBack = 0.5;

	// -- The eye: the stops a second and the brightness (EV100) of the post-process settings.

	/** It is used to the dark of the hold within a second or two: at its own pace the whole way in lay in the dark. */
	constexpr float EyeOpens = 2.5f;
	/** What it meets beside the strip, worked out from the first two pictures there in the film of 2026-12-28: 1.7 stops less than the airfield's. */
	const FVector2f OutsideBrightness(-0.9f, -0.75f);

	// -- The cloud.

	/** Made by the IronveilItems commandlet beside the drop's other looks; without it the picture goes white evenly. */
	const TCHAR* const CloudLook = TEXT("/Game/Items/Sheets/M_DepartureCloud.M_DepartureCloud");
	const FLinearColor CloudColor(0.86f, 0.91f, 0.95f);
	/** In the viewport the interface's widgets lie from 10 on (UGameViewportSubsystem). */
	constexpr int32 UnderTheHud = 0;
	/**
	 * Its first wisps come at the picture's edges well before the climb is in it, and it is shut a quarter of a second before
	 * the view goes over the land: closing within a few pictures it read as a flash (review of the opening, round 1).
	 * The land's return holds up two pictures for about a tenth of a second each (measured on the PC, 2026-12-25): the
	 * flight over it has CloudStays to begin unseen.
	 */
	constexpr double CloudBegins = IronveilDropClock::CloudFrom - 0.9;
	constexpr double CloudShut = IronveilDropClock::Ends - 0.28;
	/** It closes at an even pace but for this share of it, which starts and ends softly. */
	constexpr double CloudSoftly = 0.35;
	constexpr double CloudGone = IronveilDropClock::Ends + IronveilDropClock::CloudStays + IronveilDropClock::CloudOpens;
	/** It moves by a time of its own, by no more than this from one picture to the next, and catches up at this pace: one that takes long does not make it jump. */
	constexpr double CloudLongestStep = 0.05;
	constexpr double CloudCatchesUp = 1.2;
	/** So far from the clock it was not shown before, and begins with it. */
	constexpr double CloudLetsGo = 1.0;
	/** How far off it is at first, and what is left of that in the end. */
	constexpr double CloudFarOff = 3.2;
	constexpr double CloudNearer = 0.16;
	/** Before its time it is drawn this small in the picture's corner, and clear: the first drawing makes its shaders ready, which can take a second. */
	constexpr float CloudUnseen = 0.005f;

	/** An unsteady hand: never the same twice in the scene, -1 to 1. */
	double Unrest(double Time, double Period, double Phase)
	{
		return 0.6 * FMath::Sin(UE_DOUBLE_TWO_PI * (Time / Period + Phase)) + 0.4 * FMath::Sin(UE_DOUBLE_TWO_PI * (Time / (Period * 0.43) + Phase * 2.7));
	}

	/** Even seats, and the file to them, are on the left. */
	double SideOf(const FIronveilBoarder& Boarder) { return Boarder.Seat % 2 == 0 ? -1.0 : 1.0; }

	/** The opening's seconds, within what this film shows. */
	double ClockOf(const AIronveilCharacter& Watched)
	{
		const AIronveilGameState* const State = Watched.GetWorld()->GetGameState<AIronveilGameState>();
		return FMath::Clamp(State->GetDepartureSeconds(), IronveilDropClock::BoardingFrom, IronveilDropClock::Ends);
	}

	/** By the capsule itself: aboard it collides with nothing, and a body without collision answers that it has no height. */
	FVector FeetOf(const AIronveilCharacter& Character) { return Character.GetActorLocation() - FVector(0.0, 0.0, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()); }

	/** The body and its way, as the chase needs them. */
	struct FChased
	{
		/** The feet, the ramp's edge evened out under them. */
		FVector Base = FVector::ZeroVector;
		FVector Ahead = FVector::ForwardVector;
		FVector Right = FVector::RightVector;
		/** 0 standing to 1 at a run. */
		double Running = 0.0;
	};

	/** Where the ramp of the standing aircraft meets the ground on this body's side. */
	FVector RampFootOf(const FIronveilWayAboard& Way)
	{
		return IronveilDeparture::AircraftOnStand(Way.GetDeparture().Site).TransformPositionNoScale(FVector(IronveilDeparture::GetRampFoot(), ChaseFileAt * SideOf(Way.GetBoarder()), 0.0));
	}

	FChased Chase(const FIronveilWayAboard& Way, double Seconds)
	{
		constexpr double Step = 0.2;
		// The way to the ramp counts as much as so many cm of their own: it leads before they set off.
		constexpr double RampWeighs = 60.0;
		// Where they turn to in the hold is no business of this shot.
		const double Until = Way.GetRampAt() + 1.0;
		const auto FeetAt = [&Way, Until](double Time) { return Way.At(FMath::Min(Time, Until)).Feet; };
		const FVector Feet = FeetAt(Seconds);
		const FVector Behind = FeetAt(Seconds - Step);
		const FVector Next = FeetAt(Seconds + Step);
		const FVector ToRamp = (RampFootOf(Way) - Feet).GetSafeNormal2D(1.0, FRotator(0.0, Way.GetDeparture().Site.Yaw, 0.0).Vector());

		FChased Chased;
		Chased.Base = FVector(Feet.X, Feet.Y, (Behind.Z + Feet.Z + Next.Z) / 3.0);
		Chased.Ahead = (FeetAt(Seconds + ChaseLeads) - Feet + ToRamp * RampWeighs).GetSafeNormal2D(UE_SMALL_NUMBER, ToRamp);
		Chased.Right = FVector(-Chased.Ahead.Y, Chased.Ahead.X, 0.0);
		Chased.Running = FMath::Min(FVector::Dist2D(Behind, Next) / (2.0 * Step) / ChaseFullRun, 1.0);
		return Chased;
	}

	FVector ChaseFrom(const FChased& Chased, double Side, double Raised)
	{
		return Chased.Base - Chased.Ahead * (ChaseBehind + ChaseBehindRunning * Chased.Running - LiftComesCloser * Raised) + Chased.Right * (Side * ChaseAside) + FVector(0.0, 0.0, ChaseHeight + Raised * LiftBy);
	}

	/** Three steps a second come up through the hand (cm). */
	double StepsAt(double Seconds, double Share) { return Share * StepRise * (FMath::Abs(FMath::Sin(UE_DOUBLE_PI * StepsPerSecond * Seconds)) - 0.5); }

	FIronveilDepartureFrame FilmRun(const FIronveilWayAboard& Way, double Seconds, const FRotator& Look, double Raised)
	{
		const FChased Chased = Chase(Way, Seconds);
		const double Inner = -SideOf(Way.GetBoarder());
		FIronveilDepartureFrame Frame;
		Frame.Location = ChaseFrom(Chased, Inner, Raised) + FVector(0.0, 0.0, StepsAt(Seconds, Chased.Running));
		const FVector Aim = Chased.Base + Chased.Ahead * ChaseLooksAhead + Chased.Right * (Inner * ChaseAside * 0.9) + FVector(0.0, 0.0, ChaseLooksUp - LiftLooksDown * Raised);
		const double Hand = 0.35 + 0.65 * Chased.Running;
		Frame.Rotation = (Aim - Frame.Location).Rotation() + Look
			+ FRotator(0.5 * Unrest(Seconds, 1.3, 0.1), 0.6 * Unrest(Seconds, 1.7, 0.4), 0.7 * Unrest(Seconds, 1.34, 0.8)) * Hand;
		Frame.FieldOfView = static_cast<float>(ChaseWide + ChaseWiderRunning * Chased.Running);
		return Frame;
	}

	double Within(const FVector2D& Range, double Share) { return FMath::Lerp(Range.X, Range.Y, Share); }

	/** The floor under a place along the aircraft, in its own space: paving, ramp, hold, their bends evened out. */
	double FloorUnder(double Along, double RampDegrees)
	{
		const double Rise = FMath::Tan(FMath::DegreesToRadians(RampDegrees));
		double Sum = 0.0;
		for (const double Off : { -1.0, -0.5, 0.0, 0.5, 1.0 })
		{
			const double Behind = FMath::Max(IronveilDeparture::RampHinge - Along - FloorEvened * Off, 0.0);
			Sum += FMath::Clamp(IronveilDeparture::FloorHeight - Behind * Rise, -IronveilDeparture::StandsAt, IronveilDeparture::FloorHeight);
		}
		return Sum / 5.0;
	}

	/** A place and a view in the aircraft's own space: x ahead, the ramp behind. */
	struct FInsideView
	{
		FVector From = FVector::ZeroVector;
		double Pitch = 0.0;
		double Yaw = 0.0;
		double Wide = 0.0;
	};

	/** On the way to the seat. StoodFor: how long the body has stood beside it, below 0 before. */
	FInsideView FollowIn(const FVector& Feet, double RampDegrees, double Gap, double StoodFor)
	{
		const double Walking = FMath::Clamp(InsideBehind + InsideBehindPerSecond * Gap, InsideBehindWithin.X, InsideBehindWithin.Y);
		const double Along = Feet.X - FMath::Lerp(Walking, InsideBehindStopped, FMath::SmoothStep(-InsideStopsOver, 0.0, StoodFor));
		const double Indoors = FMath::SmoothStep(IronveilDeparture::RampHinge - HoldBegins, IronveilDeparture::RampHinge + HoldBegins, Feet.X);
		FInsideView View;
		View.From = FVector(Along, 0.0, FloorUnder(Along, RampDegrees) + Within(InsideHeight, Indoors));
		View.Pitch = Within(InsidePitch, Indoors);
		View.Wide = Within(InsideWide, Indoors);
		return View;
	}

	/** From farther in along the hold: how the body turns, bends and sits down, and then closer with all the others beside it. */
	FInsideView WatchSeat(const FIronveilWayAboard& Seated, const FVector& Feet, double Sitting, double StoodFor, double Seconds)
	{
		const FIronveilDeparture& Departure = Seated.GetDeparture();
		const int32 Seat = Seated.GetBoarder().Seat;
		const double Side = SideOf(Seated.GetBoarder());
		const double Comes = FMath::SmoothStep(WatchComes.X, WatchComes.Y, StoodFor);
		const double Creeps = FMath::SmoothStep(WatchComes.Y, StoodFor + IronveilDropClock::SeenFromStrip + 1.0 - Seconds, StoodFor);
		const double Over = Seated.GetBoarder().IsLate() ? 1.0 - FMath::SmoothStep(Departure.RampCloses + AisleClearsAfter, Departure.GetRampShut() + AisleClearsAfter, Seconds) : 0.0;
		const double Along = FMath::Lerp(SeeAlong, Within(WatchAlong, Creeps), Comes);
		const double Height = FMath::Lerp(FMath::Lerp(SeeHeight, Within(WatchHeight, Creeps), Comes), WatchOverHeads, Over);

		FInsideView View;
		View.From = FVector(FMath::Min(IronveilDeparture::SeatInAircraft(Seat).GetLocation().X + Along, WatchFarthest), -Side * FMath::Lerp(SeeAside, Within(WatchAside, Creeps), Comes) * (1.0 - Over),
			IronveilDeparture::FloorHeight + Height);
		const FRotator ToBody = (Feet + FVector(0.0, Side * SeatedBack * Sitting, BodyMiddle) - View.From).Rotation();
		// On its own side of the picture, the rows and the ramp behind it on the other.
		View.Yaw = ToBody.Yaw + Side * FMath::Lerp(WatchGives.X, WatchGives.Y, Comes);
		View.Pitch = FMath::Lerp(ToBody.Pitch, Within(WatchPitch, Creeps), Comes * (1.0 - Over));
		View.Wide = FMath::Lerp(SeeWide, Within(WatchWide, Creeps), Comes);
		return View;
	}

	/** A hand in the hold: it breathes, and the engines are in everything it holds on to; it is left behind as the aircraft pulls away. Ease: 0 to 1. */
	FIronveilDepartureFrame FilmFrom(const FInsideView& View, const FIronveilDeparture& Departure, const FIronveilAirPose& Aircraft, double Seconds, double Steps, double Ease, const FRotator& Look)
	{
		constexpr double Step = 0.1;
		const double Gained = Seconds > IronveilDropClock::RunBegins ? (Aircraft.Speed - IronveilDeparture::AircraftAt(Departure, Seconds - Step).Speed) / Step : 0.0;
		const double Pull = FMath::Clamp(Gained / FullPull, 0.0, 1.0);
		const double Shaken = 0.10 + 0.50 * Aircraft.Throttle + 0.35 * FMath::Min(Aircraft.Speed / 3000.0, 1.0);
		const FVector From = View.From + FVector(1.4 * Unrest(Seconds, 3.1, 0.2), 1.6 * Unrest(Seconds, 2.6, 0.5), 1.2 * Unrest(Seconds, 2.2, 0.9)) * Ease
			+ FVector(Unrest(Seconds, 0.19, 0.1), Unrest(Seconds, 0.17, 0.6), Unrest(Seconds, 0.143, 0.3)) * (0.45 * Shaken) + FVector(-PullTakes * Pull, 0.0, Steps);
		const FRotator Turn(View.Pitch + 0.6 * Unrest(Seconds, 2.9, 0.3) + 0.26 * Shaken * Unrest(Seconds, 0.157, 0.2) - PullDips * Pull + Look.Pitch,
			View.Yaw + 0.8 * Unrest(Seconds, 3.7, 0.7) + 0.20 * Shaken * Unrest(Seconds, 0.183, 0.8) + Look.Yaw, 0.0);

		FIronveilDepartureFrame Frame;
		Frame.Location = Aircraft.Place.TransformPositionNoScale(From);
		Frame.Rotation = (Aircraft.Place.GetRotation() * Turn.Quaternion()).Rotator();
		Frame.FieldOfView = static_cast<float>(View.Wide);
		return Frame;
	}

	FIronveilDepartureFrame FilmWayIn(const FIronveilWayAboard& Way, double Gap, double Seconds, const FRotator& Look)
	{
		constexpr double Ease = 0.4;
		const FIronveilAirPose Aircraft = IronveilDeparture::AircraftAt(Way.GetDeparture(), Seconds);
		const FIronveilBoarderPose Body = Way.At(Seconds);
		const FInsideView View = FollowIn(Aircraft.Place.InverseTransformPositionNoScale(Body.Feet), Aircraft.Ramp, Gap, TurnsBeforeSitting - Body.SitsIn);
		return FilmFrom(View, Way.GetDeparture(), Aircraft, Seconds, StepsAt(Seconds, FMath::Min(Body.Velocity.Size() / FullStep, 1.0)), Ease, Look);
	}

	FIronveilDepartureFrame FilmSeat(const FIronveilWayAboard& Way, double Seconds, const FRotator& Look)
	{
		const FIronveilAirPose Aircraft = IronveilDeparture::AircraftAt(Way.GetDeparture(), Seconds);
		const FIronveilBoarderPose Body = Way.At(Seconds);
		const FInsideView View = WatchSeat(Way, Aircraft.Place.InverseTransformPositionNoScale(Body.Feet), Body.Sitting, TurnsBeforeSitting - Body.SitsIn, Seconds);
		return FilmFrom(View, Way.GetDeparture(), Aircraft, Seconds, 0.0, 1.0, Look);
	}

	/** Without a break from behind the running body up the ramp, and in over their heads as far as its seat. */
	FIronveilDepartureFrame FilmAboard(const FIronveilWayAboard& Way, double Gap, double Seconds, const FRotator& Look, double Raised)
	{
		const double Enters = FMath::SmoothStep(EntersOver.X, EntersOver.Y, Seconds - Way.GetRampAt());
		if (Enters <= 0.0)
		{
			return FilmRun(Way, Seconds, Look, Raised);
		}
		FIronveilDepartureFrame Frame = FilmWayIn(Way, Gap, Seconds, Look);
		if (Enters < 1.0)
		{
			const FIronveilDepartureFrame Run = FilmRun(Way, Seconds, Look, Raised);
			Frame.Location = FMath::Lerp(Run.Location, Frame.Location, Enters);
			Frame.Rotation = Run.Rotation + (Frame.Rotation - Run.Rotation).GetNormalized() * Enters;
			Frame.FieldOfView = FMath::Lerp(Run.FieldOfView, Frame.FieldOfView, static_cast<float>(Enters));
		}
		return Frame;
	}

	FIronveilDepartureFrame FilmStrip(const FIronveilDeparture& Departure, double Seconds)
	{
		const FVector From = Departure.Site.ToWorld(OperatorAt, OperatorHeight);
		const auto MiddleAt = [&Departure](double Time) { return IronveilDeparture::AircraftAt(Departure, Time).Place.GetLocation(); };
		const FVector Now = MiddleAt(Seconds);
		const FVector Seen = (Now + MiddleAt(Seconds - OperatorLags) + MiddleAt(Seconds - 2.0 * OperatorLags)) / 3.0;
		const double Distance = FVector::Dist(Now, From);
		const double Longest = FMath::Lerp(OperatorBegins, OperatorLongest, FMath::SmoothStep(IronveilDropClock::SeenFromStrip, IronveilDropClock::SeenFromStrip + OperatorCreeps, Seconds));
		const double FieldOfView = FMath::Clamp(2.0 * FMath::RadiansToDegrees(FMath::Atan(OperatorFrames / Distance)), Longest, OperatorWidest);
		const double Shaken = IronveilDeparture::AircraftAt(Departure, Seconds).Throttle / (1.0 + FMath::Square(Distance / GroundShakes));
		// A long lens shows every tremble larger, so the hand is steadier with it.
		const double Hand = FieldOfView / 60.0;

		FIronveilDepartureFrame Frame;
		Frame.Location = From + FVector(0.0, 0.0, 2.0 * Shaken * Unrest(Seconds, 0.14, 0.3));
		Frame.Rotation = (Seen + FVector(0.0, 0.0, OperatorLooksOver) - From).Rotation()
			+ FRotator(0.7 * Hand * Unrest(Seconds, 2.3, 0.2) + 0.5 * Shaken * Unrest(Seconds, 0.16, 0.1), 0.8 * Hand * Unrest(Seconds, 2.9, 0.6) + 0.35 * Shaken * Unrest(Seconds, 0.19, 0.5),
				0.5 * Unrest(Seconds, 3.9, 0.4) + 0.45 * Shaken * Unrest(Seconds, 0.23, 0.9));
		Frame.FieldOfView = static_cast<float>(FieldOfView);
		return Frame;
	}

	FIronveilDepartureFrame FilmClimb(const FIronveilDeparture& Departure, double Seconds)
	{
		const FTransform Aircraft = IronveilDeparture::AircraftAt(Departure, Seconds).Place;
		constexpr double Settled = IronveilDropClock::CloudFrom + ClimbSettles;
		const double Round = FMath::SmoothStep(IronveilDropClock::SeenFromAir - 0.9, Settled, Seconds);
		const double Above = FMath::SmoothStep(IronveilDropClock::SeenFromAir + 0.5, Settled, Seconds);
		const FRotator View(FMath::Lerp(ClimbLooksUp, ClimbLooksDown, Above), Aircraft.Rotator().Yaw - FMath::Lerp(ClimbFromSide, ClimbToTail, Round) + 180.0, 0.0);

		FIronveilDepartureFrame Frame;
		Frame.Location = Aircraft.GetLocation() - View.Vector() * FMath::Lerp(ClimbNear, ClimbFar, Round);
		// At first it is left some air over its back, where the wing is.
		Frame.Rotation = View + FRotator(0.35 * Unrest(Seconds, 2.7, 0.2) - 3.0 * (1.0 - Round), 0.4 * Unrest(Seconds, 3.3, 0.5), 1.2 * (1.0 - Round) * Unrest(Seconds, 3.9, 0.1));
		Frame.FieldOfView = static_cast<float>(FMath::Lerp(ClimbLong, ClimbWide, Round));
		return Frame;
	}
}
}

EIronveilDepartureShot IronveilDepartureView::ShotAt(const FIronveilWayAboard& Way, double Seconds)
{
	if (Seconds >= IronveilDropClock::SeenFromAir)
	{
		return EIronveilDepartureShot::Climb;
	}
	if (Seconds >= IronveilDropClock::SeenFromStrip)
	{
		return EIronveilDepartureShot::Strip;
	}
	return Seconds >= Way.GetSitsAt() - TurnsBeforeSitting ? EIronveilDepartureShot::Seat : EIronveilDepartureShot::Aboard;
}

bool IronveilDepartureView::IsOnApron(const FIronveilWayAboard& Way, double Seconds)
{
	return !Way.GetBoarder().IsLate() && Seconds < Way.GetRampAt() + EntersOver.X;
}

FIronveilDepartureFrame IronveilDepartureView::FrameAt(EIronveilDepartureShot Shot, const FIronveilWayAboard& Way, double Gap, double Seconds, const FRotator& Look, double Raised)
{
	switch (Shot)
	{
	case EIronveilDepartureShot::Aboard: return FilmAboard(Way, Gap, Seconds, Look, Raised);
	case EIronveilDepartureShot::Seat:   return FilmSeat(Way, Seconds, Look);
	case EIronveilDepartureShot::Strip:  return FilmStrip(Way.GetDeparture(), Seconds);
	default:                             return FilmClimb(Way.GetDeparture(), Seconds);
	}
}

double IronveilDepartureView::Crowding(const FIronveilWayAboard& Way, double Seconds, TConstArrayView<FIronveilDepartureNeighbour> Others)
{
	constexpr double Step = 0.05;
	const double Inner = -SideOf(Way.GetBoarder());
	const FChased Chased = Chase(Way, Seconds);
	const FVector2D Lens(ChaseFrom(Chased, Inner, 0.0));
	const FVector2D Moves = (FVector2D(ChaseFrom(Chase(Way, Seconds + Step), Inner, 0.0)) - Lens) / Step;
	const FVector2D ToBody = FVector2D(Chased.Base) - Lens;
	const double Reach = FMath::Max(ToBody.Size(), 1.0);
	const FVector2D Sight = ToBody / Reach;
	const FVector2D Looks(Chased.Ahead);
	double Nearest = RoomRound.Y;
	double NearestBefore = RoomBefore.Y;
	for (const FIronveilDepartureNeighbour& Other : Others)
	{
		for (const double Ahead : { 0.0, 0.2, 0.4 })
		{
			const FVector2D At = FVector2D(Other.Feet) - Lens + (FVector2D(Other.Velocity) - Moves) * Ahead;
			const double Along = FMath::Clamp(At | Sight, 0.0, FMath::Max(Reach - ChaseBesideBody, 0.0));
			Nearest = FMath::Min(Nearest, FVector2D::Distance(At, Sight * Along));
			const double Off = At.Size();
			NearestBefore = (At | Looks) > Off * PictureSides ? FMath::Min(NearestBefore, Off) : NearestBefore;
		}
	}
	return 1.0 - FMath::Min(FMath::SmoothStep(RoomRound.X, RoomRound.Y, Nearest), FMath::SmoothStep(RoomBefore.X, RoomBefore.Y, NearestBefore));
}

float IronveilDepartureView::CloudAt(double Seconds)
{
	const double Closing = FMath::Clamp((Seconds - CloudBegins) / (CloudShut - CloudBegins), 0.0, 1.0);
	const double Opening = FMath::Clamp((Seconds - IronveilDropClock::Ends - IronveilDropClock::CloudStays) / IronveilDropClock::CloudOpens, 0.0, 1.0);
	return static_cast<float>(FMath::Min(FMath::Lerp(Closing, FMath::SmoothStep(0.0, 1.0, Closing), CloudSoftly), 1.0 - Opening));
}

float IronveilDepartureView::CloudDistanceAt(double Seconds)
{
	const double Through = FMath::Clamp((Seconds - CloudBegins) / (CloudGone - CloudBegins), 0.0, 1.0);
	return static_cast<float>(CloudFarOff * FMath::Pow(CloudNearer, Through));
}

bool FIronveilDepartureCamera::CanFilm(const AIronveilCharacter& Watched)
{
	const AIronveilGameState* State = Watched.GetWorld()->GetGameState<AIronveilGameState>();
	return Watched.GetDropStage() == EIronveilDropStage::Boarding && Watched.GetBoarder().IsSet() && State && State->GetDeparture().IsSet();
}

bool FIronveilDepartureCamera::Film(const AIronveilCharacter& Watched, const FRotator& Looking, float DeltaSeconds, const FIronveilDepartureFrame& Before, FIronveilDepartureFrame& Frame)
{
	const FIronveilDeparture& Departure = Watched.GetWorld()->GetGameState<AIronveilGameState>()->GetDeparture();
	const FVector Feet = IronveilDepartureView::FeetOf(Watched);
	const bool bJoins = Target.Get() != &Watched;
	if (bJoins || Way->GetDeparture().RampCloses != Departure.RampCloses)
	{
		Way.Emplace(Departure, Watched.GetBoarder());
	}
	if (bJoins)
	{
		Join(Watched, Feet, Before);
	}
	const EIronveilDepartureShot Last = Shot;
	const bool bCut = Advance(Watched, bJoins, DeltaSeconds);
	TurnLook(Looking, DeltaSeconds, bJoins || Shot != Last);

	const bool bOnApron = IronveilDepartureView::IsOnApron(*Way, ShotSeconds);
	bInside = Shot == EIronveilDepartureShot::Seat || (Shot == EIronveilDepartureShot::Aboard && ShotSeconds >= Way->GetRampAt());
	if (Shot == EIronveilDepartureShot::Aboard && !bInside)
	{
		FollowCrowd(Watched, DeltaSeconds);
	}
	if (bJoins || bOnApron)
	{
		// Not after that: somebody who leaves the match must not move the lens.
		Gap = GapBehind(Watched);
	}
	Frame = IronveilDepartureView::FrameAt(Shot, *Way, Gap, ShotSeconds, Look, Raised);
	if (Shot == EIronveilDepartureShot::Aboard && JoinedFor < IronveilDepartureView::JoinSeconds)
	{
		BlendIn(Feet, Frame);
	}
	return bCut;
}

void FIronveilDepartureCamera::AdaptEye(FMinimalViewInfo& View) const
{
	if (!bInside)
	{
		return;
	}
	FPostProcessSettings& Eye = View.PostProcessSettings;
	View.PostProcessBlendWeight = 1.f;
	Eye.bOverride_AutoExposureSpeedDown = true;
	Eye.AutoExposureSpeedDown = IronveilDepartureView::EyeOpens;
	if (bLeavesHold)
	{
		// The next picture is drawn with what this one leaves behind.
		Eye.bOverride_AutoExposureMinBrightness = true;
		Eye.AutoExposureMinBrightness = IronveilDepartureView::OutsideBrightness.X;
		Eye.bOverride_AutoExposureMaxBrightness = true;
		Eye.AutoExposureMaxBrightness = IronveilDepartureView::OutsideBrightness.Y;
	}
}

bool FIronveilDepartureCamera::End()
{
	const bool bWasFilming = Target.IsValid();
	Target.Reset();
	return bWasFilming;
}

void FIronveilDepartureCamera::Join(const AIronveilCharacter& Watched, const FVector& Feet, const FIronveilDepartureFrame& Before)
{
	const bool bFromAnother = Target.IsValid();
	Target = &Watched;
	Raised = 0.0;
	RaisedRate = 0.0;
	JoinedFrom = Before;
	JoinedFrom.Location -= Feet;
	JoinTurn = 0.0;
	// Seen from the first only when they are up the ramp already, or coming from somewhere else, there is no way from there into the shot.
	const bool bFromBeside = !bFromAnother && JoinedFrom.Location.SizeSquared() < FMath::Square(IronveilDepartureView::JoinWithin);
	JoinedFor = bFromBeside && IronveilDepartureView::IsOnApron(*Way, IronveilDepartureView::ClockOf(Watched)) ? 0.0 : IronveilDepartureView::JoinSeconds;
}

bool FIronveilDepartureCamera::Advance(const AIronveilCharacter& Watched, bool bJoins, float DeltaSeconds)
{
	const double Clock = IronveilDepartureView::ClockOf(Watched);
	const bool bSetBack = !bJoins && Clock < ShotSeconds && ShotSeconds - Clock < IronveilDepartureView::ClockSetsBack;
	const double Seconds = bSetBack ? ShotSeconds : Clock;
	EIronveilDepartureShot Now = IronveilDepartureView::ShotAt(*Way, Seconds);
	// On phones a picture is drawn with the exposure the one before it measured: straight out of the dark hold the strip was
	// washed out for one. So the hold is left a picture late there, and its last one tells the eye what comes (AdaptEye).
	const bool bEyeIsLate = Watched.GetWorld()->GetFeatureLevel() < ERHIFeatureLevel::SM5;
	bLeavesHold = bEyeIsLate && !bJoins && !bLeavesHold && Shot < EIronveilDepartureShot::Strip && Now == EIronveilDepartureShot::Strip;
	Now = bLeavesHold ? Shot : Now;
	const bool bNewShot = bJoins ? JoinedFor >= IronveilDepartureView::JoinSeconds : Now != Shot;
	Shot = Now;
	ShotSeconds = Seconds;
	JoinedFor += DeltaSeconds;
	return bNewShot;
}

void FIronveilDepartureCamera::TurnLook(const FRotator& Looking, float DeltaSeconds, bool bAfresh)
{
	const FRotator Turned = bAfresh ? FRotator::ZeroRotator : (Looking - LastLooking).GetNormalized();
	LastLooking = Looking;
	Look = bAfresh ? FRotator::ZeroRotator : FRotator(FMath::Clamp(Look.Pitch + Turned.Pitch, -IronveilDepartureView::LookUpDown, IronveilDepartureView::LookUpDown),
		FMath::Clamp(Look.Yaw + Turned.Yaw, -IronveilDepartureView::LookAside, IronveilDepartureView::LookAside), 0.0);
	LookRested = Turned.IsNearlyZero(0.01) ? LookRested + DeltaSeconds : 0.f;
	const float LetsGo = FMath::SmoothStep(IronveilDepartureView::LookRests, IronveilDepartureView::LookRests + IronveilDepartureView::LookLetsGoOver, LookRested);
	Look *= FMath::Pow(0.5f, DeltaSeconds * LetsGo / IronveilDepartureView::LookHalves);
}

double FIronveilDepartureCamera::GapBehind(const AIronveilCharacter& Watched)
{
	const FIronveilBoarder& Own = Watched.GetBoarder();
	double Gap = IronveilDepartureView::NobodyFollows;
	for (TActorIterator<AIronveilCharacter> It(Watched.GetWorld()); It; ++It)
	{
		const FIronveilBoarder& Theirs = It->GetBoarder();
		// Whoever found no seat is not seen in the hold.
		if (*It == &Watched || !Theirs.IsSet() || Theirs.Seat >= IronveilDeparture::SeatCount)
		{
			continue;
		}
		Gap = Theirs.RampAt > Own.RampAt ? FMath::Min(Gap, Theirs.GetRampSeconds() - Own.GetRampSeconds()) : Gap;
	}
	return Gap;
}

void FIronveilDepartureCamera::FollowCrowd(const AIronveilCharacter& Watched, float DeltaSeconds)
{
	TArray<FIronveilDepartureNeighbour, TInlineAllocator<32>> Others;
	for (TActorIterator<AIronveilCharacter> It(Watched.GetWorld()); It; ++It)
	{
		if (*It != &Watched && It->IsAlive())
		{
			Others.Add({ IronveilDepartureView::FeetOf(**It), It->GetVelocity() });
		}
	}
	const double Wanted = IronveilDepartureView::Crowding(*Way, ShotSeconds, Others);
	FMath::CriticallyDampedSmoothing(Raised, RaisedRate, Wanted, 0.0, DeltaSeconds, Wanted > Raised ? IronveilDepartureView::LiftSeconds : IronveilDepartureView::LowerSeconds);
}

void FIronveilDepartureCamera::BlendIn(const FVector& Feet, FIronveilDepartureFrame& Frame)
{
	const double Share = FMath::SmoothStep(0.0, IronveilDepartureView::JoinSeconds, JoinedFor);
	const FVector Pivot = Feet + FVector(0.0, 0.0, IronveilDepartureView::JoinPivot);
	const FVector ArmFrom = Feet + JoinedFrom.Location - Pivot;
	const FVector ArmTo = Frame.Location - Pivot;
	const FRotator From = ArmFrom.Rotation();
	const FRotator To = ArmTo.Rotation();
	// The shorter way round at first, and on the same side from then on, however the body turns meanwhile.
	JoinTurn += FRotator::NormalizeAxis(To.Yaw - From.Yaw - JoinTurn);
	const FRotator Arm(FMath::Lerp(From.Pitch, To.Pitch, Share), From.Yaw + JoinTurn * Share, 0.0);
	const double Rises = IronveilDepartureView::JoinRises * FMath::Sin(UE_DOUBLE_PI * Share) * FMath::Min(FMath::Abs(JoinTurn) / 90.0, 1.0);
	Frame.Location = Pivot + Arm.Vector() * FMath::Lerp(ArmFrom.Size(), ArmTo.Size(), Share) + FVector(0.0, 0.0, Rises);

	// The view turns the same way round as the arm it is on, or it would lose the body on the way.
	const FRotator Was = JoinedFrom.Rotation.GetNormalized();
	const FRotator Goal = Frame.Rotation.GetNormalized();
	const double Turn = JoinTurn + FRotator::NormalizeAxis(Goal.Yaw - Was.Yaw - JoinTurn);
	Frame.Rotation = FRotator(FMath::Lerp(Was.Pitch, Goal.Pitch, Share), Was.Yaw + Turn * Share, FMath::Lerp(Was.Roll, Goal.Roll, Share));
	Frame.FieldOfView = FMath::Lerp(JoinedFrom.FieldOfView, Frame.FieldOfView, static_cast<float>(Share));
}

void FIronveilLensHaze::Thin(const UWorld& World, float FieldOfView)
{
	if (!Fog.IsValid())
	{
		const TActorIterator<AExponentialHeightFog> Found(&World);
		if (!Found)
		{
			return;
		}
		Fog = Found->GetComponent();
		Own = Fog->FogDensity;
		Shown = 1.f;
	}
	const float Share = FMath::Lerp(IronveilDepartureView::LongLensHaze, 1.f, FMath::SmoothStep(IronveilDepartureView::HazeLens.X, IronveilDepartureView::HazeLens.Y, FieldOfView));
	if (FMath::Abs(Share - Shown) > IronveilDepartureView::HazeStep || (Share >= 1.f && Shown < 1.f))
	{
		Show(Share);
	}
}

void FIronveilLensHaze::GiveBack()
{
	if (Fog.IsValid() && Shown < 1.f)
	{
		Show(1.f);
	}
	Fog.Reset();
}

void FIronveilLensHaze::Show(float Share)
{
	Shown = Share;
	Fog->SetFogDensity(Own * Share);
}

struct FIronveilDepartureCloud::FPicture
{
	FPicture(UGameViewportClient& InWindow, UMaterialInterface* Material)
		: Window(&InWindow)
	{
		if (Material)
		{
			Look.Reset(UMaterialInstanceDynamic::Create(Material, nullptr));
			Brush.SetResourceObject(Look.Get());
		}
		Layer = SNew(SImage).Image(&Brush).Visibility(EVisibility::HitTestInvisible);
		Shrink(true);
		InWindow.AddViewportWidgetContent(Layer.ToSharedRef(), IronveilDepartureView::UnderTheHud);
	}

	~FPicture()
	{
		if (UGameViewportClient* const Shown = Window.Get())
		{
			Shown->RemoveViewportWidgetContent(Layer.ToSharedRef());
		}
	}

	void Show(float Thick, float Distance)
	{
		if (bSmall != (Thick <= 0.f))
		{
			Shrink(!bSmall);
		}
		if (Look.IsValid())
		{
			Look->SetScalarParameterValue(TEXT("Cover"), Thick);
			Look->SetScalarParameterValue(TEXT("Distance"), Distance);
		}
		else
		{
			Layer->SetColorAndOpacity(IronveilDepartureView::CloudColor.CopyWithNewOpacity(Thick));
		}
	}

private:
	void Shrink(bool bInSmall)
	{
		bSmall = bInSmall;
		Layer->SetRenderTransform(bSmall ? TOptional<FSlateRenderTransform>(FSlateRenderTransform(FScale2D(IronveilDepartureView::CloudUnseen))) : TOptional<FSlateRenderTransform>());
	}

	TWeakObjectPtr<UGameViewportClient> Window;
	TStrongObjectPtr<UMaterialInstanceDynamic> Look;
	FSlateBrush Brush;
	TSharedPtr<SImage> Layer;
	bool bSmall = false;
};

void FIronveilDepartureCloud::Update(const UWorld& World, bool bFilming)
{
	bAhead |= bFilming;
	if (!bAhead)
	{
		return;
	}
	if (!Look)
	{
		Look = UAssetManager::GetStreamableManager().RequestAsyncLoad(FSoftObjectPath(IronveilDepartureView::CloudLook));
	}
	const AIronveilGameState* State = World.GetGameState<AIronveilGameState>();
	const double Clock = State && State->GetDeparture().IsSet() ? State->GetDepartureSeconds() : IronveilDepartureView::CloudGone;
	const double Step = FMath::Min<double>(World.GetDeltaSeconds(), IronveilDepartureView::CloudLongestStep) * IronveilDepartureView::CloudCatchesUp;
	Seconds = FMath::Abs(Clock - Seconds) > IronveilDepartureView::CloudLetsGo ? Clock : FMath::Max(Seconds, FMath::Min(Seconds + Step, Clock));
	if (Clock >= IronveilDropClock::Ends)
	{
		// However slow the pictures were, it is shut when the view goes over the land.
		Seconds = FMath::Max(Seconds, IronveilDepartureView::CloudShut);
	}
	if (Seconds >= IronveilDepartureView::CloudGone)
	{
		Clear();
		return;
	}
	// Made and drawn from the hold on: a moment's work is not felt there, and its shaders have time to be ready.
	UGameViewportClient* const Window = !Picture && Seconds >= IronveilDropClock::RampCloses ? World.GetGameViewport() : nullptr;
	if (Window)
	{
		if (Look)
		{
			// Asked for as the boarding began: long there, but for whoever came in late.
			Look->WaitUntilComplete();
		}
		Picture = MakeShared<FPicture>(*Window, Look ? Look->GetLoadedAsset<UMaterialInterface>() : nullptr);
	}
	if (Picture)
	{
		Picture->Show(IronveilDepartureView::CloudAt(Seconds), IronveilDepartureView::CloudDistanceAt(Seconds));
	}
}

void FIronveilDepartureCloud::Clear()
{
	bAhead = false;
	Picture.Reset();
	Look.Reset();
}
