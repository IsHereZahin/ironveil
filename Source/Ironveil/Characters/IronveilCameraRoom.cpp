#include "Characters/IronveilCameraRoom.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"

namespace
{
	/** The ball that looks for room (cm). The picture's nearest plane is 10 ahead of the eye and on a phone reaches 12.5 to each side and 5.6 up: a wall that far off is never seen into. */
	constexpr double RoomBall = 14.0;
	/** So far off a wall it is swept past it, or it would count as touching. */
	constexpr double BallSlack = 0.5;
	constexpr double PlaneAhead = 10.0;
	constexpr double PlaneAside = 12.5;
	constexpr double PlaneUp = 5.6;
	/** What the ball only brushes near the player: at least this far from the camera, and leaving this much of the line from their head to it. */
	constexpr double BrushesFrom = 120.0;
	constexpr double BrushesBall = 4.0;
	/** From what it looks away from the camera needs less: that much more of the player is in the picture with their back to a wall. */
	constexpr double WallsLeast = 5.0;

	/** Half the picture's height at 1 cm from the eye, on every screen (90 degrees across at 16:9; the engine keeps the height), and how high a head is from the chin to the hair (cm). */
	constexpr double PictureUp = 0.5625;
	constexpr double HeadTall = 25.0;
	/** Never nearer to the head than the first while there is room (its height is then 36 % of the picture's). Nearer than the second (39 %) the body is not drawn, until past the third. */
	constexpr double HeadRoom = 62.0;
	constexpr double HeadTooNear = 57.0;
	constexpr double HeadShownFrom = 60.0;
	constexpr float HeadShownAfter = 0.08f;
	/** Without a head to keep in the picture: nearer than this to the pivot the camera is in the body, until past the second. */
	constexpr double InBody = 22.0;
	constexpr double OutOfBodyFrom = 28.0;
	/** With little room the camera hangs so far beside the head, as a share of its distance: under half of the picture's half on a phone, three quarters on a 4:3 tablet. */
	constexpr double BesideShare = 0.55;
	/** As far beside the head as it goes to get off a wall, so that the head stays in the picture. */
	constexpr double FurthestShare = 0.7;
	/** What the crosshair keeps clear of round the head's middle (cm), and more for each cm of distance. */
	constexpr double HeadClear = 15.0;
	constexpr double HeadClearShare = 0.02;
	/** A runner's head is well ahead of the neck. The camera stays on its right, and on the left of the neck well inside the body's own width: nobody is seen from there who could not see the body. */
	constexpr double LeastAside = -20.0;
	/** The shoulder under the head's middle, which stays above the picture's lower edge while there is room for it; and as low as the camera goes for it. */
	constexpr double ShoulderUnder = 27.0;
	constexpr double ShoulderEdge = 0.95;
	constexpr double LowestUnderHead = 7.0;
	/** Somebody running to the left has the pack on their back right before the camera: so much higher, with the head this far left of the neck, it is under the crosshair. */
	constexpr double OverPack = 8.0;
	constexpr double PackHeadLeft = 20.0;
	/** A camera that hangs right behind a player with room goes to the shoulder as well where it is near. */
	constexpr double NearAside = 55.0;
	constexpr double NearFrom = 70.0;
	constexpr double NearTo = 140.0;
	/** So far down of where it belongs it gives way to a wall; and up over what is low as far as this over the head, which stays in the picture (a share of its distance). */
	constexpr double GivesWayDown = 12.0;
	constexpr double OverHead = 45.0;
	constexpr double OverHeadShare = 0.42;
	/** The head stays inside the picture on a 16:9 screen: so far beside and under the camera at most, as shares of its distance; and so far over it. */
	constexpr double HeadAsideMost = 0.82;
	constexpr double HeadUnderMost = 0.43;
	constexpr double HeadOverMost = 0.35;
	/** The camera follows the head's own movement at this rate (share per second) where it hangs by it. */
	constexpr double HeadSteadyRate = 10.0;
	/** What a cm aside is worth against one of distance, near and with some distance: near, a head right ahead fills the picture. */
	constexpr double AsideWorthNear = 0.5;
	constexpr double AsideWorthFar = 0.15;
	constexpr double UpWorth = 0.5;
	constexpr double NearerBy = 1.5;

