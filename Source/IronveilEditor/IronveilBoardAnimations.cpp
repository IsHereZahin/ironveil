#include "IronveilBoardAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Characters/IronveilAnimInstance.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropPoses.h"
#include "Engine/SkeletalMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"

/**
 * All of it is written in the seat's own space, as the left wall has it: X to the sitter's left, where the nose is, Y ahead
 * into the hold, Z up; 0 is on the floor under the seat's front edge (cm). A turn is three angles (degrees): to the right
 * seen from above, forward, the left side up. The right wall has the mirror image. The times are the keys' own: the knees
 * give at GoesDown, and a clip begins IronveilSitting::Lead before that.
 */
namespace IronveilBoardAnimationsDetail
{
	using namespace IronveilPoseCraft;

	constexpr float GoesDown = 0.7f;
	constexpr float Begins = GoesDown - IronveilSitting::Lead;
	constexpr float Loop = Begins + IronveilSitting::LoopFrom;

	/** The walk along the hold: a cycle of its steps, and when the foot toward the nose comes down for the last time in it. */
	constexpr float Cycle = IronveilSitting::WalkSeconds;
	constexpr float LastStride = -0.5f;
	/** So many cycles are written before that, for the clip of one of them to flow on at both its ends. */
	constexpr int32 CyclesBefore = 2;

	struct FTrunkKey
	{
		float Time;
		FVector Hips;
		FVector HipsTurn;
		/** The back's, over the hips. */
		FVector Back;
	};

	struct FLookKey
	{
		float Time;
		/** Of the face, whatever the back does. */
		FVector Look;
	};

	struct FFootKey
	{
		float Time;
		/** Where the ball of the foot is, Z from where it stands. */
		FVector Ball;
		/** The heel over the toes, the toes to the right of ahead, the knee outward of that (degrees). */
		FVector Turn;
	};

	/** What a hand is at. */
	enum class ESpot : uint8
	{
		/** Swinging beside the body. */
		Swing,
		/** Round the tube along the seat's front edge, beside the thigh. */
		Frame,
		Thigh,
		Knee,
		/** Round the harness' strap on the chest. */
		Strap,
		/** In the other hand, between the knees. */
		Clasp,
		/** Held up to be looked at. */
		Watch,
	};

	struct FHandKey
	{
		float Time;
		ESpot Spot;
		/** The fingers: 0 loose, 1 a fist. */
		float Grip;
		/** Off the spot: to the hand's own side, ahead and up, or along what it is at. */
		FVector Off = FVector::ZeroVector;
		/** How far round the hand goes on its way here from the key before. */
		FVector Arc = FVector::ZeroVector;
	};

	/** One way to sit down and to sit. Nose and tail: the side of the body toward each. */
	struct FWay
	{
		float LoopSeconds = 0.f;
		/** How often it breathes in a loop. */
		int32 Breaths = 0;
		TArray<FTrunkKey> Trunk;
		TArray<FLookKey> Look;
		TArray<FFootKey> NoseFoot;
		TArray<FFootKey> TailFoot;
		TArray<FHandKey> NoseHand;
		TArray<FHandKey> TailHand;
	};

	/** The same again at another time: held till then, or come back to. */
	FTrunkKey At(float Time, FTrunkKey Key)
	{
		Key.Time = Time;
		return Key;
	}

	/** Any seat of a wall: the last steps are the same to each. */
	int32 GetSeatOf(bool bLeftWall) { return IronveilDeparture::SeatCount / 2 + (bLeftWall ? -1 : 0); }

	/** Where the game has a body's own place at a time of the keys, seen from its seat: it is moved there, the clip only holds the body about it. */
	FTransform GetOwnPlace(int32 Seat, float Time)
	{
		FIronveilBoarder Boarder;
		Boarder.From = IronveilDeparture::ToWorld(IronveilDeparture::Waiting);
		Boarder.Seat = static_cast<int8>(Seat);
		Boarder.RampAt = 3.f;
		const double SitsAt = IronveilDeparture::BoardingFrom + IronveilDeparture::BoarderAt(Boarder, IronveilDeparture::BoardingFrom).SitsIn;
		const double Seconds = SitsAt - GoesDown + Time;
		const FIronveilBoarderPose Pose = IronveilDeparture::BoarderAt(Boarder, Seconds);
		const FTransform Here = FTransform(Pose.Facing, Pose.Feet).GetRelativeTransform(IronveilDeparture::SeatInAircraft(Seat) * IronveilDeparture::AircraftAt(Seconds).Place);
		// From an actor's space (X ahead, Y to the right) to a body's.
		return FTransform(Here.GetRotation(), FVector(-Here.GetLocation().Y, Here.GetLocation().X, Here.GetLocation().Z));
	}

	/** The same on the way along the hold, walked evenly before the clip begins, however far that is. */
	FTransform GetWalkedPlace(int32 Seat, float Time)
	{
		FTransform Place = GetOwnPlace(Seat, FMath::Max(Time, Begins));
		Place.AddToTranslation(FVector(FMath::Min(Time - Begins, 0.f) * IronveilSitting::WalkStride / Cycle, 0.0, 0.0));
		return Place;
	}

	/** Where and when a foot comes down on the way along the hold, its toes to the right of ahead (degrees). */
	struct FTread
	{
		float Time;
		double X;
		double Y;
		double Toes;
	};

	/** A step of the walk: down on the heel, over the foot, off the toes, and through to where the foot comes down next. */
	void AddStep(TArray<FFootKey>& Foot, const FTread& From, const FTread& To)
	{
		/** At a share of the step's time: how much of the way it has gone (and cm more), how high the ball of the foot is, and the heel over the toes. */
		struct FMoment
		{
			float Time;
			double Way;
			double More;
			double Height;
			double Heel;
		};
		static const FMoment Moments[] = {
			{ 0.f, 0.0, -1.0, 5.6, -18.0 }, { 0.09f, 0.0, 0.0, 0.0, 0.0 }, { 0.36f, 0.0, 0.0, 0.0, 2.0 }, { 0.5f, 0.0, 0.0, 0.0, 32.0 }, { 0.59f, 0.0, 0.5, 0.0, 60.0 },
			{ 0.67f, 0.1, 0.0, 8.0, 62.0 }, { 0.8f, 0.55, 0.0, 7.5, 22.0 }, { 0.92f, 0.93, 0.0, 6.5, -10.0 } };
		for (const FMoment& Moment : Moments)
		{
			Foot.Add({ FMath::Lerp(From.Time, To.Time, Moment.Time),
				{ FMath::Lerp(From.X, To.X, Moment.Way) + Moment.More, FMath::Lerp(From.Y, To.Y, Moment.Way), Moment.Height },
				{ Moment.Heel, FMath::Lerp(From.Toes, To.Toes, Moment.Way), 0.0 } });
		}
	}

