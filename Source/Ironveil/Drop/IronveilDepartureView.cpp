#include "Drop/IronveilDepartureView.h"

#include "Camera/CameraTypes.h"
#include "Characters/IronveilCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Drop/IronveilDeparture.h"
#include "Engine/GameViewportClient.h"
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
	using IronveilDeparture::BoardingFrom;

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
	/** What IronveilDeparture lets them run at, and how far from the ramp's middle their two files go up it. */
	constexpr double ChaseFullRun = 760.0;
	constexpr double ChaseFileAt = 55.0;

	/** With people about to run into the lens or before it, it goes up over their heads. */
	constexpr double LiftBy = 112.0;
	constexpr double LiftLooksDown = 25.0;
	/** Closer than the first of these to the lens, or to the line from it to the body, somebody is in the way; from the second on not. */
	const FVector2D RoomRound(45.0, 90.0);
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
	constexpr double InsideBehindStopped = 72.0;
	constexpr double InsideStopsOver = 0.9;
	/** Over the floor under the lens: heads end at 180, and the tail's edge is 228 over the tarmac. On the ramp first, then in the hold. */
	const FVector2D InsideHeight(188.0, 200.0);
	const FVector2D InsidePitch(-9.0, -13.0);
	const FVector2D InsideWide(92.0, 88.0);
	/** The hold begins this far before and after the ramp's hinge; the bends of the floor are evened out over this. */
	constexpr double HoldBegins = 160.0;
	constexpr double FloorEvened = 70.0;
	/** A step is felt in full from this speed on (cm/s). */
	constexpr double FullStep = 400.0;

	// -- In the seat. First of each pair as they sit down, second as the view leaves: it creeps closer.

	/** Beside its seat the body turns for so long before it sits down (IronveilDeparture). */
	constexpr double TurnsBeforeSitting = 0.55;
	/** The view turns to the body from so long before it stands there until so long after; from then on the lens goes round it. */
	const FVector2D WatchTurns(-0.95, 0.05);
	constexpr double WatchFrom = -0.2;
	constexpr double WatchRoundOver = 2.5;
	/** From the seat along the hold, across the middle, and over the floor; never into the front wall. */
	const FVector2D WatchAlong(104.0, 90.0);
	const FVector2D WatchAside(27.0, 33.0);
	const FVector2D WatchHeight(147.0, 139.0);
	const FVector2D WatchPitch(-10.0, -9.0);
	const FVector2D WatchWide(76.0, 70.0);
	constexpr double WatchFarthest = 585.0;
	/** By then nobody walks along the hold any more. */
	const FVector2D AisleClears(IronveilDeparture::RampCloses + 0.5, IronveilDeparture::RampShut + 0.5);
	/** So many who sit nearer the ramp are worth looking back at; with fewer, the rows ahead and the cockpit's door are. */
	constexpr int32 WatchThoseBehind = 2;
	/** The body has one side of the picture, the hold the other (degrees). */
	constexpr double WatchGives = 26.0;
	/** The face over the feet, standing and seated, and how far behind the seat's edge it then is. */
	constexpr double StandingFace = 150.0;
	constexpr double SeatedFace = 112.0;
	constexpr double SeatedBack = 18.0;
	/** As the aircraft pulls away the hand is left behind: so far toward the tail (cm), and looking down (degrees). */
	constexpr double PullTakes = 10.0;
	constexpr double PullDips = 1.2;
	constexpr double FullPull = 485.0;

	// -- Beside the runway.

	/** From the runway's middle: in the grass on its sunny side, a few steps before the place where the wheels leave the ground. */
	const FVector2D OperatorAt(-2350.0, -6100.0);
	constexpr double OperatorHeight = 95.0;
	/** The lens keeps so much round the aircraft's middle in the picture (cm to each side), within these fields of view. */
	constexpr double OperatorFrames = 1900.0;
	constexpr double OperatorWidest = 74.0;
	constexpr double OperatorLongest = 12.0;
	/** At first it creeps closer, from here and for this long. */
	constexpr double OperatorBegins = 16.0;
	constexpr double OperatorCreeps = 3.5;
	/** The hand is this far behind the aircraft (s), and holds a little over its middle (cm). */
	constexpr double OperatorLags = 0.08;
	constexpr double OperatorLooksOver = 90.0;
	/** The ground shakes within about this distance (cm). */
	constexpr double GroundShakes = 2600.0;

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
	/** What it meets beside the runway, read out of the films of 2026-12-25. */
	const FVector2f OutsideBrightness(0.9f, 1.f);

	// -- The cloud.

	/** Made by the IronveilItems commandlet beside the drop's other looks; without it the picture goes white evenly. */
	const TCHAR* const CloudLook = TEXT("/Game/Items/Sheets/M_DepartureCloud.M_DepartureCloud");
	const FLinearColor CloudColor(0.86f, 0.91f, 0.95f);
	/** In the viewport the interface's widgets lie from 10 on (UGameViewportSubsystem). */
	constexpr int32 UnderTheHud = 0;
	/**
	 * Its first wisps come a moment before the climb is in it, and it is shut a quarter of a second before the airfield goes.
	 * The land's return holds up two pictures for about a tenth of a second each (measured on the PC, 2026-12-25): the
	 * flight over it has CloudStays to begin unseen.
	 */
	constexpr double CloudBegins = IronveilDeparture::CloudFrom - 0.2;
	constexpr double CloudShut = IronveilDeparture::Ends - 0.28;
	constexpr double CloudGone = IronveilDeparture::Ends + IronveilDeparture::CloudStays + IronveilDeparture::CloudOpens;
	/** It moves by a time of its own, by no more than this from one picture to the next, and catches up at this pace: one that takes long does not make it jump. */
	constexpr double CloudLongestStep = 0.05;
	constexpr double CloudCatchesUp = 1.2;
	/** So far from the clock it was not shown before, and begins with it. */
	constexpr double CloudLetsGo = 1.0;
	/** How far off it is at first, and what is left of that in the end. */
	constexpr double CloudFarOff = 1.9;
	constexpr double CloudNearer = 0.42;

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
		return FMath::Clamp(State->GetDepartureSeconds(), BoardingFrom, IronveilDeparture::Ends);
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
	FVector RampFootOf(const FIronveilBoarder& Boarder)
	{
		const FTransform Parked(FRotator(0.0, IronveilDeparture::StandYaw, 0.0), IronveilDeparture::ToWorld(IronveilDeparture::Stand, IronveilDeparture::StandsAt));
		const double Foot = IronveilDeparture::RampHinge - IronveilDeparture::RampLength * FMath::Cos(FMath::DegreesToRadians(IronveilDeparture::RampGroundAngle));
		return Parked.TransformPositionNoScale(FVector(Foot, ChaseFileAt * SideOf(Boarder), 0.0));
	}

	FChased Chase(const FIronveilBoarder& Boarder, double Seconds)
	{
		constexpr double Step = 0.2;
		// The way to the ramp counts as much as so many cm of their own: it leads before they set off.
		constexpr double RampWeighs = 60.0;
		// Where they turn to in the hold is no business of this shot.
		const double Until = BoardingFrom + Boarder.RampAt + 1.0;
		const auto FeetAt = [&Boarder, Until](double Time) { return IronveilDeparture::BoarderAt(Boarder, FMath::Min(Time, Until)).Feet; };
		const FVector Feet = FeetAt(Seconds);
		const FVector Behind = FeetAt(Seconds - Step);
		const FVector Next = FeetAt(Seconds + Step);
		const FVector ToRamp = (RampFootOf(Boarder) - Feet).GetSafeNormal2D(1.0, FRotator(0.0, IronveilDeparture::StandYaw, 0.0).Vector());

		FChased Chased;
		Chased.Base = FVector(Feet.X, Feet.Y, (Behind.Z + Feet.Z + Next.Z) / 3.0);
		Chased.Ahead = (FeetAt(Seconds + ChaseLeads) - Feet + ToRamp * RampWeighs).GetSafeNormal2D(UE_SMALL_NUMBER, ToRamp);
		Chased.Right = FVector(-Chased.Ahead.Y, Chased.Ahead.X, 0.0);
		Chased.Running = FMath::Min(FVector::Dist2D(Behind, Next) / (2.0 * Step) / ChaseFullRun, 1.0);
		return Chased;
	}

	FVector ChaseFrom(const FChased& Chased, double Side, double Raised)
	{
		return Chased.Base - Chased.Ahead * (ChaseBehind + ChaseBehindRunning * Chased.Running) + Chased.Right * (Side * ChaseAside) + FVector(0.0, 0.0, ChaseHeight + Raised * LiftBy);
	}

	/** Three steps a second come up through the hand (cm). */
	double StepsAt(double Seconds, double Share) { return Share * StepRise * (FMath::Abs(FMath::Sin(UE_DOUBLE_PI * StepsPerSecond * Seconds)) - 0.5); }

	FIronveilDepartureFrame FilmRun(const FIronveilBoarder& Boarder, double Seconds, const FRotator& Look, double Raised)
	{
		const FChased Chased = Chase(Boarder, Seconds);
		const double Inner = -SideOf(Boarder);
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

	/** The floor under a place along the aircraft, in its own space: tarmac, ramp, hold, their bends evened out. */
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

	/** How far the lens is on its way round to the place it watches the seat from, 0 to 1. */
	double RoundAt(double StoodFor) { return FMath::SmoothStep(WatchFrom, WatchFrom + WatchRoundOver, StoodFor); }

	/** Then round the body as it sits down. */
	FInsideView GoRound(const FInsideView& Before, const FIronveilBoarder& Boarder, const FIronveilDepartureCompany& Company, const FVector& Face, double StoodFor, double Seconds)
	{
		const double Side = SideOf(Boarder);
		const double Way = Company.After >= WatchThoseBehind ? 1.0 : -1.0;
		const double Turned = FMath::SmoothStep(WatchTurns.X, WatchTurns.Y, StoodFor);
		const double Round = RoundAt(StoodFor);
		const double Settles = FMath::SmoothStep(WatchFrom + WatchRoundOver * 0.6, StoodFor + IronveilDeparture::SeenFromRunway + 1.0 - Seconds, StoodFor);
		// Down, and off the middle line, only once it is past everybody who stands. A late comer sits by the ramp from the first: once they have all walked past.
		const double Down = Boarder.RampAt < 0.f ? FMath::SmoothStep(AisleClears.X, AisleClears.Y, Seconds) : FMath::SmoothStep(0.2, 1.0, Round);
		const FVector There(FMath::Min(IronveilDeparture::SeatInAircraft(Boarder.Seat).GetLocation().X + Way * Within(WatchAlong, Settles), WatchFarthest),
			-Side * Within(WatchAside, Settles), IronveilDeparture::FloorHeight + Within(WatchHeight, Settles));

		FInsideView View;
		View.From = FVector(FMath::Lerp(Before.From.X, There.X, Round), FMath::Lerp(Before.From.Y, There.Y, Down), FMath::Lerp(Before.From.Z, There.Z, Down));
		const FRotator ToFace = (Face - View.From).Rotation();
		// Always round by the own side, never by the other: 0 ahead to 180 back.
		const double OnOwnSide = ToFace.Yaw * Side + Way * WatchGives * FMath::SmoothStep(0.35, 1.0, Round);
		View.Yaw = OnOwnSide * Side * Turned;
		View.Pitch = FMath::Lerp(FMath::Lerp(Before.Pitch, 0.5 * (ToFace.Pitch + Before.Pitch), Turned), Within(WatchPitch, Settles), Down);
		View.Wide = FMath::Lerp(Before.Wide, Within(WatchWide, Settles), Round);
		return View;
	}

	FIronveilDepartureFrame FilmInside(const FIronveilBoarder& Boarder, const FIronveilDepartureCompany& Company, double Seconds, const FRotator& Look)
	{
		constexpr double Step = 0.1;
		const FIronveilAirPose Aircraft = IronveilDeparture::AircraftAt(Seconds);
		const FIronveilBoarderPose Body = IronveilDeparture::BoarderAt(Boarder, Seconds);
		const double Sitting = Body.Sitting;
		const double StoodFor = TurnsBeforeSitting - Body.SitsIn;
		const FVector Feet = Aircraft.Place.InverseTransformPositionNoScale(Body.Feet);
		const FVector Face = Feet + FVector(0.0, SideOf(Boarder) * SeatedBack * Sitting, FMath::Lerp(StandingFace, SeatedFace, Sitting));
		const FInsideView View = GoRound(FollowIn(Feet, Aircraft.Ramp, Company.Gap, StoodFor), Boarder, Company, Face, StoodFor, Seconds);

		// A breathing hand, its steps, and the engines in everything it holds on to; left behind as the aircraft pulls away.
		const double Gained = Seconds - Step > IronveilDeparture::RampShut ? (Aircraft.Speed - IronveilDeparture::AircraftAt(Seconds - Step).Speed) / Step : 0.0;
		const double Pull = FMath::Clamp(Gained / FullPull, 0.0, 1.0);
		const double Round = RoundAt(StoodFor);
		const double Shaken = 0.10 + 0.50 * Aircraft.Throttle + 0.35 * FMath::Min(Aircraft.Speed / 3000.0, 1.0);
		const double Steps = StepsAt(Seconds, FMath::Min(Body.Velocity.Size() / FullStep, 1.0) * (1.0 - Round));
		const FVector From = View.From + FVector(1.4 * Unrest(Seconds, 3.1, 0.2), 1.6 * Unrest(Seconds, 2.6, 0.5), 1.2 * Unrest(Seconds, 2.2, 0.9)) * FMath::Lerp(0.4, 1.0, Round)
			+ FVector(Unrest(Seconds, 0.19, 0.1), Unrest(Seconds, 0.17, 0.6), Unrest(Seconds, 0.143, 0.3)) * (0.45 * Shaken) + FVector(-PullTakes * Pull, 0.0, Steps);
		const FRotator Turn(View.Pitch + 0.6 * Unrest(Seconds, 2.9, 0.3) + 0.26 * Shaken * Unrest(Seconds, 0.157, 0.2) - PullDips * Pull + Look.Pitch,
			View.Yaw + 0.8 * Unrest(Seconds, 3.7, 0.7) + 0.20 * Shaken * Unrest(Seconds, 0.183, 0.8) + Look.Yaw, 0.0);

		FIronveilDepartureFrame Frame;
		Frame.Location = Aircraft.Place.TransformPositionNoScale(From);
		Frame.Rotation = (Aircraft.Place.GetRotation() * Turn.Quaternion()).Rotator();
		Frame.FieldOfView = static_cast<float>(View.Wide);
		return Frame;
	}

	/** Without a break from behind the running body up the ramp, in over their heads and round it as it sits down. */
	FIronveilDepartureFrame FilmAboard(const FIronveilBoarder& Boarder, const FIronveilDepartureCompany& Company, double Seconds, const FRotator& Look, double Raised)
	{
		const double Enters = Boarder.RampAt < 0.f ? 1.0 : FMath::SmoothStep(EntersOver.X, EntersOver.Y, Seconds - BoardingFrom - Boarder.RampAt);
		if (Enters <= 0.0)
		{
			return FilmRun(Boarder, Seconds, Look, Raised);
		}
		FIronveilDepartureFrame Frame = FilmInside(Boarder, Company, Seconds, Look);
		if (Enters < 1.0)
		{
			const FIronveilDepartureFrame Run = FilmRun(Boarder, Seconds, Look, Raised);
			Frame.Location = FMath::Lerp(Run.Location, Frame.Location, Enters);
			Frame.Rotation = Run.Rotation + (Frame.Rotation - Run.Rotation).GetNormalized() * Enters;
			Frame.FieldOfView = FMath::Lerp(Run.FieldOfView, Frame.FieldOfView, static_cast<float>(Enters));
		}
		return Frame;
	}

	FIronveilDepartureFrame FilmRunway(double Seconds)
	{
		const FVector From = IronveilDeparture::ToWorld(FVector2D(IronveilDeparture::RunwayX, 0.0) + OperatorAt, OperatorHeight);
		const auto MiddleAt = [](double Time) { return IronveilDeparture::AircraftAt(Time).Place.GetLocation(); };
		const FVector Now = MiddleAt(Seconds);
		const FVector Seen = (Now + MiddleAt(Seconds - OperatorLags) + MiddleAt(Seconds - 2.0 * OperatorLags)) / 3.0;
		const double Distance = FVector::Dist(Now, From);
		const double Longest = FMath::Lerp(OperatorBegins, OperatorLongest, FMath::SmoothStep(IronveilDeparture::SeenFromRunway, IronveilDeparture::SeenFromRunway + OperatorCreeps, Seconds));
		const double FieldOfView = FMath::Clamp(2.0 * FMath::RadiansToDegrees(FMath::Atan(OperatorFrames / Distance)), Longest, OperatorWidest);
		const double Shaken = IronveilDeparture::AircraftAt(Seconds).Throttle / (1.0 + FMath::Square(Distance / GroundShakes));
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

	FIronveilDepartureFrame FilmClimb(double Seconds)
	{
		const FTransform Aircraft = IronveilDeparture::AircraftAt(Seconds).Place;
		constexpr double Settled = IronveilDeparture::CloudFrom + ClimbSettles;
		const double Round = FMath::SmoothStep(IronveilDeparture::SeenFromAir - 0.9, Settled, Seconds);
		const double Above = FMath::SmoothStep(IronveilDeparture::SeenFromAir + 0.5, Settled, Seconds);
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

EIronveilDepartureShot IronveilDepartureView::ShotAt(double Seconds)
{
	if (Seconds >= IronveilDeparture::SeenFromAir)
	{
		return EIronveilDepartureShot::Climb;
	}
	return Seconds >= IronveilDeparture::SeenFromRunway ? EIronveilDepartureShot::Runway : EIronveilDepartureShot::Aboard;
}

bool IronveilDepartureView::IsOnApron(const FIronveilBoarder& Boarder, double Seconds)
{
	return Boarder.RampAt >= 0.f && Seconds < BoardingFrom + Boarder.RampAt + EntersOver.X;
}

FIronveilDepartureFrame IronveilDepartureView::FrameAt(EIronveilDepartureShot Shot, const FIronveilBoarder& Boarder, const FIronveilDepartureCompany& Company, double Seconds, const FRotator& Look, double Raised)
{
	switch (Shot)
	{
	case EIronveilDepartureShot::Aboard: return FilmAboard(Boarder, Company, Seconds, Look, Raised);
	case EIronveilDepartureShot::Runway: return FilmRunway(Seconds);
	default:                             return FilmClimb(Seconds);
	}
}

double IronveilDepartureView::Crowding(const FIronveilBoarder& Boarder, double Seconds, TConstArrayView<FIronveilDepartureNeighbour> Others)
{
	constexpr double Step = 0.05;
	const double Inner = -SideOf(Boarder);
	const FChased Chased = Chase(Boarder, Seconds);
	const FVector2D Lens(ChaseFrom(Chased, Inner, 0.0));
	const FVector2D Moves = (FVector2D(ChaseFrom(Chase(Boarder, Seconds + Step), Inner, 0.0)) - Lens) / Step;
	const FVector2D ToBody = FVector2D(Chased.Base) - Lens;
	const double Reach = FMath::Max(ToBody.Size(), 1.0);
	const FVector2D Sight = ToBody / Reach;
	double Nearest = RoomRound.Y;
	for (const FIronveilDepartureNeighbour& Other : Others)
	{
		for (const double Ahead : { 0.0, 0.2, 0.4 })
		{
			const FVector2D At = FVector2D(Other.Feet) - Lens + (FVector2D(Other.Velocity) - Moves) * Ahead;
			const double Along = FMath::Clamp(At | Sight, 0.0, FMath::Max(Reach - ChaseBesideBody, 0.0));
			Nearest = FMath::Min(Nearest, FVector2D::Distance(At, Sight * Along));
		}
	}
	return 1.0 - FMath::SmoothStep(RoomRound.X, RoomRound.Y, Nearest);
}

float IronveilDepartureView::CloudAt(double Seconds)
{
	const double Closing = FMath::SmoothStep(CloudBegins, CloudShut, Seconds);
	const double Opening = FMath::Clamp((Seconds - IronveilDeparture::Ends - IronveilDeparture::CloudStays) / IronveilDeparture::CloudOpens, 0.0, 1.0);
	return static_cast<float>(FMath::Min(Closing, 1.0 - FMath::Pow(Opening, 1.15)));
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
	const FIronveilBoarder& Boarder = Watched.GetBoarder();
	const FVector Feet = IronveilDepartureView::FeetOf(Watched);
	const bool bJoins = Target.Get() != &Watched;
	if (bJoins)
	{
		Join(Watched, Feet, Before);
	}
	const EIronveilDepartureShot Last = Shot;
	const bool bCut = Advance(Watched, bJoins, DeltaSeconds);
	TurnLook(Looking, DeltaSeconds, bJoins || Shot != Last);

	const bool bOnApron = IronveilDepartureView::IsOnApron(Boarder, ShotSeconds);
	bInside = Shot == EIronveilDepartureShot::Aboard && ShotSeconds >= IronveilDeparture::BoardingFrom + Boarder.RampAt;
	if (Shot == EIronveilDepartureShot::Aboard && !bInside)
	{
		FollowCrowd(Watched, DeltaSeconds);
	}
	if (bJoins || bOnApron)
	{
		// Not after that: somebody who leaves the match must not move the lens.
		Company = CompanyOf(Watched);
	}
	Frame = IronveilDepartureView::FrameAt(Shot, Boarder, Company, ShotSeconds, Look, Raised);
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
	JoinedFor = bFromBeside && IronveilDepartureView::IsOnApron(Watched.GetBoarder(), IronveilDepartureView::ClockOf(Watched)) ? 0.0 : IronveilDepartureView::JoinSeconds;
}

bool FIronveilDepartureCamera::Advance(const AIronveilCharacter& Watched, bool bJoins, float DeltaSeconds)
{
	const double Clock = IronveilDepartureView::ClockOf(Watched);
	const bool bSetBack = !bJoins && Clock < ShotSeconds && ShotSeconds - Clock < IronveilDepartureView::ClockSetsBack;
	const double Seconds = bSetBack ? ShotSeconds : Clock;
	EIronveilDepartureShot Now = IronveilDepartureView::ShotAt(Seconds);
	// On phones a picture is drawn with the exposure the one before it measured: straight out of the dark hold the runway was
	// washed out for one. So the hold is left a picture late there, and its last one tells the eye what comes (AdaptEye).
	const bool bEyeIsLate = Watched.GetWorld()->GetFeatureLevel() < ERHIFeatureLevel::SM5;
	bLeavesHold = bEyeIsLate && !bJoins && !bLeavesHold && Shot == EIronveilDepartureShot::Aboard && Now == EIronveilDepartureShot::Runway;
	Now = bLeavesHold ? Shot : Now;
	const bool bNewShot = bJoins ? JoinedFor >= IronveilDepartureView::JoinSeconds : Now != Shot;
	// The shut aircraft goes to the runway's end between two pictures, and all in it with it: that is a cut too.
	const bool bMoved = !bJoins && ShotSeconds < IronveilDeparture::RampShut && Seconds >= IronveilDeparture::RampShut;
	Shot = Now;
	ShotSeconds = Seconds;
	JoinedFor += DeltaSeconds;
	return bNewShot || bMoved;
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

FIronveilDepartureCompany FIronveilDepartureCamera::CompanyOf(const AIronveilCharacter& Watched)
{
	const FIronveilBoarder& Own = Watched.GetBoarder();
	FIronveilDepartureCompany Found;
	for (TActorIterator<AIronveilCharacter> It(Watched.GetWorld()); It; ++It)
	{
		const FIronveilBoarder& Theirs = It->GetBoarder();
		// Whoever found no seat is not seen in the hold.
		if (*It == &Watched || !Theirs.IsSet() || Theirs.Seat >= IronveilDeparture::SeatCount)
		{
			continue;
		}
		Found.After += Theirs.Seat > Own.Seat ? 1 : 0;
		Found.Gap = Theirs.RampAt > Own.RampAt ? FMath::Min<double>(Found.Gap, Theirs.RampAt - Own.RampAt) : Found.Gap;
	}
	return Found;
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
	const double Wanted = IronveilDepartureView::Crowding(Watched.GetBoarder(), ShotSeconds, Others);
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

struct FIronveilDepartureCloud::FPicture
{
	explicit FPicture(UGameViewportClient& InWindow)
		: Window(&InWindow)
	{
		if (UMaterialInterface* const Material = Cast<UMaterialInterface>(FSoftObjectPath(IronveilDepartureView::CloudLook).TryLoad()))
		{
			Look.Reset(UMaterialInstanceDynamic::Create(Material, nullptr));
			Brush.SetResourceObject(Look.Get());
		}
		Layer = SNew(SImage).Image(&Brush).Visibility(EVisibility::Collapsed);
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
		Layer->SetVisibility(Thick > 0.f ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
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
	TWeakObjectPtr<UGameViewportClient> Window;
	TStrongObjectPtr<UMaterialInstanceDynamic> Look;
	FSlateBrush Brush;
	TSharedPtr<SImage> Layer;
};

void FIronveilDepartureCloud::Update(const UWorld& World, bool bFilming)
{
	bAhead |= bFilming;
	if (!bAhead)
	{
		return;
	}
	const AIronveilGameState* State = World.GetGameState<AIronveilGameState>();
	const double Clock = State && State->GetDeparture().IsSet() ? State->GetDepartureSeconds() : IronveilDepartureView::CloudGone;
	const double Step = FMath::Min<double>(World.GetDeltaSeconds(), IronveilDepartureView::CloudLongestStep) * IronveilDepartureView::CloudCatchesUp;
	Seconds = FMath::Abs(Clock - Seconds) > IronveilDepartureView::CloudLetsGo ? Clock : FMath::Max(Seconds, FMath::Min(Seconds + Step, Clock));
	if (Clock >= IronveilDeparture::Ends)
	{
		// However slow the pictures were, it is shut when the airfield goes.
		Seconds = FMath::Max(Seconds, IronveilDepartureView::CloudShut);
	}
	if (Seconds >= IronveilDepartureView::CloudGone)
	{
		Clear();
		return;
	}
	// Made in the hold: a moment's work is not felt there, and its shaders have time to be ready.
	UGameViewportClient* const Window = !Picture && Seconds >= IronveilDeparture::RampCloses ? World.GetGameViewport() : nullptr;
	if (Window)
	{
		Picture = MakeShared<FPicture>(*Window);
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
}