	/** A camera goes in this long before a wall arrives, and comes out once the way has been free as long as the second (s). */
	constexpr double RoomAhead = 0.2;
	constexpr float RoomWaits = 0.25f;
	/** Speeds worth looking ahead for (cm/s): from a walk up to a fall. */
	constexpr double AheadFrom = 100.0;
	constexpr double AheadTo = 1500.0;
	/** So far ahead of a turning view, as a share of the arm. */
	constexpr double AheadSwing = 0.45;
	/** In: the share of the rest per second. Out: gathers speed (cm/s2), and slows down before its place. */
	constexpr double InRate = 16.0;
	constexpr double OutGathers = 3000.0;
	constexpr double OutFastest = 300.0;
	constexpr double OutSlows = 6.0;
	/** Aside and up it slides to another place at this rate (share per second), from a step this large in one picture on, and no faster than this: shares of the head's distance, 2.5 of which are a phone picture's width (4 % of it in 1/60 s). */
	constexpr double AcrossRate = 14.0;
	constexpr double SlidesFrom = 0.03;
	constexpr double SlideFastest = 6.0;
	/** Moved further than this between two pictures (cm), a player was put somewhere else. */
	constexpr double PutElsewhere = 300.0;
	/** Nothing in the way. */
	constexpr double AllTheWay = 1.0e6;
	/** From the head's bone, at the top of the neck, up along it (cm). */
	constexpr double HeadMiddleUp = 10.0;
}

FVector FIronveilCameraRoom::GetHeadMiddle(const USkeletalMeshComponent& Body)
{
	return Body.GetSocketTransform(TEXT("head")).TransformPositionNoScale(FVector(HeadMiddleUp, 0.0, 0.0));
}

FIronveilCameraRoom::FWall FIronveilCameraRoom::WallAt(const FSearch& Search, const FHitResult& Hit)
{
	const FVector Off = Search.Arm.View.UnrotateVector(Hit.Normal);
	const FVector Middle = Search.Arm.View.UnrotateVector(Hit.Location - Search.Pivot) + (Hit.bStartPenetrating ? Off * (Hit.PenetrationDepth + 0.5) : FVector::ZeroVector);
	const FVector Touched = Middle - Off * RoomBall;
	FWall Wall;
	Wall.Touched = Touched;
	Wall.Out = Hit.bStartPenetrating ? Off : Search.Arm.View.UnrotateVector(Hit.ImpactNormal);
	// How far the nearest plane's corners reach toward it.
	const double Reach = PlaneAside * FMath::Abs(Wall.Out.Y) + PlaneUp * FMath::Abs(Wall.Out.Z) - PlaneAhead * Wall.Out.X;
	Wall.Ball = (Touched | Wall.Out) + RoomBall + BallSlack;
	Wall.Eye = (Touched | Wall.Out) + FMath::Max(Reach + 1.5, WallsLeast);

	if (Hit.bStartPenetrating || (Off | Wall.Out) > 0.985)
	{
		return Wall;
	}
	// Stopped by an edge, which runs square to its face and to where the ball touched it: the plane from the pivot past all of that edge,
	// on the side the face does not go on to.
	const FVector Edge = (Off ^ Wall.Out).GetSafeNormal();
	const FVector Straight = Touched - Edge * (Touched | Edge);
	const double Distance = Straight.Size();
	if (Distance < RoomBall + 1.0)
	{
		return Wall;
	}
	const FVector Along = Straight / Distance;
	const FVector Beyond = Off - Wall.Out * (Off | Wall.Out);
	const FVector Side = (Beyond - Along * (Beyond | Along)).GetSafeNormal();
	const double Turn = FMath::Asin((RoomBall + BallSlack) / Distance);
	Wall.Past[0] = Side.IsNearlyZero() ? FVector::ZeroVector : Side * FMath::Cos(Turn) - Along * FMath::Sin(Turn);
	return Wall;
}

