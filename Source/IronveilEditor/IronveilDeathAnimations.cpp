#include "IronveilDeathAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"

namespace IronveilDeathAnimationsDetail
{
	using namespace IronveilPoseCraft;

	/** Fine enough for the moment something hits the ground. */
	constexpr int32 FallFramesPerSecond = 60;
	/** The fall comes out of whatever the body was doing. */
	constexpr float FallBlendIn = 0.12f;
	/** Where the legs of a standing body point. */
	constexpr float FeetOut = 8.f;

	/** A part of the trunk, by what carries it: bent forward, turned to the right and its left side up (degrees). */
	struct FBow
	{
		float Forward = 0.f;
		float Right = 0.f;
		float LeftUp = 0.f;

		FQuat ToQuat(float Share = 1.f) const { return Twist(Right * Share) * Roll(LeftUp * Share) * Lift(-Forward * Share); }
	};

	/**
	 * A leg in component space, sideways to its own side: on the ball of its foot, the heel over it, the knee toward Joint
	 * from the hip; or let go, the knee and the ankle as near to where they are to be as the bones are long.
	 */
	struct FLeg
	{
		bool bStands = false;
		FVector Joint = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		float Heel = 0.f;
		FVector Toes = FVector::ZeroVector;
		/** Which way the top of the foot looks, if not as the shin leaves it. */
		FVector Instep = FVector::ZeroVector;
	};
	FLeg Stands(const FVector& Ball, float Heel, const FVector& Knee = FVector(10.f, 120.f, 10.f)) { return { true, Knee, Ball, Heel }; }
	FLeg Lies(const FVector& Knee, const FVector& Ankle, const FVector& Toes, const FVector& Instep = FVector::ZeroVector) { return { false, Knee, Ankle, 0.f, Toes, Instep }; }

	/** An arm the same way: hanging, its elbow and wrist from the shoulder; or on the ground, with where the fingers and the palm look. */
	struct FArm
	{
		bool bRests = false;
		FVector Elbow = FVector::ZeroVector;
		FVector Wrist = FVector::ZeroVector;
		FVector Fingers = FVector::ZeroVector;
		FVector Palm = FVector::ZeroVector;
	};
	FArm Hangs(const FVector& Elbow, const FVector& Wrist) { return { false, Elbow, Wrist }; }
	FArm Rests(const FVector& Elbow, const FVector& Wrist, const FVector& Fingers, const FVector& Palm) { return { true, Elbow, Wrist, Fingers, Palm }; }

	struct FFalling
	{
		float Time = 0.f;
		FVector Hips = FVector::ZeroVector;
		FBow Trunk;
		/** Over the hips, along the back. */
		FBow Back;
		FBow Head;
		FLeg LeftLeg;
		FLeg RightLeg;
		FArm LeftArm;
		FArm RightArm;
	};