	/** A foot's steps up to the one before Last, the cycles before it and it itself. */
	void AddWalk(TArray<FFootKey>& Foot, const FTread& Walked, const FTread& Last)
	{
		auto Before = [&Walked](int32 Cycles) { return FTread{ Walked.Time - Cycles * Cycle, Walked.X - Cycles * IronveilSitting::WalkStride, Walked.Y, Walked.Toes }; };
		for (int32 Cycles = CyclesBefore; Cycles > 0; --Cycles)
		{
			AddStep(Foot, Before(Cycles), Before(Cycles - 1));
		}
		AddStep(Foot, Walked, Last);
	}

	/**
	 * The trunk over walking legs. The hips are lowest with both feet down, over the foot that stands and turned with the
	 * one ahead, the shoulders against them. Share: how much of all that is left.
	 */
	FTrunkKey WalkTrunk(float Time, double Share)
	{
		const float Phase = (Time - LastStride) / Cycle;
		const FVector Own = GetWalkedPlace(GetSeatOf(true), Time).GetLocation();
		FTrunkKey Key;
		Key.Time = Time;
		Key.Hips = FVector(Own.X - 2.2, Own.Y - Share * 1.8 * Wave(Phase - 0.3f), 91.2 - Share * 2.0 * Wave(2.f * (Phase - 0.06f)));
		Key.HipsTurn = FVector(-90.0 + Share * 6.0 * Wave(Phase + 0.02f), 4.0, Share * 3.0 * Wave(Phase - 0.17f));
		Key.Back = FVector(Share * -11.0 * Wave(Phase), 7.0, Share * -3.4 * Wave(Phase - 0.17f));
		return Key;
	}

	/** The arms swing against the legs: each is back as the foot of its own side comes down. */
	void AddSwings(TArray<FHandKey>& Hand, bool bNose)
	{
		constexpr float Late = 0.02f;
		constexpr float Loose = 0.35f;
		for (int32 Step = -2 * CyclesBefore; Step <= 0; ++Step)
		{
			const bool bBack = (Step % 2 == 0) == bNose;
			Hand.Add({ LastStride + Step * Cycle * 0.5f + Late, ESpot::Swing, Loose, bBack ? FVector(5.0, -22.0, -14.0) : FVector(3.0, 10.0, -12.0) });
		}
	}

	/**
	 * What all share. Out of the walk two shorter steps with a look at the seat; the foot toward the nose comes down across
	 * the way, the other goes round on its ball and is set down beside it, the back to the wall; the head turns first, and
	 * looks back for the seat as the hips go down. From 0.7 the knees give; at 1.19 the seat takes the weight.
	 * Deep: how much farther than most the back goes forward on the way down (degrees). Aside: over to the hand at the frame (cm).
	 */
	FWay ComeDown(double Deep, double Aside)
	{
		const double Bow = Deep * 0.5;
		FWay Way;
		constexpr int32 KeysInCycle = 8;
		for (int32 Key = -CyclesBefore * KeysInCycle; Key <= 3; ++Key)
		{
			Way.Trunk.Add(WalkTrunk(LastStride + Key * Cycle / KeysInCycle, 1.0));
		}
		Way.Trunk.Append({
			WalkTrunk(-0.04f, 0.8),
			{ 0.12f, { -31.5, 51.2, 91.6 }, { -82.0, 3.0, 2.0 }, { 5.0, 6.0, -1.0 } },
			{ 0.3f, { -10.0, 44.5, 90.0 }, { -52.0, 3.0, 2.0 }, { 7.0, 5.0, -1.0 } },
			{ 0.45f, { 1.0, 35.5, 89.5 }, { -24.0, 4.0, 1.0 }, { 5.0, 6.0, -1.0 } },
			{ 0.6f, { 3.0, 27.5, 89.0 }, { -7.0, 7.0, 0.0 }, { 2.0, 7.0, 0.0 } },
			{ 0.72f, { 1.0, 21.0, 86.5 }, { -1.0, 13.0, 0.0 }, { 0.0, 9.0, 0.0 } },
			{ 0.9f, { -Aside * 0.5, 9.0, 78.0 }, { 0.0, 24.0 + Bow, 0.0 }, { 0.0, 13.0 + Bow, 0.0 } },
			{ 1.05f, { -Aside, -1.0, 68.5 }, { 0.0, 28.0 + Bow, -Aside }, { 0.0, 15.0 + Bow, 0.0 } },
			{ 1.19f, { -Aside, -9.0, 60.8 }, { 0.0, 24.0 + Bow, -Aside }, { 0.0, 15.0 + Bow, 0.0 } },
			{ 1.28f, { -Aside * 0.5, -11.0, 58.3 }, { 0.0, 15.0 + Bow, -Aside * 0.5 }, { 0.0, 14.0 + Bow, 0.0 } },
		});
		Way.Look = {
			{ -0.48f, { -90.0, 9.0, 0.0 } },
			{ -0.18f, { -124.0, 22.0, 2.0 } },
			{ 0.f, { -126.0, 24.0, 2.0 } },
			{ 0.16f, { -98.0, 18.0, 0.0 } },
			{ 0.35f, { -50.0, 14.0, 0.0 } },
			{ 0.55f, { 5.0, 14.0, 0.0 } },
			{ 0.8f, { 34.0, 30.0, 0.0 } },
			{ 1.05f, { 30.0, 34.0, 0.0 } },
			{ 1.3f, { 8.0, 16.0, 0.0 } },
		};
		AddWalk(Way.NoseFoot, { LastStride, -79.0, 45.5, -95.0 }, { 0.3f, 13.0, 31.0, -32.0 });
		Way.NoseFoot.Append({
			{ 0.3f, { 13.0, 31.0, 0.0 }, { 4.0, -32.0, 0.0 } },
			{ 0.4f, { 13.0, 31.0, 0.0 }, { 0.0, -24.0, 2.0 } },
			{ 0.62f, { 13.0, 31.0, 0.0 }, { 3.0, -10.0, 5.0 } },
			{ 0.72f, { 13.0, 31.0, 0.0 }, { 0.0, -10.0, 7.0 } },
		});
		AddWalk(Way.TailFoot, { LastStride - Cycle * 0.5f, -158.0, 58.5, -85.0 }, { -0.09f, -26.0, 60.0, -84.0 });
		Way.TailFoot.Append({
			{ -0.09f, { -27.0, 60.0, 5.0 }, { -15.0, -84.0, 0.0 } },
			{ -0.02f, { -26.0, 60.0, 0.0 }, { 0.0, -84.0, 0.0 } },
			{ 0.22f, { -26.0, 60.0, 0.0 }, { 8.0, -70.0, 0.0 } },
			{ 0.36f, { -25.0, 59.0, 0.0 }, { 34.0, -48.0, 2.0 } },
			{ 0.5f, { -21.0, 42.0, 6.0 }, { 38.0, -10.0, 4.0 } },
			{ 0.64f, { -14.0, 28.0, 0.0 }, { 16.0, 11.0, 6.0 } },
			{ 0.76f, { -14.0, 28.0, 0.0 }, { 0.0, 11.0, 7.0 } },
		});
		AddSwings(Way.NoseHand, true);
		Way.NoseHand.Append({
			{ -0.07f, ESpot::Swing, 0.35f, { 4.0, 8.0, -9.0 } },
			{ 0.25f, ESpot::Swing, 0.3f, { 3.0, -9.0, -8.0 } },
			{ 0.62f, ESpot::Swing, 0.25f, { 3.0, 6.0, 2.0 } },
		});
		AddSwings(Way.TailHand, false);
		Way.TailHand.Append({
			{ -0.07f, ESpot::Swing, 0.35f, { 5.0, -16.0, -11.0 } },
			{ 0.3f, ESpot::Swing, 0.3f, { 3.0, 5.0, -4.0 } },
			{ 0.6f, ESpot::Swing, 0.15f, { 5.0, -10.0, -4.0 } },
		});
		return Way;
	}