void FIronveilCameraRoom::Add(FWalls& Walls, const FWall& Wall)
{
	for (FWall& Known : Walls)
	{
		if ((Known.Out | Wall.Out) < 0.999 || FMath::Abs(Known.Ball - Wall.Ball) > 1.0)
		{
			continue;
		}
		// The same wall, met at another place: as a face, it is there as well.
		Known.Touched = Wall.Touched.X > Known.Touched.X ? Wall.Touched : Known.Touched;
		FVector& Free = Known.Past[0].IsZero() ? Known.Past[0] : Known.Past[1];
		if ((Known.Past[0] | Wall.Past[0]) > 0.99 || (Known.Past[1] | Wall.Past[0]) > 0.99)
		{
			// It goes on past what looked like its edge.
			Known.Past[0] = Known.Past[1] = FVector::ZeroVector;
		}
		else if (Free.IsZero())
		{
			Free = Wall.Past[0];
		}
		return;
	}
	Walls.Add(Wall);
}

bool FIronveilCameraRoom::OnlyBrushes(const FSearch& Search, const FVector& End, const FHitResult& Hit)
{
	return Search.Head.IsSet() && FVector::DistSquared(Hit.Location - Hit.Normal * RoomBall, End) >= FMath::Square(BrushesFrom) && SeesHeadFrom(Search, End);
}

bool FIronveilCameraRoom::SeesHeadFrom(const FSearch& Search, const FVector& End)
{
	const FVector Middle = Search.Pivot + Search.Arm.View.RotateVector(Search.Head.GetValue());
	const FVector Before = End + (Search.Pivot - End).GetSafeNormal() * RoomBall;
	FHitResult Any;
	return !Search.World.SweepSingleByChannel(Any, Middle, End, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(static_cast<float>(BrushesBall)), Search.Params)
		&& !Search.World.SweepSingleByChannel(Any, Before, End, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(static_cast<float>(RoomBall)), Search.Params);
}

bool FIronveilCameraRoom::IsBlocked(const FSearch& Search, const FVector& To, FWall& Wall)
{
	const FCollisionShape Ball = FCollisionShape::MakeSphere(static_cast<float>(RoomBall));
	const FVector End = Search.Pivot + Search.Arm.View.RotateVector(To);
	FHitResult Hit;
	if (Search.World.SweepSingleByChannel(Hit, Search.Pivot, End, FQuat::Identity, ECC_Camera, Ball, Search.Params) && !OnlyBrushes(Search, End, Hit))
	{
		if (Hit.bStartPenetrating && Hit.PenetrationDepth < RoomBall)
		{
			// The neck itself is nearer to something than the ball is wide (a low ceiling, a window's frame): from just clear of it.
			const FVector Start = Search.Pivot + Hit.Normal * (Hit.PenetrationDepth + 0.5);
			FHitResult Next;
			const FWall Beside = WallAt(Search, Hit);
			if ((To | Beside.Out) < Beside.Ball - 0.1)
			{
				Wall = Beside;
				return true;
			}
			if (Search.World.SweepSingleByChannel(Next, Start, End, FQuat::Identity, ECC_Camera, Ball, Search.Params))
			{
				Wall = WallAt(Search, Next);
				return true;
			}
		}
		else
		{
			Wall = WallAt(Search, Hit);
			return true;
		}
	}
	if (!Search.bPanes || !Search.World.SweepSingleByChannel(Hit, Search.Pivot, End, FQuat::Identity, IronveilCollision::CameraPane, Ball, Search.Params))
	{
		return false;
	}
	bPaneMet = true;
	bThroughWindow = bThroughWindow || Hit.bStartPenetrating
		|| Search.World.LineTraceTestByChannel(Search.CameFrom, Search.Pivot, IronveilCollision::CameraPane, Search.Params);
	Wall = WallAt(Search, Hit);
	return !bThroughWindow;
}

bool FIronveilCameraRoom::LetsStand(const FWalls& Walls, const FWall& Wall, const FVector& Place, bool bBall)
{
	return Wall.IsBefore(Place, bBall) || Wall.IsPassed(Place) || Wall.IsBehind(Place)
		|| Walls.ContainsByPredicate([&](const FWall& Other) { return Other.IsBefore(Place, bBall) && Wall.IsCornerWith(Other); });
}