	/** The chest is down; then the head and the hands come down, give a little, and lie. Times are from the first of them. */
	TArray<FFalling> FaceDown()
	{
		return {
			{ 0.f, FVector(0.f, 68.f, 14.2f), { 88.5f, -6.f, -2.f }, { 0.f, 3.f, 0.f }, { -8.f, -48.f, 0.f },
				Lies(FVector(45.f, 42.f, 9.5f), FVector(30.f, 6.f, 6.f), FVector(0.9f, -0.3f, 0.1f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(24.f, -13.f, 6.f), FVector(0.9f, -0.4f, 0.1f)),
				Rests(FVector(46.f, 104.f, 6.f), FVector(42.f, 130.f, 7.f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(38.f, 95.f, 11.f), FVector(46.f, 70.f, 12.f), FVector(0.2f, -1.f, 0.1f), FVector(0.6f, 0.f, 0.8f)) },
			{ 0.08f, FVector(0.f, 68.2f, 14.8f), { 88.5f, -6.f, -2.f }, { 0.f, 3.f, 0.f }, { 22.f, -56.f, 14.f },
				Lies(FVector(45.f, 42.f, 9.5f), FVector(30.f, 6.f, 6.f), FVector(0.9f, -0.3f, 0.1f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(24.f, -13.f, 6.f), FVector(0.9f, -0.4f, 0.1f)),
				Rests(FVector(46.f, 104.f, 6.f), FVector(43.f, 129.f, 7.6f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(38.f, 95.f, 8.f), FVector(46.f, 70.f, 6.f), FVector(0.2f, -1.f, -0.1f), FVector(0.4f, 0.f, 1.f)) },
			{ 0.16f, FVector(0.f, 68.3f, 14.7f), { 88.5f, -6.f, -2.f }, { 0.f, 3.f, 0.f }, { 18.f, -60.f, 14.f },
				Lies(FVector(45.f, 42.f, 9.5f), FVector(30.f, 6.f, 6.f), FVector(0.9f, -0.3f, 0.1f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(24.f, -13.f, 6.f), FVector(0.9f, -0.4f, 0.1f)),
				Rests(FVector(46.f, 104.f, 6.f), FVector(43.f, 129.f, 7.6f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(38.f, 95.f, 8.f), FVector(46.f, 70.f, 6.f), FVector(0.2f, -1.f, -0.1f), FVector(0.4f, 0.f, 1.f)) },
			{ 0.42f, FVector(0.f, 68.3f, 14.2f), { 88.5f, -6.f, -2.f }, { 0.f, 3.f, 0.f }, { 22.f, -62.f, 18.f },
				Lies(FVector(45.f, 42.f, 9.5f), FVector(30.f, 6.f, 6.f), FVector(0.9f, -0.3f, 0.1f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(24.f, -13.f, 6.f), FVector(0.9f, -0.4f, 0.1f)),
				Rests(FVector(46.f, 104.f, 6.f), FVector(43.f, 129.f, 6.8f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(38.f, 95.f, 8.f), FVector(46.f, 70.f, 6.2f), FVector(0.2f, -1.f, 0.f), FVector(0.4f, 0.f, 1.f)) },
		};
	}

	/** The knees give way under him, he comes down on them and goes over. */
	TArray<FFalling> Forward()
	{
		return {
			{ 0.f, FVector(0.f, -1.f, 91.f), { 8.f, -8.f, 0.f }, { 6.f, 4.f, 0.f }, { 4.f, 0.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 4.f),
				Stands(FVector(15.f, -12.f, 0.f), 16.f, FVector(20.f, 120.f, 10.f)),
				Hangs(FVector(14.f, 8.f, -30.f), FVector(4.f, 32.f, -28.f)),
				Hangs(FVector(14.f, -10.f, -28.f), FVector(6.f, 12.f, -34.f)) },
			{ 0.07f, FVector(-1.f, 1.f, 86.f), { 4.f, -10.f, 2.f }, { -4.f, 8.f, 2.f }, { 26.f, 4.f, 4.f },
				Stands(FVector(14.f, 8.f, 0.f), 14.f),
				Stands(FVector(15.f, -12.f, 0.f), 30.f, FVector(20.f, 120.f, 10.f)),
				Hangs(FVector(16.f, 8.f, -28.f), FVector(12.f, 30.f, -34.f)),
				Hangs(FVector(16.f, -10.f, -28.f), FVector(14.f, 12.f, -40.f)) },
			{ 0.25f, FVector(-2.f, 9.f, 72.f), { 10.f, -10.f, 3.f }, { 16.f, 8.f, 3.f }, { 34.f, 6.f, 6.f },
				Stands(FVector(14.f, 8.f, 0.f), 44.f),
				Stands(FVector(15.f, -12.f, 0.f), 58.f, FVector(18.f, 120.f, 10.f)),
				Hangs(FVector(18.f, 2.f, -28.f), FVector(18.f, 16.f, -52.f)),
				Hangs(FVector(18.f, -6.f, -28.f), FVector(18.f, 8.f, -54.f)) },
			{ 0.4f, FVector(-2.f, 22.f, 52.f), { 18.f, -10.f, 2.f }, { 24.f, 8.f, 4.f }, { 30.f, 8.f, 8.f },
				Stands(FVector(14.f, 8.f, 0.f), 68.f, FVector(20.f, 120.f, -20.f)),
				Stands(FVector(15.f, -12.f, 0.f), 76.f, FVector(16.f, 120.f, -40.f)),
				Hangs(FVector(20.f, -4.f, -28.f), FVector(20.f, 4.f, -54.f)),
				Hangs(FVector(20.f, -10.f, -27.f), FVector(20.f, -4.f, -54.f)) },
			{ 0.56f, FVector(-1.f, 40.f, 48.f), { 44.f, -10.f, 0.f }, { 26.f, 6.f, 2.f }, { 22.f, -8.f, 6.f },
				Lies(FVector(25.f, 46.f, 10.f), FVector(13.f, 4.f, 20.5f), FVector(0.1f, 0.2f, -1.f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(14.5f, -12.f, 21.f), FVector(0.05f, 0.1f, -1.f)),
				Hangs(FVector(14.f, 2.f, -26.f), FVector(18.f, 16.f, -52.f)),
				Hangs(FVector(16.f, -14.f, -24.f), FVector(22.f, -24.f, -48.f)) },
			{ 0.71f, FVector(0.f, 61.f, 31.f), { 70.f, -8.f, -2.f }, { 18.f, 4.f, 0.f }, { 6.f, -30.f, 4.f },
				Lies(FVector(38.f, 43.f, 9.5f), FVector(18.f, 5.f, 17.f), FVector(0.35f, -0.1f, -0.8f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(17.5f, -12.5f, 17.f), FVector(0.4f, -0.25f, -0.8f)),
				Rests(FVector(38.f, 98.f, 16.f), FVector(38.f, 114.f, 8.f), FVector(0.1f, 0.95f, 0.12f), FVector(0.f, 0.1f, -1.f)),
				Hangs(FVector(18.f, -20.f, -14.f), FVector(24.f, -42.f, -26.f)) },
			{ 0.79f, FVector(0.f, 66.f, 20.f), { 82.f, -7.f, -2.f }, { 11.f, 3.f, 0.f }, { -4.f, -42.f, 2.f },
				Lies(FVector(40.f, 44.f, 9.5f), FVector(27.f, 7.f, 9.f), FVector(0.7f, -0.2f, -0.3f)),
				Lies(FVector(28.f, 26.f, 9.5f), FVector(22.f, -12.f, 9.f), FVector(0.75f, -0.35f, -0.3f)),
				Rests(FVector(42.f, 104.f, 9.f), FVector(41.f, 124.f, 7.f), FVector(0.1f, 1.f, 0.05f), FVector(0.f, 0.f, -1.f)),
				Hangs(FVector(20.f, -20.f, -9.f), FVector(30.f, -44.f, -12.f)) },
		};
	}

	/** Out of a run: the left foot stands, he goes on over it and down on the right knee. */
	TArray<FFalling> Running()
	{
		return {
			{ 0.f, FVector(0.f, 2.f, 88.f), { 14.f, 6.f, 1.f }, { 10.f, -6.f, 0.f }, { -4.f, 0.f, 0.f },
				Stands(FVector(8.f, 30.f, 0.f), 0.f),
				Lies(FVector(9.f, -6.f, 48.f), FVector(9.f, -42.f, 38.f), FVector(0.1f, -0.3f, -1.f)),
				Hangs(FVector(16.f, -20.f, -16.f), FVector(22.f, 2.f, -28.f)),
				Hangs(FVector(14.f, 12.f, -24.f), FVector(4.f, 36.f, -14.f)) },
			{ 0.1f, FVector(0.f, 38.f, 83.f), { 24.f, 8.f, 2.f }, { 6.f, -8.f, 0.f }, { 20.f, 0.f, -3.f },
				Stands(FVector(8.f, 30.f, 0.f), 20.f),
				Lies(FVector(10.f, 38.f, 42.f), FVector(11.f, 0.f, 36.f), FVector(0.1f, -0.2f, -1.f)),
				Hangs(FVector(18.f, -10.f, -24.f), FVector(20.f, 10.f, -42.f)),
				Hangs(FVector(16.f, 4.f, -28.f), FVector(10.f, 28.f, -32.f)) },
			{ 0.22f, FVector(0.f, 76.f, 66.f), { 38.f, 10.f, 3.f }, { 16.f, -8.f, 0.f }, { 28.f, 2.f, -4.f },
				Stands(FVector(9.f, 30.f, 0.f), 70.f, FVector(12.f, 100.f, -60.f)),
				Lies(FVector(13.f, 97.f, 32.f), FVector(12.f, 60.f, 20.f), FVector(0.1f, 0.2f, -1.f)),
				Hangs(FVector(20.f, -12.f, -24.f), FVector(24.f, -6.f, -50.f)),
				Hangs(FVector(18.f, 10.f, -24.f), FVector(16.f, 30.f, -42.f)) },
			{ 0.34f, FVector(0.f, 107.f, 48.f), { 54.f, 10.f, 2.f }, { 20.f, -6.f, 0.f }, { 20.f, 10.f, -5.f },
				Lies(FVector(13.f, 79.f, 19.f), FVector(12.f, 43.f, 29.f), FVector(0.1f, -0.3f, -1.f)),
				Lies(FVector(20.f, 118.f, 9.5f), FVector(14.f, 80.f, 17.f), FVector(0.1f, 0.1f, -1.f)),
				Hangs(FVector(22.f, -18.f, -18.f), FVector(28.f, -36.f, -34.f)),
				Hangs(FVector(18.f, 20.f, -14.f), FVector(18.f, 44.f, -28.f)) },
			{ 0.46f, FVector(0.f, 130.f, 31.f), { 72.f, 8.f, 2.f }, { 13.f, -4.f, 0.f }, { 4.f, 28.f, -3.f },
				Lies(FVector(21.f, 95.f, 10.f), FVector(16.f, 58.f, 20.f), FVector(0.3f, -0.4f, -0.8f)),
				Lies(FVector(34.f, 117.f, 9.5f), FVector(21.f, 80.f, 15.f), FVector(0.4f, -0.1f, -0.7f)),
				Hangs(FVector(20.f, -20.f, -10.f), FVector(26.f, -42.f, -18.f)),
				Rests(FVector(40.f, 166.f, 18.f), FVector(40.f, 184.f, 9.5f), FVector(0.1f, 0.95f, 0.12f), FVector(0.f, 0.1f, -1.f)) },
			{ 0.53f, FVector(0.f, 138.5f, 20.f), { 83.f, 7.f, 2.f }, { 8.f, -3.f, 0.f }, { -6.f, 40.f, -1.f },
				Lies(FVector(25.f, 98.f, 9.5f), FVector(20.f, 59.f, 12.f), FVector(0.6f, -0.4f, -0.4f)),
				Lies(FVector(41.f, 116.f, 9.5f), FVector(26.f, 80.f, 10.f), FVector(0.7f, -0.2f, -0.3f)),
				Hangs(FVector(21.f, -20.f, -6.f), FVector(32.f, -44.f, -6.f)),
				Rests(FVector(44.f, 176.f, 8.f), FVector(41.f, 197.f, 7.f), FVector(0.1f, 1.f, 0.05f), FVector(0.f, 0.f, -1.f)) },
		};
	}

	/** The knees give way and the hips are behind them: he sits down hard and goes over on his back, the feet last. */
	TArray<FFalling> Backward()
	{
		return {
			{ 0.f, FVector(0.f, -2.f, 91.f), { 4.f, -8.f, 0.f }, { 4.f, 4.f, 0.f }, { 4.f, 0.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 4.f),
				Stands(FVector(15.f, -12.f, 0.f), 16.f, FVector(20.f, 120.f, 10.f)),
				Hangs(FVector(14.f, 8.f, -30.f), FVector(4.f, 32.f, -28.f)),
				Hangs(FVector(14.f, -10.f, -28.f), FVector(6.f, 12.f, -34.f)) },
			{ 0.07f, FVector(1.f, -5.f, 87.f), { -4.f, -11.f, -2.f }, { -6.f, 10.f, -2.f }, { 24.f, 2.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 2.f),
				Stands(FVector(15.f, -12.f, 0.f), 8.f, FVector(20.f, 120.f, 10.f)),
				Hangs(FVector(16.f, 14.f, -24.f), FVector(10.f, 40.f, -22.f)),
				Hangs(FVector(18.f, -4.f, -28.f), FVector(12.f, 20.f, -30.f)) },
			{ 0.22f, FVector(1.f, -17.f, 71.f), { -12.f, -12.f, -4.f }, { 10.f, 10.f, -2.f }, { 28.f, 4.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 0.f, FVector(16.f, 120.f, 10.f)),
				Stands(FVector(15.f, -12.f, 0.f), 12.f, FVector(20.f, 120.f, 10.f)),
				Hangs(FVector(18.f, 20.f, -14.f), FVector(18.f, 46.f, -4.f)),
				Hangs(FVector(22.f, 14.f, -18.f), FVector(22.f, 38.f, -16.f)) },
			{ 0.36f, FVector(1.f, -34.f, 42.f), { -22.f, -12.f, -4.f }, { 24.f, 8.f, -2.f }, { 28.f, 6.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 0.f, FVector(20.f, 100.f, 40.f)),
				Stands(FVector(15.f, -12.f, 0.f), 16.f, FVector(24.f, 100.f, 30.f)),
				Hangs(FVector(22.f, 20.f, -4.f), FVector(24.f, 44.f, 10.f)),
				Hangs(FVector(24.f, 18.f, -8.f), FVector(28.f, 44.f, -2.f)) },
			{ 0.47f, FVector(1.f, -47.f, 18.5f), { -38.f, -11.f, -3.f }, { 30.f, 6.f, -1.f }, { 30.f, 6.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 0.f, FVector(24.f, 60.f, 80.f)),
				Stands(FVector(15.f, -10.f, 0.f), 6.f, FVector(26.f, 60.f, 70.f)),
				Hangs(FVector(24.f, 17.f, 4.f), FVector(34.f, 36.f, 20.f)),
				Hangs(FVector(25.f, 15.f, 4.f), FVector(32.f, 36.f, 18.f)) },
			{ 0.62f, FVector(0.f, -50.f, 16.5f), { -62.f, -9.f, -2.f }, { 16.f, 4.f, 0.f }, { 30.f, 2.f, 0.f },
				Stands(FVector(14.f, 8.f, 0.f), 0.f, FVector(40.f, 50.f, 80.f)),
				Stands(FVector(15.f, 0.f, 0.f), -8.f, FVector(16.f, 60.f, 70.f)),
				Hangs(FVector(25.f, 2.f, 10.f), FVector(44.f, 10.f, 16.f)),
				Hangs(FVector(25.f, -8.f, 8.f), FVector(42.f, -8.f, 22.f)) },
			{ 0.73f, FVector(0.f, -52.f, 15.5f), { -85.f, -8.f, -1.f }, { 0.f, 3.f, 0.f }, { 22.f, 2.f, 0.f },
				Lies(FVector(38.f, -24.f, 30.f), FVector(17.f, -3.f, 11.f), FVector(0.35f, 0.93f, 0.1f), FVector(0.35f, -0.2f, 0.9f)),
				Lies(FVector(18.f, -12.f, 20.f), FVector(15.f, 22.f, 9.f), FVector(0.3f, 0.5f, 0.8f), FVector(0.1f, -0.85f, 0.5f)),
				Rests(FVector(41.f, -86.f, 16.f), FVector(63.f, -72.f, 14.f), FVector(0.6f, 0.7f, 0.1f), FVector(-0.3f, -0.2f, 1.f)),
				Rests(FVector(45.f, -105.f, 19.f), FVector(52.f, -128.f, 30.f), FVector(-0.1f, -1.f, 0.2f), FVector(0.f, 0.2f, 1.f)) },
			{ 0.8f, FVector(0.f, -52.f, 15.7f), { -88.f, -8.f, 0.f }, { 0.f, 3.f, 0.f }, { -22.f, 6.f, 2.f },
				Lies(FVector(44.f, -29.f, 24.f), FVector(18.f, -3.f, 9.f), FVector(0.42f, 0.9f, 0.05f), FVector(0.6f, -0.3f, 0.7f)),
				Lies(FVector(18.f, -8.f, 13.f), FVector(17.f, 30.f, 8.f), FVector(0.45f, 0.3f, 0.8f), FVector(0.1f, -0.9f, 0.35f)),
				Rests(FVector(41.f, -88.f, 8.f), FVector(64.f, -73.f, 3.5f), FVector(0.6f, 0.7f, 0.f), FVector(-0.2f, -0.1f, 1.f)),
				Rests(FVector(47.f, -111.f, 11.f), FVector(49.f, -137.f, 17.f), FVector(-0.1f, -1.f, 0.1f), FVector(0.f, 0.1f, 1.f)) },
			{ 0.88f, FVector(0.f, -52.f, 15.7f), { -88.f, -8.f, 0.f }, { 0.f, 3.f, 0.f }, { -15.f, 9.f, 3.f },
				Lies(FVector(48.f, -33.f, 17.f), FVector(20.f, -3.f, 7.5f), FVector(0.5f, 0.86f, 0.02f), FVector(0.8f, -0.45f, 0.45f)),
				Lies(FVector(18.f, -6.f, 10.f), FVector(18.f, 33.f, 8.f), FVector(0.55f, 0.2f, 0.75f), FVector(0.2f, -0.9f, 0.3f)),
				Rests(FVector(41.f, -88.f, 8.f), FVector(64.f, -73.f, 5.f), FVector(0.6f, 0.7f, 0.05f), FVector(-0.2f, -0.1f, 1.f)),
				Rests(FVector(47.f, -111.f, 8.f), FVector(46.f, -138.f, 3.5f), FVector(-0.1f, -1.f, 0.f), FVector(0.f, 0.f, 1.f)) },
			{ 1.f, FVector(0.f, -52.f, 15.5f), { -88.f, -8.f, 0.f }, { 0.f, 3.f, 0.f }, { -21.f, 14.f, 5.f },
				Lies(FVector(50.f, -36.f, 12.f), FVector(21.f, -4.f, 6.5f), FVector(0.5f, 0.86f, 0.f), FVector(0.85f, -0.5f, 0.25f)),
				Lies(FVector(18.f, -6.f, 10.f), FVector(18.5f, 33.f, 8.f), FVector(0.78f, 0.12f, 0.6f), FVector(0.3f, -0.9f, 0.25f)),
				Rests(FVector(41.f, -88.f, 8.f), FVector(64.f, -73.f, 3.5f), FVector(0.6f, 0.7f, 0.f), FVector(-0.2f, -0.1f, 1.f)),
				Rests(FVector(47.f, -111.f, 8.f), FVector(46.f, -138.f, 3.5f), FVector(-0.1f, -1.f, 0.f), FVector(0.f, 0.f, 1.f)) },
			{ 1.25f, FVector(0.f, -52.f, 15.2f), { -88.f, -8.f, 0.f }, { 0.f, 3.f, 0.f }, { -25.f, 20.f, 7.f },
				Lies(FVector(50.f, -36.f, 12.f), FVector(21.f, -4.f, 6.5f), FVector(0.5f, 0.86f, 0.f), FVector(0.85f, -0.5f, 0.25f)),
				Lies(FVector(18.f, -6.f, 10.f), FVector(18.5f, 33.f, 8.f), FVector(0.78f, 0.12f, 0.6f), FVector(0.3f, -0.9f, 0.25f)),
				Rests(FVector(41.f, -88.f, 8.f), FVector(64.f, -73.f, 3.5f), FVector(0.6f, 0.7f, 0.f), FVector(-0.2f, -0.1f, 1.f)),
				Rests(FVector(47.f, -111.f, 8.f), FVector(46.f, -138.f, 3.5f), FVector(-0.1f, -1.f, 0.f), FVector(0.f, 0.f, 1.f)) },
		};
	}

	/** Up on the elbows, and no longer. */
	TArray<FFalling> Lying()
	{
		return {
			{ 0.f, FVector(3.f, 8.f, 14.6f), { 88.f, 0.f, 0.f }, { -30.f, 8.f, 0.f }, { -44.f, -4.f, 0.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(24.f, 62.f, 7.f), FVector(8.f, 84.f, 20.f), FVector(0.f, 1.f, 0.2f), FVector(-1.f, 0.f, -0.3f)),
				Rests(FVector(36.f, 54.f, 7.f), FVector(14.f, 68.f, 20.f), FVector(-0.2f, 1.f, 0.2f), FVector(-1.f, 0.f, -0.3f)) },
			{ 0.06f, FVector(3.f, 8.f, 14.6f), { 88.f, 0.f, 0.f }, { -30.f, 8.f, 0.f }, { -28.f, -6.f, 0.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(26.f, 62.f, 6.f), FVector(12.f, 84.f, 16.f), FVector(0.f, 1.f, 0.f), FVector(-0.8f, 0.f, -0.6f)),
				Rests(FVector(37.f, 54.f, 6.f), FVector(17.f, 69.f, 16.f), FVector(-0.1f, 1.f, 0.f), FVector(-0.8f, 0.f, -0.6f)) },
			{ 0.17f, FVector(3.f, 8.f, 14.6f), { 88.f, 0.f, 0.f }, { -16.f, 6.f, 0.f }, { -12.f, -14.f, 2.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(32.f, 62.f, 6.f), FVector(20.f, 86.f, 10.f), FVector(0.05f, 1.f, -0.1f), FVector(-0.4f, 0.f, -0.9f)),
				Rests(FVector(40.f, 56.f, 6.f), FVector(25.f, 72.f, 10.f), FVector(0.f, 1.f, -0.1f), FVector(-0.4f, 0.f, -0.9f)) },
			{ 0.26f, FVector(3.f, 8.f, 14.4f), { 88.f, 0.f, 0.f }, { -1.f, 4.f, 0.f }, { -4.f, -28.f, 6.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(40.f, 62.f, 6.f), FVector(28.f, 87.f, 7.f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(44.f, 57.f, 6.f), FVector(33.f, 75.f, 7.5f), FVector(0.05f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)) },
			{ 0.33f, FVector(3.f, 8.f, 14.4f), { 88.f, 0.f, 0.f }, { 0.f, 3.f, 0.f }, { 20.f, -42.f, 14.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(40.f, 62.f, 6.f), FVector(28.f, 87.f, 7.f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(44.f, 57.f, 6.f), FVector(33.f, 75.f, 7.5f), FVector(0.05f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)) },
			{ 0.42f, FVector(3.f, 8.f, 14.9f), { 88.f, 0.f, 0.f }, { 0.f, 3.f, 0.f }, { 15.f, -52.f, 14.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(41.f, 62.f, 6.f), FVector(29.f, 87.f, 7.f), FVector(0.12f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(45.f, 57.f, 6.f), FVector(35.f, 75.f, 7.f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)) },
			{ 0.7f, FVector(3.f, 8.f, 14.4f), { 88.f, 0.f, 0.f }, { 0.f, 3.f, 0.f }, { 23.f, -60.f, 18.f },
				Lies(FVector(17.f, -38.f, 9.5f), FVector(24.5f, -75.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Lies(FVector(18.f, -38.f, 9.5f), FVector(25.5f, -76.f, 5.5f), FVector(0.97f, -0.25f, 0.1f)),
				Rests(FVector(41.f, 62.f, 6.f), FVector(29.f, 87.f, 7.f), FVector(0.12f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)),
				Rests(FVector(45.f, 57.f, 6.f), FVector(35.f, 75.f, 7.f), FVector(0.1f, 1.f, 0.f), FVector(0.f, 0.f, -1.f)) },
		};
	}

	/** The other way round, and so far ahead. */
	FFalling Mirrored(const FFalling& Key, float Ahead)
	{
		const FVector Way(0.f, Ahead, 0.f);
		auto Turned = [](const FBow& Bow) { return FBow{ Bow.Forward, -Bow.Right, -Bow.LeftUp }; };
		auto MovedLeg = [&Way](FLeg Leg) { Leg.Joint += Leg.bStands ? FVector::ZeroVector : Way; Leg.End += Way; return Leg; };
		auto MovedArm = [&Way](FArm Arm) { Arm.Elbow += Arm.bRests ? Way : FVector::ZeroVector; Arm.Wrist += Arm.bRests ? Way : FVector::ZeroVector; return Arm; };
		return { Key.Time, FVector(-Key.Hips.X, Key.Hips.Y + Ahead, Key.Hips.Z), Turned(Key.Trunk), Turned(Key.Back), Turned(Key.Head),
			MovedLeg(Key.RightLeg), MovedLeg(Key.LeftLeg), MovedArm(Key.RightArm), MovedArm(Key.LeftArm) };
	}

	/** Falling, and from the time From on face down. */
	TArray<FFalling> EndFaceDown(TArray<FFalling> Fall, float From, bool bMirrored, float Ahead)
	{
		for (const FFalling& Key : FaceDown())
		{
			FFalling& Down = Fall.Add_GetRef(bMirrored ? Mirrored(Key, Ahead) : Key);
			Down.Time += From;
		}
		return Fall;
	}

	/** The joint toward its place and the end toward its own from there, each as far as its bone is long. */
	void LayLimb(FPose& Pose, FName Upper, FName Lower, FName End, const FVector& JointAt, const FVector& EndAt)
	{
		const FVector Root = Pose.Position(Upper);
		const FVector Bent = Pose.Position(Lower);
		const FVector Joint = Root + (JointAt - Root).GetSafeNormal() * FVector::Distance(Root, Bent);
		Pose.Reach(Upper, Lower, End, Joint + (EndAt - Joint).GetSafeNormal() * FVector::Distance(Bent, Pose.Position(End)), Joint);
	}

	/** The foot's bone, for the sole to point along Toes and the top of the foot to look toward Instep. */
	FQuat FootAlong(const FPose& Rest, bool bLeft, const FVector& Toes, const FVector& Instep)
	{
		const FVector Ahead = (Rest.Position(Sided(TEXT("ball"), bLeft)) - Rest.Position(Sided(TEXT("foot"), bLeft))) * FVector(1.f, 1.f, 0.f);
		return FRotationMatrix::MakeFromYZ(Toes, Instep).ToQuat() * FRotationMatrix::MakeFromYZ(Ahead, FVector::UpVector).ToQuat().Inverse()
			* Rest.Transform(Sided(TEXT("foot"), bLeft)).GetRotation();
	}

	void PlaceLeg(FPose& Pose, const FPose& Rest, const FLeg& Leg, bool bLeft, FShortfall& Short)
	{
		const FName Foot = Sided(TEXT("foot"), bLeft);
		if (Leg.bStands)
		{
			const FSole Sole(Rest, bLeft, FeetOut);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(Leg.End, bLeft), Leg.Heel), Side(Leg.Joint, bLeft), Short);
			Pose.Orient(Foot, Sole.Rotation(Leg.Heel));
			return;
		}
		LayLimb(Pose, Sided(TEXT("thigh"), bLeft), Sided(TEXT("calf"), bLeft), Foot, Side(Leg.Joint, bLeft), Side(Leg.End, bLeft));
		if (Leg.Instep.IsZero())
		{
			const FVector Toes = (Pose.Position(Sided(TEXT("ball"), bLeft)) - Pose.Position(Foot)).GetSafeNormal();
			Pose.Turn(Foot, FQuat::FindBetweenNormals(Toes, Side(Leg.Toes, bLeft).GetSafeNormal()));
			return;
		}
		Pose.Orient(Foot, FootAlong(Rest, bLeft, Side(Leg.Toes, bLeft), Side(Leg.Instep, bLeft)));
	}

	void PlaceFallingArm(FPose& Pose, const FPose& Rest, const FArm& Arm, bool bLeft)
	{
		const FName Shoulder = Sided(TEXT("upperarm"), bLeft);
		const FName Hand = Sided(TEXT("hand"), bLeft);
		const FVector From = Arm.bRests ? FVector::ZeroVector : Pose.Position(Shoulder);
		LayLimb(Pose, Shoulder, Sided(TEXT("lowerarm"), bLeft), Hand, From + Side(Arm.Elbow, bLeft), From + Side(Arm.Wrist, bLeft));
		if (Arm.bRests)
		{
			Pose.Orient(Hand, HandFromPalmUp(Rest, bLeft, FRotationMatrix::MakeFromYZ(Side(Arm.Fingers, bLeft), Side(Arm.Palm, bLeft)).ToQuat()));
		}
		LoosenHand(Pose, bLeft);
	}

	/** Turns Bone in what carries it, which itself is turned by Carried; Carried is then Bone's own. */
	void Bow(FPose& Pose, const TCHAR* Bone, const FQuat& Turn, FQuat& Carried)
	{
		const FQuat InBody = Carried * Turn * Carried.Inverse();
		Pose.Turn(Bone, InBody);
		Carried = InBody * Carried;
	}

	FPose FallingPose(const FReferenceSkeleton& Bones, const FFalling& Key, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.Shift(TEXT("pelvis"), Key.Hips - Pose.Position(TEXT("pelvis")));
		FQuat Carried = Key.Trunk.ToQuat();
		Pose.Turn(TEXT("pelvis"), Carried);
		for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
		{
			Bow(Pose, Bone, Key.Back.ToQuat(1.f / 3.f), Carried);
		}
		for (const TCHAR* Bone : { TEXT("neck_01"), TEXT("head") })
		{
			Bow(Pose, Bone, Key.Head.ToQuat(0.5f), Carried);
		}
		for (const bool bLeft : { true, false })
		{
			PlaceLeg(Pose, Rest, bLeft ? Key.LeftLeg : Key.RightLeg, bLeft, Short);
			PlaceFallingArm(Pose, Rest, bLeft ? Key.LeftArm : Key.RightArm, bLeft);
		}
		RestJoints(Pose);
		RestSoles(Pose, Rest);
		return Pose;
	}

	bool WriteFall(const TCHAR* Name, USkeleton* Skeleton, const TArray<FFalling>& Fall)
	{
		const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
		FShortfall Short;
		TArray<FKeyPose> Keys;
		for (const FFalling& Key : Fall)
		{
			Keys.Add({ Key.Time, FallingPose(Bones, Key, Short).GetLocal() });
		}
		TArray<FKeyPose> Frames = SampleByLimbs(Bones, Keys, FallFramesPerSecond);
		const FPose Rest(Bones);
		FPose Pose(Bones);
		for (FKeyPose& Frame : Frames)
		{
			Pose.TakeFrom(Frame.Local);
			RestJoints(Pose);
			RestSoles(Pose, Rest);
			Short.NoteGround(Pose);
			Frame.Local = Pose.GetLocal();
		}
		UAnimSequence* Clip = WriteClip(FString(Name) + TEXT("_Clip"), Skeleton, Frames, FallFramesPerSecond);
		UAnimMontage* Montage = MakeSectionedMontage(Name, Clip, Skeleton, { { TEXT("Fall"), 0.f, NAME_None } }, UIronveilAnimInstance::WholeBodySlot, FallBlendIn);
		if (!Montage)
		{
			return false;
		}
		// He stays down.
		Montage->bEnableAutoBlendOut = false;
		UE_LOG(LogIronveilContent, Display, TEXT("Death|%s|%.2f s|hips to %.0f cm ahead, head at %.0f|%s"), Name, Frames.Last().Time, Pose.Position(TEXT("pelvis")).Y, Pose.Position(TEXT("head")).Y, *Short.ToString());
		return IronveilEditorAssets::SaveAsset(Montage);
	}
}

bool IronveilDeathAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilDeathAnimationsDetail;

	// When the chest is down, and how much farther a run brings him.
	constexpr float ForwardDown = 0.85f;
	constexpr float RunningDown = 0.59f;
	constexpr float RunningAhead = 73.f;
	bool bOk = WriteFall(TEXT("AM_Death_Front"), Skeleton, EndFaceDown(Forward(), ForwardDown, false, 0.f));
	bOk &= WriteFall(TEXT("AM_Death_Run"), Skeleton, EndFaceDown(Running(), RunningDown, true, RunningAhead));
	bOk &= WriteFall(TEXT("AM_Death_Back"), Skeleton, Backward());
	bOk &= WriteFall(TEXT("AM_Death_Lying"), Skeleton, Lying());
	return bOk;
}