	/** Down on one hand, then both at the harness' straps. A look toward the tail, and a strap pulled tight, twice. */
	FWay AtTheStraps()
	{
		const FTrunkKey Seated{ 0.f, { 0.0, -11.5, 59.6 }, { 0.0, -11.0, 0.0 }, { 0.0, 10.0, 0.0 } };
		FWay Way = ComeDown(0.0, 1.5);
		Way.LoopSeconds = 7.2f;
		Way.Breaths = 3;
		Way.Trunk.Append({
			{ 1.4f, { 0.0, -11.5, 60.2 }, { 0.0, 1.0, 0.0 }, { 0.0, 12.0, 0.0 } },
			At(1.58f, Seated),
			At(Loop, Seated),
			At(Loop + 0.7f, Seated),
			{ Loop + 1.3f, { 0.0, -11.5, 59.6 }, { 1.0, -11.0, 0.0 }, { 8.0, 10.0, 0.0 } },
			{ Loop + 2.2f, { 0.0, -11.5, 59.6 }, { 1.0, -11.0, 0.0 }, { 8.0, 10.0, 0.0 } },
			At(Loop + 3.f, Seated),
			{ Loop + 4.f, { 0.0, -11.5, 59.6 }, { 0.0, -10.0, 0.0 }, { 0.0, 13.0, 0.0 } },
			{ Loop + 5.2f, { 0.0, -11.5, 59.6 }, { 0.0, -10.0, 0.0 }, { 0.0, 13.0, 0.0 } },
			At(Loop + 6.f, Seated),
			At(Loop + 7.2f, Seated),
		});
		Way.Look.Append({
			{ 1.6f, { 0.0, 2.0, 0.0 } },
			{ 2.1f, { -6.0, 8.0, 0.0 } },
			{ Loop, { 0.0, 4.0, 0.0 } },
			{ Loop + 0.6f, { 0.0, 4.0, 0.0 } },
			{ Loop + 1.15f, { 58.0, 6.0, 2.0 } },
			{ Loop + 2.1f, { 52.0, 5.0, 2.0 } },
			{ Loop + 2.8f, { 4.0, 4.0, 0.0 } },
			{ Loop + 3.6f, { 6.0, 6.0, 0.0 } },
			{ Loop + 4.1f, { -14.0, 34.0, 0.0 } },
			{ Loop + 5.f, { -12.0, 32.0, 0.0 } },
			{ Loop + 5.7f, { 0.0, 6.0, 0.0 } },
			{ Loop + 6.2f, { 0.0, 4.0, 0.0 } },
			{ Loop + 7.2f, { 0.0, 4.0, 0.0 } },
		});
		Way.NoseHand.Append({
			{ 1.f, ESpot::Thigh, 0.1f, { 0.0, 2.0, 0.0 }, { 2.0, 0.0, 4.0 } },
			{ 1.42f, ESpot::Thigh, 0.1f, { 0.0, -2.0, 0.0 } },
			{ 1.95f, ESpot::Strap, 0.85f, FVector::ZeroVector, { 2.0, 6.0, 0.0 } },
			{ Loop + 4.f, ESpot::Strap, 0.85f },
			{ Loop + 4.22f, ESpot::Strap, 1.f, { 1.0, 1.0, -5.0 } },
			{ Loop + 4.4f, ESpot::Strap, 0.9f, { 0.0, 0.0, -1.0 } },
			{ Loop + 4.62f, ESpot::Strap, 1.f, { 1.0, 1.0, -6.0 } },
			{ Loop + 5.1f, ESpot::Strap, 0.85f },
			{ Loop + 7.2f, ESpot::Strap, 0.85f },
		});
		Way.TailHand.Append({
			{ 1.08f, ESpot::Frame, 0.35f, FVector::ZeroVector, { 3.0, -3.0, 2.0 } },
			{ 1.45f, ESpot::Frame, 0.4f },
			{ 2.05f, ESpot::Strap, 0.85f, FVector::ZeroVector, { 3.0, 8.0, 0.0 } },
			{ Loop + 7.2f, ESpot::Strap, 0.85f },
		});
		return Way;
	}