FVector FIronveilCameraRoom::KeepOff(const FWalls& Walls, FVector Place, bool bBall)
{
	// Twice: out of one, it may stand in another.
	for (int32 Turn = 0; Turn < 2; ++Turn)
	{
		for (const FWall& Wall : Walls)
		{
			if (LetsStand(Walls, Wall, Place, bBall))
			{
				continue;
			}
			// Straight off it, or past its edge where that is nearer.
			FVector Moves = Wall.Out * ((bBall ? Wall.Ball : Wall.Eye) - (Place | Wall.Out));
			for (const FVector& Past : Wall.Past)
			{
				const double Needs = -(Place | Past);
				if (!Past.IsZero() && Needs < Moves.Size())
				{
					Moves = Past * Needs;
				}
			}
			Place += Moves;
		}
	}
	return Place;
}

double FIronveilCameraRoom::WidestAt(const FSearch& Search, double Behind)
{
	return FMath::Max(Search.Open.Y, FMath::Lerp(NearAside, Search.Open.Y, FMath::SmoothStep(NearFrom, NearTo, Behind)));
}

bool FIronveilCameraRoom::Stand(const FSearch& Search, const FWalls& Walls, double Behind, FVector& Place, double& Worth)
{
	const FVector& Open = Search.Open;
	const FVector Middle = Search.Head.GetValue();
	// Nearer than there is room for the head it hangs as it does there: the body is not drawn, and is back in the same place.
	const double Depth = FMath::Max(Behind + Middle.X, HeadRoom);
	const double Clear = HeadClear + HeadClearShare * Depth;
	const double Widest = WidestAt(Search, Behind);
	const double Aside = FMath::Clamp(Middle.Y + FMath::Max(BesideShare * Depth, Clear), LeastAside, Widest);
	const double Lowest = Middle.Z - LowestUnderHead + OverPack * FMath::Clamp(-Middle.Y / PackHeadLeft, 0.0, 1.0);
	const double Up = FMath::Clamp(Middle.Z - ShoulderUnder + ShoulderEdge * PictureUp * Depth, Lowest, FMath::Max(Lowest, Open.Z));
	Place = FVector(-Behind, Aside, Up);

	// Along one of the picture's directions out of each wall, the shorter way of the two: off it, or past its edge.
	auto GiveWay = [&Walls, &Place](int32 Axis, double From, double To)
	{
		for (int32 Turn = 0; Turn < 2; ++Turn)
		{
			for (const FWall& Wall : Walls)
			{
				if (LetsStand(Walls, Wall, Place, false))
				{
					continue;
				}
				double Moves = AllTheWay;
				auto Try = [&Place, &Moves, Axis](const FVector& Side, double Least)
				{
					if (FMath::Abs(Side[Axis]) > 0.05)
					{
						const double Needs = (Least - (Place | Side)) / Side[Axis];
						Moves = FMath::Abs(Needs) < FMath::Abs(Moves) ? Needs : Moves;
					}
				};
				Try(Wall.Out, Wall.Eye);
				Try(Wall.Past[0], 0.0);
				Try(Wall.Past[1], 0.0);
				if (Moves != AllTheWay)
				{
					Place[Axis] = FMath::Clamp(Place[Axis] + Moves, From, To);
				}
			}
		}
	};
	GiveWay(1, FMath::Min(Aside, LeastAside), FMath::Clamp(Middle.Y + FurthestShare * Depth, Aside, Widest));
	// Right behind the head it looks over it: the crosshair is never on the player's own hair.
	double Raised = Up;
	const double Off = FMath::Abs(Place.Y - Middle.Y) / Clear;
	if (Off < 1.0)
	{
		Raised = FMath::Max(Up, Lowest + (Clear + LowestUnderHead) * FMath::Sqrt(1.0 - Off * Off));
	}
	Place.Z = Raised;
	GiveWay(2, Up - GivesWayDown, FMath::Max(Raised, Middle.Z + FMath::Min(OverHead, OverHeadShare * Depth)));

	const double AsideWorth = FMath::Lerp(AsideWorthNear, AsideWorthFar, FMath::SmoothStep(50.0, 110.0, Behind));
	Worth = Behind - AsideWorth * FMath::Max(Aside - Place.Y, 0.0) - UpWorth * FMath::Abs(Place.Z - Up);
	return !Walls.ContainsByPredicate([&Walls, &Place](const FWall& Wall) { return !LetsStand(Walls, Wall, Place, false); });
}