	/** Down on both hands, the hips pushed home on them and a foot set forward; then the hands lie on the thighs. A look to the nose, a word to the neighbour. */
	FWay HandsOnThighs()
	{
		const FTrunkKey Seated{ 0.f, { 0.0, -11.5, 59.6 }, { 0.0, -14.0, 0.0 }, { 0.0, 14.0, 0.0 } };
		FWay Way = ComeDown(-6.0, 0.0);
		Way.LoopSeconds = 6.4f;
		Way.Breaths = 2;
		Way.Trunk.Append({
			{ 1.4f, { 0.0, -9.5, 60.4 }, { 0.0, 4.0, 0.0 }, { 0.0, 12.0, 0.0 } },
			{ 1.56f, { 0.0, -9.5, 60.0 }, { 0.0, 5.0, 0.0 }, { 0.0, 12.0, 0.0 } },
			{ 1.74f, { 0.0, -10.8, 61.6 }, { 0.0, 6.0, 0.0 }, { 0.0, 11.0, 0.0 } },
			At(1.94f, Seated),
			At(Loop, Seated),
			At(Loop + 1.f, Seated),
			{ Loop + 1.8f, { -0.8, -11.5, 59.7 }, { -2.0, -14.0, 1.6 }, { -6.0, 14.0, -2.0 } },
			{ Loop + 3.4f, { -0.8, -11.5, 59.7 }, { -2.0, -14.0, 1.6 }, { -4.0, 14.0, -2.0 } },
			{ Loop + 4.4f, { 0.5, -11.5, 59.6 }, { 1.0, -13.0, -0.8 }, { 2.0, 15.0, 1.0 } },
			At(Loop + 5.6f, Seated),
			At(Loop + 6.4f, Seated),
		});
		Way.Look.Append({
			{ 1.6f, { 0.0, 6.0, 0.0 } },
			{ 2.f, FVector::ZeroVector },
			{ Loop, { 0.0, 5.0, 0.0 } },
			{ Loop + 0.7f, { 0.0, 5.0, 0.0 } },
			{ Loop + 1.4f, { -48.0, 2.0, -2.0 } },
			{ Loop + 2.6f, { -44.0, 3.0, -2.0 } },
			{ Loop + 3.3f, { 6.0, 8.0, 1.0 } },
			{ Loop + 3.9f, { 24.0, 10.0, 2.0 } },
			{ Loop + 4.7f, { 20.0, 9.0, 1.0 } },
			{ Loop + 5.5f, { 0.0, 5.0, 0.0 } },
			{ Loop + 6.4f, { 0.0, 5.0, 0.0 } },
		});
		Way.NoseHand.Append({
			{ 1.06f, ESpot::Frame, 0.35f, FVector::ZeroVector, { 3.0, -3.0, 2.0 } },
			{ 1.8f, ESpot::Frame, 0.4f },
			{ 2.28f, ESpot::Thigh, 0.12f, { 0.0, 3.0, 0.0 }, { 1.0, 2.0, 4.0 } },
			{ Loop + 3.2f, ESpot::Thigh, 0.12f, { 0.0, 3.0, 0.0 } },
			{ Loop + 3.8f, ESpot::Thigh, 0.12f, { 0.0, 9.0, 0.0 } },
			{ Loop + 4.6f, ESpot::Thigh, 0.12f, { 0.0, 3.0, 0.0 } },
			{ Loop + 6.4f, ESpot::Thigh, 0.12f, { 0.0, 3.0, 0.0 } },
		});
		Way.TailHand.Append({
			{ 1.11f, ESpot::Frame, 0.35f, FVector::ZeroVector, { 3.0, -3.0, 2.0 } },
			{ 1.86f, ESpot::Frame, 0.4f },
			{ 2.42f, ESpot::Thigh, 0.15f, { 0.0, 6.0, 0.0 }, { 1.0, 2.0, 4.0 } },
			{ Loop + 6.4f, ESpot::Thigh, 0.15f, { 0.0, 6.0, 0.0 } },
		});
		Way.TailFoot.Append({
			{ 1.95f, { -14.0, 28.0, 0.0 }, { 0.0, 11.0, 7.0 } },
			{ 2.06f, { -14.5, 32.0, 2.0 }, { 8.0, 12.0, 8.0 } },
			{ 2.2f, { -15.0, 36.0, 0.0 }, { 0.0, 13.0, 9.0 } },
		});
		return Way;
	}

	/** Down on one hand and still bent forward: the forearms on the thighs, the hands together. Up for a look toward the tail, and down again. */
	FWay BentForward()
	{
		const FTrunkKey Seated{ 0.f, { 0.0, -10.0, 59.8 }, { 0.0, 12.0, 0.0 }, { 0.0, 24.0, 0.0 } };
		FWay Way = ComeDown(4.0, 1.5);
		Way.LoopSeconds = 8.f;
		Way.Breaths = 3;
		Way.Trunk.Append({
			{ 1.42f, { 0.0, -10.0, 60.3 }, { 0.0, 8.0, 0.0 }, { 0.0, 16.0, 0.0 } },
			At(1.75f, Seated),
			At(Loop, Seated),
			At(Loop + 1.4f, Seated),
			{ Loop + 2.2f, { 0.0, -10.0, 59.8 }, { 1.0, 9.0, 0.0 }, { 6.0, 20.0, 0.0 } },
			{ Loop + 3.6f, { 0.0, -10.0, 59.8 }, { 1.0, 9.0, 0.0 }, { 6.0, 20.0, 0.0 } },
			At(Loop + 4.6f, Seated),
			{ Loop + 6.f, { 0.0, -10.0, 59.8 }, { -1.0, 12.0, 0.8 }, { -3.0, 25.0, -1.0 } },
			At(Loop + 7.2f, Seated),
			At(Loop + 8.f, Seated),
		});
		Way.Look.Append({
			{ 1.7f, { 0.0, 20.0, 0.0 } },
			{ 2.2f, { 0.0, 30.0, 0.0 } },
			{ Loop, { 0.0, 30.0, 0.0 } },
			{ Loop + 1.2f, { 0.0, 31.0, 0.0 } },
			{ Loop + 1.9f, { 40.0, 6.0, 2.0 } },
			{ Loop + 3.4f, { 46.0, 5.0, 2.0 } },
			{ Loop + 4.2f, { 6.0, 24.0, 0.0 } },
			{ Loop + 5.2f, { -10.0, 32.0, -2.0 } },
			{ Loop + 6.4f, { -4.0, 30.0, -1.0 } },
			{ Loop + 7.2f, { 0.0, 30.0, 0.0 } },
			{ Loop + 8.f, { 0.0, 30.0, 0.0 } },
		});
		Way.NoseHand.Append({
			{ 1.f, ESpot::Knee, 0.15f, FVector::ZeroVector, { 2.0, 0.0, 4.0 } },
			{ 1.5f, ESpot::Knee, 0.15f },
			{ 2.f, ESpot::Clasp, 0.45f, FVector::ZeroVector, { 2.0, 3.0, 2.0 } },
			{ Loop + 5.f, ESpot::Clasp, 0.45f },
			{ Loop + 5.4f, ESpot::Clasp, 0.6f, { 0.0, -1.0, -1.5 } },
			{ Loop + 5.9f, ESpot::Clasp, 0.45f },
			{ Loop + 8.f, ESpot::Clasp, 0.45f },
		});
		Way.TailHand.Append({
			{ 1.08f, ESpot::Frame, 0.35f, FVector::ZeroVector, { 3.0, -3.0, 2.0 } },
			{ 1.45f, ESpot::Frame, 0.4f },
			{ 2.1f, ESpot::Clasp, 0.5f, { 0.0, 1.5, -2.5 }, { 3.0, 5.0, 11.0 } },
			{ Loop + 5.f, ESpot::Clasp, 0.5f, { 0.0, 1.5, -2.5 } },
			{ Loop + 5.4f, ESpot::Clasp, 0.65f, { 0.0, 0.5, -4.0 } },
			{ Loop + 5.9f, ESpot::Clasp, 0.5f, { 0.0, 1.5, -2.5 } },
			{ Loop + 8.f, ESpot::Clasp, 0.5f, { 0.0, 1.5, -2.5 } },
		});
		return Way;
	}