void FIronveilCameraRoom::Weigh(const FSearch& Search, FFound& Found)
{
	// Closer together near the player, where a cm is more of the picture.
	constexpr int32 Steps = 24;
	auto BackAt = [&Search](int32 Step) { return Search.Arm.Back * FMath::Pow(static_cast<double>(Step) / Steps, 1.6); };
	FVector Place;
	double Worth = 0.0;
	double Most = -AllTheWay;
	int32 BestStep = 0;
	int32 LastStep = 0;
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		if (Stand(Search, Found.Walls, BackAt(Step), Place, Worth))
		{
			LastStep = Step;
			if (Worth > Most)
			{
				Most = Worth;
				BestStep = Step;
			}
		}
	}
	// Between the steps, so the camera glides.
	double From = BackAt(LastStep);
	double To = BackAt(FMath::Min(LastStep + 1, Steps));
	for (int32 Turn = 0; Turn < 9; ++Turn)
	{
		const double Middle = (From + To) * 0.5;
		(Stand(Search, Found.Walls, Middle, Place, Worth) ? From : To) = Middle;
	}
	Found.Furthest = From;
	From = BackAt(FMath::Max(BestStep - 1, 0));
	To = FMath::Min(BackAt(FMath::Min(BestStep + 1, Steps)), Found.Furthest);
	for (int32 Turn = 0; Turn < 9; ++Turn)
	{
		const double Third = (To - From) / 3.0;
		double Nearer = 0.0;
		double Further = 0.0;
		const bool bNearer = Stand(Search, Found.Walls, From + Third, Place, Nearer);
		const bool bFurther = Stand(Search, Found.Walls, To - Third, Place, Further);
		if (bFurther && (!bNearer || Further >= Nearer))
		{
			From += Third;
		}
		else
		{
			To -= Third;
		}
	}
	Found.Best = (From + To) * 0.5;
}

void FIronveilCameraRoom::Look(const FSearch& Search, FFound& Found)
{
	Found.Best = Found.Furthest = AllTheWay;
	FVector Goal = Search.Open;
	FWall Wall;
	for (int32 Turn = 0; Turn < 5; ++Turn)
	{
		if (!IsBlocked(Search, Goal, Wall))
		{
			Found.Free = Goal;
			return;
		}
		if (!Search.Head.IsSet())
		{
			// The straight arm: as far as the ball came.
			const double Share = FMath::Clamp(Wall.Ball / FMath::Min(Search.Open | Wall.Out, -UE_KINDA_SMALL_NUMBER), 0.0, 1.0);
			Found.Best = Found.Furthest = Search.Arm.Back * Share;
			Found.Free = Search.Open * Share;
			return;
		}
		Add(Found.Walls, Wall);
		Weigh(Search, Found);
		FVector Place;
		double Worth = 0.0;
		Stand(Search, Found.Walls, Found.Best, Place, Worth);
		Goal = KeepOff(Found.Walls, Place, true);
	}
}