	/** Down on one hand, which keeps hold of the frame. A look at the height on the other wrist, one toward the nose. */
	FWay HoldingOn()
	{
		const FTrunkKey Seated{ 0.f, { -0.8, -11.5, 59.6 }, { 2.0, -14.0, -1.0 }, { 2.0, 15.0, 1.0 } };
		FWay Way = ComeDown(2.0, 2.5);
		Way.LoopSeconds = 6.8f;
		Way.Breaths = 2;
		Way.Trunk.Append({
			{ 1.4f, { -0.8, -11.5, 60.4 }, { 0.0, 2.0, -1.0 }, { 0.0, 12.0, 1.0 } },
			At(1.6f, Seated),
			At(Loop, Seated),
			At(Loop + 1.6f, Seated),
			{ Loop + 2.2f, { -0.8, -11.5, 59.6 }, { 2.0, -13.0, -1.0 }, { 5.0, 20.0, 1.0 } },
			{ Loop + 3.6f, { -0.8, -11.5, 59.6 }, { 2.0, -13.0, -1.0 }, { 5.0, 20.0, 1.0 } },
			At(Loop + 4.4f, Seated),
			At(Loop + 6.8f, Seated),
		});
		Way.Look.Append({
			{ 1.6f, { 0.0, 2.0, 0.0 } },
			{ 2.2f, { 14.0, 6.0, 0.0 } },
			{ Loop, { 10.0, 5.0, 0.0 } },
			{ Loop + 1.5f, { 10.0, 5.0, 0.0 } },
			{ Loop + 2.1f, { -6.0, 34.0, 3.0 } },
			{ Loop + 3.4f, { -6.0, 35.0, 3.0 } },
			{ Loop + 4.1f, { 0.0, 6.0, 0.0 } },
			{ Loop + 4.7f, { -30.0, 4.0, -1.0 } },
			{ Loop + 5.6f, { -28.0, 4.0, -1.0 } },
			{ Loop + 6.3f, { 10.0, 5.0, 0.0 } },
			{ Loop + 6.8f, { 10.0, 5.0, 0.0 } },
		});
		Way.NoseHand.Append({
			{ 1.f, ESpot::Thigh, 0.1f, { 0.0, 2.0, 0.0 }, { 2.0, 0.0, 4.0 } },
			{ 1.5f, ESpot::Thigh, 0.1f },
			{ 2.f, ESpot::Thigh, 0.15f, { 0.0, 4.0, 0.0 }, { 0.0, 0.0, 1.5 } },
			{ Loop + 1.5f, ESpot::Thigh, 0.15f, { 0.0, 4.0, 0.0 } },
			{ Loop + 2.15f, ESpot::Watch, 0.4f, FVector::ZeroVector, { 2.0, 2.0, 0.0 } },
			{ Loop + 3.5f, ESpot::Watch, 0.45f },
			{ Loop + 4.2f, ESpot::Thigh, 0.15f, { 0.0, 4.0, 0.0 }, { 2.0, 0.0, 3.0 } },
			{ Loop + 6.8f, ESpot::Thigh, 0.15f, { 0.0, 4.0, 0.0 } },
		});
		Way.TailHand.Append({
			{ 1.08f, ESpot::Frame, 0.35f, FVector::ZeroVector, { 3.0, -3.0, 2.0 } },
			{ Loop + 6.8f, ESpot::Frame, 0.4f },
		});
		Way.NoseFoot.Append({
			{ 1.62f, { 13.0, 31.0, 0.0 }, { 0.0, -10.0, 7.0 } },
			{ 1.74f, { 14.0, 34.0, 2.0 }, { 6.0, -13.0, 8.0 } },
			{ 1.88f, { 15.0, 37.0, 0.0 }, { 0.0, -16.0, 9.0 } },
		});
		return Way;
	}