double FIronveilCameraRoom::LookAhead(const FSearch& Search, const FFound& Now, float DeltaSeconds) const
{
	if (!Search.Head.IsSet() || !Now.Free.IsSet() || DeltaSeconds <= 0.f)
	{
		return AllTheWay;
	}
	// Where the arm will be: the player moves on, and the view goes on turning.
	const FVector Moved = (Search.Pivot - Search.CameFrom) / DeltaSeconds;
	const FVector Moves = Moved.SizeSquared() > FMath::Square(AheadFrom) && Moved.SizeSquared() < FMath::Square(AheadTo) ? Moved * RoomAhead : FVector::ZeroVector;
	const FVector Reach = Search.Arm.View.RotateVector(Now.Free.GetValue());
	const FVector Swing = ((Reach - LastView.RotateVector(Now.Free.GetValue())) * (RoomAhead / DeltaSeconds)).GetClampedToMaxSize(AheadSwing * Reach.Size());
	if (Moves.IsZero() && Swing.Size() < 5.0)
	{
		return AllTheWay;
	}
	FArm Arm = Search.Arm;
	Arm.View = FQuat::FindBetweenVectors(Reach, Reach + Swing) * Search.Arm.View;
	const FSearch Then{ Search.World, Search.Params, Arm, Search.Pivot + Moves, Search.Open, Search.Head, Search.Pivot, false };
	const FCollisionShape Ball = FCollisionShape::MakeSphere(static_cast<float>(RoomBall));
	FHitResult Hit;
	const FVector End = Then.Pivot + Arm.View.RotateVector(Now.Free.GetValue());
	if (!Search.World.SweepSingleByChannel(Hit, Then.Pivot, End, FQuat::Identity, ECC_Camera, Ball, Search.Params) || OnlyBrushes(Then, End, Hit)
		// What the player is running at will stop them first.
		|| Hit.bStartPenetrating || (!Moves.IsZero() && Search.World.LineTraceTestByChannel(Search.Pivot, Then.Pivot, ECC_Camera, Search.Params)))
	{
		return AllTheWay;
	}
	FFound Found;
	Add(Found.Walls, WallAt(Then, Hit));
	Weigh(Then, Found);
	// The body is not left out of the picture before the wall is there.
	return FMath::Max(Found.Best, HeadRoom - Search.Head.GetValue().X);
}

double FIronveilCameraRoom::LeastOfLate(double Now, float DeltaSeconds, bool bAfresh)
{
	LateAge += DeltaSeconds;
	if (bAfresh)
	{
		LateAge = 0.f;
		for (double& Part : Late)
		{
			Part = AllTheWay;
		}
	}
	else if (LateAge >= RoomWaits / LateParts)
	{
		LateAge = 0.f;
		for (int32 Part = LateParts - 1; Part > 0; --Part)
		{
			Late[Part] = Late[Part - 1];
		}
		Late[0] = AllTheWay;
	}
	Late[0] = FMath::Min(Late[0], Now);
	double Least = AllTheWay;
	for (const double Part : Late)
	{
		Least = FMath::Min(Least, Part);
	}
	return Least;
}

double FIronveilCameraRoom::GetHeadShare(double Ahead)
{
	return HeadTall / (2.0 * PictureUp * FMath::Max(Ahead, 1.0));
}

FVector2D FIronveilCameraRoom::GetAcross(const FVector& Head, const FVector& Place)
{
	const double Depth = FMath::Max(Head.X - Place.X, HeadRoom);
	return FVector2D((Place.Y - Head.Y) / Depth, (Place.Z - Head.Z) / Depth);
}

void FIronveilCameraRoom::NoteHead(const FVector& Head, const FVector& Place, float DeltaSeconds, bool bAfresh)
{
	NoteTooNear(Head.X - Place.X, HeadTooNear, HeadShownFrom, DeltaSeconds, bAfresh);
	Shown = GetAcross(Head, Place);
}

void FIronveilCameraRoom::NoteTooNear(double Distance, double Hidden, double Drawn, float DeltaSeconds, bool bAfresh)
{
	if (bAfresh || !bHeadTooNear)
	{
		bHeadTooNear = Distance < Hidden;
		ClearFor = 0.f;
		return;
	}
	ClearFor = Distance >= Drawn ? ClearFor + DeltaSeconds : 0.f;
	bHeadTooNear = ClearFor < HeadShownAfter;
}

void FIronveilCameraRoom::Soften(const FSearch& Search, const FVector& Head, FVector& Place, float DeltaSeconds) const
{
	const FVector2D Step = GetAcross(Head, Place) - Shown;
	const double Most = SlideFastest * DeltaSeconds;
	const double Size = Step.Size();
	if (bHeadTooNear || Size <= Most)
	{
		return;
	}
	const FVector2D Across = Shown + Step * (Most / Size);
	const double Depth = FMath::Max(Head.X - Place.X, HeadRoom);
	const FVector ToEye(-1.0, Across.X, Across.Y);
	const FVector Less(RoomBall - WallsLeast, 0.0, 0.0);
	const FVector From = Search.Pivot + Search.Arm.View.RotateVector(Head);
	const FVector To = Search.Pivot + Search.Arm.View.RotateVector(Head + ToEye * Depth + Less);
	if (SeesHeadFrom(Search, To))
	{
		Place = Head + ToEye * Depth;
		return;
	}
	// Nearer on the same line the head stays where it is in the picture and is only larger.
	FHitResult Hit;
	if (Search.World.SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(static_cast<float>(RoomBall)), Search.Params) && !Hit.bStartPenetrating)
	{
		const double Nearer = Head.X + Less.X - Search.Arm.View.UnrotateVector(Hit.Location - Search.Pivot).X - BallSlack;
		if (Nearer >= HeadRoom)
		{
			Place = Head + ToEye * Nearer;
		}
	}
}

void FIronveilCameraRoom::Slide(const FVector& Head, FVector& Place, float DeltaSeconds, bool bAfresh)
{
	const FVector2D Step = GetAcross(Head, Wanted) - GetAcross(Head, Place);
	Wanted = Place;
	if (bAfresh)
	{
		Slides = FVector2D::ZeroVector;
		return;
	}
	if (Step.SizeSquared() > FMath::Square(SlidesFrom))
	{
		Slides = Slides + Step;
	}
	const double Rest = Slides.Size();
	if (Rest > UE_KINDA_SMALL_NUMBER)
	{
		Slides = Slides * (1.0 - FMath::Min(Rest * (1.0 - FMath::Exp(-AcrossRate * DeltaSeconds)), SlideFastest * DeltaSeconds) / Rest);
		const double Depth = FMath::Max(Head.X - Place.X, HeadRoom);
		Place.Y += Slides.X * Depth;
		Place.Z += Slides.Y * Depth;
	}
}