	/** Part of a row of keys at a time: on through them without slowing, at rest at the first and the last. */
	template <typename KeyType>
	FVector Follow(const TArray<KeyType>& Keys, float Time, FVector KeyType::* Part)
	{
		if (Time <= Keys[0].Time)
		{
			return Keys[0].*Part;
		}
		if (Time >= Keys.Last().Time)
		{
			return Keys.Last().*Part;
		}
		int32 From = 0;
		while (Keys[From + 1].Time <= Time)
		{
			++From;
		}
		const double Seconds = Keys[From + 1].Time - Keys[From].Time;
		FVector Result;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			auto Slope = [&](int32 Key) { return ((Keys[Key + 1].*Part)[Axis] - (Keys[Key].*Part)[Axis]) / (Keys[Key + 1].Time - Keys[Key].Time); };
			const double Here = Slope(From);
			const double Leaving = From > 0 ? SlopeThrough(Slope(From - 1), Here) : 0.0;
			const double Arriving = From + 2 < Keys.Num() ? SlopeThrough(Here, Slope(From + 1)) : 0.0;
			Result[Axis] = FMath::CubicInterp((Keys[From].*Part)[Axis], Leaving * Seconds, (Keys[From + 1].*Part)[Axis], Arriving * Seconds, (Time - Keys[From].Time) / Seconds);
		}
		return Result;
	}

	/** Where a hand is at a spot: its wrist, and the ways the elbow (from the shoulder), the fingers and the thumb point. */
	struct FHeld
	{
		FVector Wrist;
		FVector Elbow;
		/** Zero: the hand stays in line with its forearm. */
		FVector Fingers = FVector::ZeroVector;
		FVector Thumb = FVector::ZeroVector;
	};

	/** Poses a body on a seat of one wall. */
	class FSitter
	{
	public:
		FSitter(const FReferenceSkeleton& InBones, const FPose& InLooseHands, bool bInLeftWall)
			: Bones(InBones)
			, LooseHands(InLooseHands)
			, Rest(InBones)
			, bLeftWall(bInLeftWall)
			, Mirror(bInLeftWall ? 1.0 : -1.0)
		{
		}

		/** In the seat's space. */
		FPose GetPose(const FWay& Way, float Time, FShortfall& Short) const
		{
			const FVector HipsTurn = Turned(Follow(Way.Trunk, Time, &FTrunkKey::HipsTurn));
			const FVector Back = Turned(Follow(Way.Trunk, Time, &FTrunkKey::Back));
			const float Breath = GetBreath(Way, Time);
			FPose Pose(Bones);
			Pose.CopyBelow(TEXT("hand_l"), LooseHands);
			Pose.CopyBelow(TEXT("hand_r"), LooseHands);

			Pose.Shift(TEXT("pelvis"), Placed(Follow(Way.Trunk, Time, &FTrunkKey::Hips)) - Pose.Position(TEXT("pelvis")));
			Pose.Turn(TEXT("pelvis"), Roll(HipsTurn.Z) * Lift(-HipsTurn.Y));
			for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
			{
				Pose.Turn(Bone, Twist(Back.X / 3.0) * Roll(Back.Z / 3.0) * Lift(-(Back.Y - Breath) / 3.0));
			}
			Pose.Turn(TEXT("pelvis"), Twist(HipsTurn.X));
			const float ChestFaces = HipsTurn.X + Back.X;
			TurnHead(Pose, Turned(Follow(Way.Look, Time, &FLookKey::Look)), ChestFaces, HipsTurn.Y + Back.Y);
			for (const bool bNose : { true, false })
			{
				PlaceLeg(Pose, bNose == bLeftWall, bNose ? Way.NoseFoot : Way.TailFoot, Time, HipsTurn.X, Short);
			}

			// Breathing in, the chest comes up and the shoulders with it.
			constexpr float ShouldersRise = 0.9f;
			const FQuat Chest = Twist(ChestFaces);
			for (const bool bLeft : { true, false })
			{
				Pose.Turn(Sided(TEXT("clavicle"), bLeft), Chest * Roll((bLeft ? 1.f : -1.f) * Breath * ShouldersRise) * Chest.Inverse());
			}
			const float ArmsFace = HipsTurn.X + Back.X * 0.5;
			for (const bool bNose : { true, false })
			{
				PlaceHand(Pose, bNose == bLeftWall, bNose ? Way.NoseHand : Way.TailHand, Time, ArmsFace, Short);
			}
			return Pose;
		}

	private:
		FVector Placed(const FVector& Place) const { return FVector(Place.X * Mirror, Place.Y, Place.Z); }
		FVector Turned(const FVector& Angles) const { return FVector(Angles.X * Mirror, Angles.Y, Angles.Z * Mirror); }

		/** How far the breath straightens the back (degrees); it settles after the way down. */
		static float GetBreath(const FWay& Way, float Time)
		{
			constexpr float Deep = 1.3f;
			return Deep * FMath::Sin(2.f * UE_PI * (Time - Loop) * Way.Breaths / Way.LoopSeconds) * FMath::SmoothStep(1.5f, 2.3f, Time);
		}

		/** The neck goes a part of the way, the head all of it. */
		void TurnHead(FPose& Pose, const FVector& Look, float ChestFaces, float ChestDown) const
		{
			constexpr float NeckShare = 0.22f;
			const FQuat Chest = Twist(ChestFaces);
			for (const TCHAR* Bone : { TEXT("neck_01"), TEXT("neck_02") })
			{
				Pose.Turn(Bone, Chest * Twist((Look.X - ChestFaces) * NeckShare) * Lift(-(Look.Y - ChestDown) * NeckShare) * Chest.Inverse());
			}
			Pose.Orient(TEXT("head"), Twist(Look.X) * Roll(Look.Z) * Lift(-Look.Y) * Rest.Transform(TEXT("head")).GetRotation());
		}

		void PlaceLeg(FPose& Pose, bool bLeft, const TArray<FFootKey>& Keys, float Time, float HipsFace, FShortfall& Short) const
		{
			const FVector Ball = Placed(Follow(Keys, Time, &FFootKey::Ball));
			const FVector Turn = Follow(Keys, Time, &FFootKey::Turn);
			const float Heel = Turn.X;
			const float Toes = Turn.Y * Mirror;
			const FSole Sole(Rest, bLeft, 0.f, Toes);
			// The knee goes between where the hips and the toes point.
			const float Knee = (Toes + HipsFace) * 0.5f + (bLeft ? -Turn.Z : Turn.Z);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Ball, Heel), Twist(Knee).RotateVector(FVector(0.f, 120.f, 25.f)), Short);
			Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(Heel));
			// Under a raised heel the toes stay flat on the floor.
			constexpr float ToesBend = 40.f;
			constexpr float ToesLeaveAt = 6.f;
			const float Flat = FMath::Clamp(Heel, 0.f, ToesBend) * (1.f - FMath::Clamp(Ball.Z / ToesLeaveAt, 0.0, 1.0));
			Pose.Turn(Sided(TEXT("ball"), bLeft), Twist(Toes) * Lift(Flat) * Twist(-Toes));
		}

		void PlaceHand(FPose& Pose, bool bLeft, const TArray<FHandKey>& Keys, float Time, float Faces, FShortfall& Short) const
		{
			int32 Next = 1;
			while (Next < Keys.Num() - 1 && Time >= Keys[Next].Time)
			{
				++Next;
			}
			const FHandKey& Before = Keys[Next - 1];
			const FHandKey& After = Keys[Next];
			const float Share = FMath::SmoothStep(Before.Time, After.Time, Time);
			const FHeld From = Find(Pose, Before, bLeft, Faces);
			const FHeld To = Find(Pose, After, bLeft, Faces);
			const FVector Wrist = FMath::Lerp(From.Wrist, To.Wrist, Share) + Side(After.Arc, bLeft) * (4.f * Share * (1.f - Share));

			const FName HandBone = Sided(TEXT("hand"), bLeft);
			ReachArm(Pose, bLeft, Wrist, FMath::Lerp(From.Elbow, To.Elbow, Share), Short);
			const FQuat InLine = Pose.Transform(HandBone).GetRotation();
			const FQuat Open = FRotationMatrix::MakeFromXY(Rest.Position(Sided(TEXT("middle_01"), bLeft)) - Rest.Position(HandBone), Rest.Position(Sided(TEXT("index_01"), bLeft)) - Rest.Position(Sided(TEXT("pinky_01"), bLeft))).ToQuat();
			auto Facing = [&](const FHeld& Held)
			{
				return Held.Fingers.IsZero() ? InLine : FRotationMatrix::MakeFromXY(Held.Fingers, Held.Thumb).ToQuat() * Open.Inverse() * Rest.Transform(HandBone).GetRotation();
			};
			Pose.Orient(HandBone, FQuat::Slerp(Facing(From), Facing(To), Share));
			CloseHand(Pose, bLeft, FMath::Lerp(Before.Grip, After.Grip, Share));
		}

		/** The shoulder goes after a hand that is far off, and the arm is never pulled quite straight: then the hand is on its way still. */
		static void ReachArm(FPose& Pose, bool bLeft, const FVector& Wrist, const FVector& Elbow, FShortfall& Short)
		{
			constexpr double EasyReach = 46.0;
			constexpr double LongestReach = 9.0;
			constexpr double ShoulderShare = 0.55;
			constexpr double Bent = 0.93;
			const FName Upper = Sided(TEXT("upperarm"), bLeft);
			const FName Clavicle = Sided(TEXT("clavicle"), bLeft);
			const FVector ToWrist = Wrist - Pose.Position(Upper);
			const FVector Collar = Pose.Position(Upper) - Pose.Position(Clavicle);
			const double After = FMath::Clamp(ToWrist.Size() - EasyReach, 0.0, LongestReach) * ShoulderShare;
			Pose.Turn(Clavicle, FQuat::FindBetween(Collar, Collar + ToWrist.GetSafeNormal() * After));

			const FVector Shoulder = Pose.Position(Upper);
			const double Length = FVector::Distance(Shoulder, Pose.Position(Sided(TEXT("lowerarm"), bLeft))) + FVector::Distance(Pose.Position(Sided(TEXT("lowerarm"), bLeft)), Pose.Position(Sided(TEXT("hand"), bLeft)));
			const double Far = FVector::Distance(Shoulder, Wrist);
			const double Room = Length * (1.0 - Bent);
			const double Over = Far - Length * Bent;
			const double Reached = Over > 0.0 ? Length * Bent + Room * (1.0 - FMath::Exp(-Over / Room)) : Far;
			PlaceArm(Pose, bLeft, Shoulder + (Wrist - Shoulder) * (Reached / Far), Elbow, Short);
		}

		FHeld Find(const FPose& Pose, const FHandKey& Key, bool bLeft, float Faces) const
		{
			auto Own = [bLeft](double Out, double Ahead, double Up) { return Side(FVector(Out, Ahead, Up), bLeft); };
			switch (Key.Spot)
			{
			case ESpot::Swing:
			{
				const FQuat Ahead = Twist(Faces);
				return { Pose.Position(Sided(TEXT("upperarm"), bLeft)) + Ahead.RotateVector(Side(FVector(3.0, 7.0, -31.0) + Key.Off, bLeft)), Ahead.RotateVector(Own(16.0, -44.0, -26.0)) };
			}
			case ESpot::Frame:
				return { Side(FVector(24.5, -5.5, 49.5) + Key.Off, bLeft), Own(13.0, -38.0, -20.0), Own(0.18, 0.80, -0.57), Own(-0.95, 0.10, -0.10) };
			case ESpot::Clasp:
				return { (Pose.Position(TEXT("calf_l")) + Pose.Position(TEXT("calf_r"))) * 0.5 + Side(FVector(6.5, 3.0, 5.0) + Key.Off, bLeft), Own(26.0, -8.0, -34.0), Own(-0.62, 0.74, -0.25), Own(-0.30, 0.10, 0.95) };
			case ESpot::Thigh:
			case ESpot::Knee:
				return FindOnLeg(Pose, Key, bLeft);
			default:
				return FindOnChest(Pose, Key, bLeft);
			}
		}

		/** The palm on top of the thigh, the fingers along it and a little over its inside. */
		static FHeld FindOnLeg(const FPose& Pose, const FHandKey& Key, bool bLeft)
		{
			const FVector Hip = Pose.Position(Sided(TEXT("thigh"), bLeft));
			const FVector Along = (Pose.Position(Sided(TEXT("calf"), bLeft)) - Hip).GetSafeNormal();
			const FVector Level = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
			const FVector Out = Level * FMath::Sign(Level | Side(FVector(1.f, 0.f, 0.f), bLeft));
			const FVector Over = (FVector::UpVector - Along * Along.Z).GetSafeNormal();
			const bool bKnee = Key.Spot == ESpot::Knee;
			const FVector From = bKnee ? FVector(1.0, 34.0, 12.0) : FVector(1.5, 24.0, 12.4);
			const FVector Off = From + Key.Off;
			FHeld Held;
			Held.Wrist = Hip + Out * Off.X + Along * Off.Y + Over * Off.Z;
			Held.Elbow = Side(bKnee ? FVector(16.0, -30.0, -36.0) : FVector(15.0, -34.0, -34.0), bLeft);
			Held.Fingers = bKnee ? Along * 0.90 - Out * 0.30 - Over * 0.42 : Along * 0.93 - Out * 0.32 - Over * 0.20;
			Held.Thumb = -Out * 0.95 - Along * 0.30;
			return Held;
		}

		/** Places on the chest of the body at rest, gone along with it. */
		FHeld FindOnChest(const FPose& Pose, const FHandKey& Key, bool bLeft) const
		{
			const FTransform& Chest = Pose.Transform(TEXT("spine_05"));
			const FTransform& ChestAtRest = Rest.Transform(TEXT("spine_05"));
			const FQuat Turn = Chest.GetRotation() * ChestAtRest.GetRotation().Inverse();
			auto Way = [&](double Out, double Ahead, double Up) { return Turn.RotateVector(Side(FVector(Out, Ahead, Up), bLeft)); };
			auto Place = [&](const FVector& There) { return Chest.GetLocation() + Turn.RotateVector(Side(There + Key.Off, bLeft) - ChestAtRest.GetLocation()); };
			return Key.Spot == ESpot::Strap
				? FHeld{ Place(FVector(17.5, 16.0, 118.0)), Way(5.0, -22.0, -40.0), Way(-0.88, 0.02, 0.46), Way(0.44, 0.10, 0.88) }
				: FHeld{ Place(FVector(3.0, 29.0, 124.0)), Way(34.0, 6.0, -26.0), Way(-0.95, 0.20, 0.12), Way(0.10, -0.75, -0.62) };
		}

		const FReferenceSkeleton& Bones;
		const FPose& LooseHands;
		const FPose Rest;
		const bool bLeftWall;
		/** -1 where all is the other way round. */
		const double Mirror;
	};

	/**
	 * The clips' bones as long as the player's own body has them. The game shows the turns of a clip on those: only posed
	 * on them do hands and feet come to be where they are put.
	 */
	FReferenceSkeleton GetOwnBones(const USkeleton& Skeleton)
	{
		FReferenceSkeleton Bones = Skeleton.GetReferenceSkeleton();
		const USkeletalMesh* const Body = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Rigger/SKM_Rigger.SKM_Rigger"));
		if (!Body)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Board|no SKM_Rigger yet: its hands and feet will be a little off the seat and the floor."));
			return Bones;
		}
		const FReferenceSkeleton& Own = Body->GetRefSkeleton();
		{
			FReferenceSkeletonModifier Modifier(Bones, &Skeleton);
			for (int32 Index = 0; Index < Bones.GetRawBoneNum(); ++Index)
			{
				const int32 OwnIndex = Own.FindBoneIndex(Bones.GetBoneName(Index));
				if (OwnIndex != INDEX_NONE)
				{
					Modifier.UpdateRefPoseTransform(Index, Own.GetRefBonePose()[OwnIndex]);
				}
			}
		}
		return Bones;
	}

	/** The poses of a stretch of the keys, from From on, each about the body's own place then. */
	TArray<FKeyPose> PoseKeys(const FSitter& Sitter, const FWay& Way, float From, float Seconds, TFunctionRef<FTransform(float)> GetPlace, const FString& Name)
	{
		TArray<FKeyPose> Keys;
		FShortfall Short;
		for (int32 Frame = 0; Frame <= FMath::RoundToInt32(Seconds * FramesPerSecond); ++Frame)
		{
			const float Time = static_cast<float>(Frame) / FramesPerSecond;
			FPose Posed = Sitter.GetPose(Way, From + Time, Short);
			const FTransform Hips = Posed.Transform(TEXT("pelvis")).GetRelativeTransform(GetPlace(From + Time));
			Posed.Shift(TEXT("pelvis"), Hips.GetLocation() - Posed.Position(TEXT("pelvis")));
			Posed.Orient(TEXT("pelvis"), Hips.GetRotation());
			Keys.Add({ Time, Posed.GetLocal() });
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Board|%s|%.1f s|%s"), *Name, Keys.Last().Time, *Short.ToString());
		return Keys;
	}

	bool BuildWay(USkeleton* Skeleton, const FSitter& Sitter, const FWay& Way, int32 Seat, const FString& Name)
	{
		constexpr float BlendOut = 0.25f;
		const TArray<FKeyPose> Keys = PoseKeys(Sitter, Way, Begins, Loop - Begins + Way.LoopSeconds, [Seat](float Time) { return GetOwnPlace(Seat, Time); }, Name);
		UAnimSequence* const Clip = WriteClip(Name + TEXT("_Clip"), Skeleton, Keys);
		return MakeSectionedMontage(Name, Clip, Skeleton, { { TEXT("Start"), 0.f, TEXT("Loop") }, { TEXT("Loop"), IronveilSitting::LoopFrom, TEXT("Loop") } }, UIronveilAnimInstance::WholeBodySlot, IronveilSitting::BlendSeconds, BlendOut) != nullptr;
	}

	/** One cycle of the walk, the left foot coming down as it begins. It is the same along both walls, there with the other foot. */
	bool BuildWalk(USkeleton* Skeleton, const FSitter& LeftSitter)
	{
		const FString Name = IronveilSitting::WalkMontage.ToString();
		TArray<FKeyPose> Keys = PoseKeys(LeftSitter, ComeDown(0.0, 0.0), LastStride - Cycle, Cycle, [](float Time) { return GetWalkedPlace(GetSeatOf(true), Time); }, Name);
		Keys.Last().Local = Keys[0].Local;
		UAnimSequence* const Clip = WriteClip(Name + TEXT("_Clip"), Skeleton, Keys);
		return MakeSectionedMontage(Name, Clip, Skeleton, { { TEXT("Loop"), 0.f, TEXT("Loop") } }, UIronveilAnimInstance::WholeBodySlot, IronveilSitting::WalkBlendSeconds, IronveilSitting::BlendSeconds) != nullptr;
	}

	/** The clips keep to the clock's way to the seat whatever it is, but their steps are made for a body that comes along the hold at a walk. */
	void CheckWay()
	{
		constexpr float Moment = 0.02f;
		const int32 Seat = GetSeatOf(true);
		const double Speed = (GetOwnPlace(Seat, Begins).GetLocation().X - GetOwnPlace(Seat, Begins - Moment).GetLocation().X) / Moment;
		const double Before = -GetOwnPlace(Seat, LastStride).GetLocation().X;
		constexpr double Walked = IronveilSitting::WalkStride / IronveilSitting::WalkSeconds;
		if (FMath::Abs(Speed - Walked) > 5.0 || FMath::Abs(Before - IronveilSitting::LastStrideFrom) > 1.0)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Board|the clock brings a body to its last stride at %.0f cm/s, %.1f cm before its seat; the steps are made for %.0f and %.1f."), Speed, Before, Walked, IronveilSitting::LastStrideFrom);
		}
	}
}

bool IronveilBoardAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilBoardAnimationsDetail;

	const UAnimSequence* const FreeHanded = LoadClip(MannequinAnims / TEXT("Unarmed/MM_Idle"));
	if (!Skeleton || !FreeHanded)
	{
		return false;
	}
	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	// Loose fingers, from the free-handed stance: their turns, on the body's own bones.
	FPose Standing(Skeleton->GetReferenceSkeleton());
	Standing.TakeFrom(*FreeHanded, 0.0);
	FPose LooseHands(Bones);
	TArray<FTransform> Local = LooseHands.GetLocal();
	for (int32 Index = 0; Index < Local.Num(); ++Index)
	{
		Local[Index].SetRotation(Standing.GetLocal()[Index].GetRotation());
	}
	LooseHands.TakeFrom(Local);

	const FWay Ways[] = { AtTheStraps(), HandsOnThighs(), BentForward(), HoldingOn() };
	static_assert(UE_ARRAY_COUNT(Ways) == IronveilSitting::Ways);
	CheckWay();
	bool bOk = BuildWalk(Skeleton, FSitter(Bones, LooseHands, /*bLeftWall*/ true));
	for (const bool bLeftWall : { true, false })
	{
		const FSitter Sitter(Bones, LooseHands, bLeftWall);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Ways); ++Index)
		{
			bOk &= BuildWay(Skeleton, Sitter, Ways[Index], GetSeatOf(bLeftWall), IronveilSitting::GetMontage(bLeftWall, Index).ToString());
		}
	}
	return bOk;
}