FVector FIronveilCameraRoom::Find(const UWorld& World, const FArm& Arm, const FCollisionQueryParams& Params, float DeltaSeconds)
{
	const bool bAfresh = !LastPivot.IsSet() || FVector::DistSquared(LastPivot.GetValue(), Arm.Pivot) > FMath::Square(PutElsewhere);
	FSearch Search{ World, Params, Arm, Arm.Pivot, FVector(-Arm.Back, Arm.Aside.X, Arm.Aside.Y), {}, bAfresh ? Arm.Pivot : LastPivot.GetValue(), true };
	LastPivot = Arm.Pivot;
	bThroughWindow &= !bAfresh;
	bPaneMet = false;
	const FVector Head = Arm.View.UnrotateVector(Arm.Head.Get(FVector::ZeroVector));
	if (Arm.Head.IsSet())
	{
		SteadyHead = bAfresh ? Arm.Head.GetValue() : FMath::Lerp(SteadyHead, Arm.Head.GetValue(), 1.0 - FMath::Exp(-HeadSteadyRate * DeltaSeconds));
		Search.Head = Arm.View.UnrotateVector(SteadyHead);
	}

	FFound Found;
	Look(Search, Found);
	const double Whole = Arm.Back;
	const double Held = LeastOfLate(FMath::Min(Found.Best, LookAhead(Search, Found, bAfresh ? 0.f : DeltaSeconds)), DeltaSeconds, bAfresh);
	const double Goal = FMath::Min(Held, Whole);
	if (bAfresh || (Goal >= Whole && Back >= LastWhole - 0.5))
	{
		// With room the arm is as long as it is told to be, at once.
		Back = Goal;
		OutSpeed = 0.0;
	}
	else if (Goal < Back)
	{
		Back = FMath::Lerp(Back, Goal, 1.0 - FMath::Exp(-InRate * DeltaSeconds));
		OutSpeed = 0.0;
	}
	else
	{
		OutSpeed = FMath::Min3(OutSpeed + OutGathers * DeltaSeconds, OutFastest, (Goal - Back) * OutSlows + 40.0);
		Back = FMath::Min(Back + OutSpeed * DeltaSeconds, Goal);
	}
	if (Search.Head.IsSet() && !bHeadTooNear)
	{
		// Whoever turns round to the camera brings the head toward it: it draws back from that at once where it can.
		Back = FMath::Max(Back, FMath::Min(Found.Best, HeadRoom - FMath::Min(Head.X, Search.Head.GetValue().X)));
	}
	Back = FMath::Min3(Back, Found.Furthest, Whole);
	LastWhole = Whole;
	LastView = Arm.View;

	if (!Search.Head.IsSet())
	{
		const FVector Place = Search.Open * (Whole > 0.0 ? Back / Whole : 1.0);
		Slides = FVector2D::ZeroVector;
		Wanted = Place;
		NoteTooNear(Place.Size(), InBody, OutOfBodyFrom, DeltaSeconds, bAfresh);
		bThroughWindow &= bPaneMet;
		return Arm.Pivot + Arm.View.RotateVector(Place);
	}

	FVector Place = Search.Open;
	double Worth = 0.0;
	if (!Found.Walls.IsEmpty() || Back < Whole)
	{
		FVector Nearer;
		double NearerWorth = 0.0;
		Stand(Search, Found.Walls, Back, Place, Worth);
		if (Stand(Search, Found.Walls, Back - NearerBy, Nearer, NearerWorth) && NearerWorth > Worth)
		{
			// A wall's face just touched: a hair nearer it is not in the way at all.
			Place = Nearer;
			Back -= NearerBy;
		}
	}
	// Where another wall gives it another place, or as it goes in, it slides there, with the head inside the picture on every screen.
	Place.X = -Back;
	Slide(Head, Place, DeltaSeconds, bAfresh);
	const double Depth = FMath::Max(Head.X + Back, HeadRoom);
	Place.Y = FMath::Clamp(FMath::Min(Place.Y, FMath::Max(Wanted.Y, WidestAt(Search, Back))), Head.Y - HeadAsideMost * Depth, Head.Y + HeadAsideMost * Depth);
	Place.Z = FMath::Clamp(Place.Z, Head.Z - HeadOverMost * Depth, Head.Z + HeadUnderMost * Depth);
	// Right behind it the camera needs less room than the ball, which goes that much less far.
	const FVector Less(RoomBall - WallsLeast, 0.0, 0.0);
	FWall Wall;
	FVector Ball = Place;
	auto Settle = [&](FWalls& Walls, const FVector& From, int32 Turns)
	{
		Place = KeepOff(Walls, From, false);
		Ball = KeepOff(Walls, Place + Less, true);
		bool bIsFree = Found.Free.IsSet() && (Ball - Less).Equals(Found.Free.GetValue(), 0.5);
		for (int32 Turn = 0; Turn < Turns && !bIsFree; ++Turn)
		{
			bIsFree = !IsBlocked(Search, Ball, Wall);
			if (!bIsFree)
			{
				// Still on its way, past something that way back does not touch: off that as well.
				Add(Walls, Wall);
				Place = KeepOff(Walls, Place, false);
				Ball = KeepOff(Walls, Place + Less, true);
			}
		}
		return bIsFree;
	};
	// On its way it may stand where the walls of its new place say nothing of: before the wall whose door it is drawn into.
	const FVector Slid = Place;
	FWalls Beside;
	bool bFree = !Slides.IsNearlyZero(SlidesFrom) && Settle(Beside, Slid, 2);
	bFree = bFree || Settle(Found.Walls, Slid, 3);
	if (!bFree && IsBlocked(Search, Ball, Wall))
	{
		// As far as the ball comes.
		const double Share = (Ball | Wall.Out) < 0.0 ? FMath::Clamp(Wall.Ball / (Ball | Wall.Out), 0.0, 1.0) : 0.0;
		Place = KeepOff(Found.Walls, Ball * Share - Less, false);
	}
	if (!bAfresh)
	{
		Soften(Search, Head, Place, DeltaSeconds);
	}
	Back = FMath::Clamp(-Place.X, 0.0, Whole);
	Slides = FVector2D(Place.Y - Wanted.Y, Place.Z - Wanted.Z) * (1.0 / Depth);
	NoteHead(Head, Place, DeltaSeconds, bAfresh);
	bThroughWindow &= bPaneMet;
	return Arm.Pivot + Arm.View.RotateVector(Place);
}
