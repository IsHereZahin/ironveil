#include "IronveilMapBroadleaves.h"

#include "IronveilMeshBuilder.h"
#include "Math/RandomStream.h"

namespace IronveilMapBroadleaves
{
	namespace
	{
		constexpr int32 BarkSection = 0;
		constexpr int32 LeafSection = 1;
		constexpr float GoldenTurn = 2.39996f;
		/** The voxels the crown's shade is measured in (cm). */
		constexpr float Voxel = 40.f;
		/** Wood thinner than this at its foot (cm) is a twig. */
		constexpr float ThinWood = 1.6f;
		/** The barks' average colour (linear), for the wood drawn without them. */
		const FLinearColor BarkMean(0.17f, 0.135f, 0.105f);

		FVector3f Around(float Yaw) { return FVector3f(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f); }

		FVector3f RandomUnit(FRandomStream& Random)
		{
			const float Z = Random.FRandRange(-1.f, 1.f);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			return Around(Yaw) * FMath::Sqrt(FMath::Max(1.f - Z * Z, 0.f)) + FVector3f(0.f, 0.f, Z);
		}

		void SquareTo(const FVector3f& Direction, FVector3f& A, FVector3f& B)
		{
			const FVector3f Helper = FMath::Abs(Direction.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector;
			A = FVector3f::CrossProduct(Helper, Direction).GetSafeNormal();
			B = FVector3f::CrossProduct(Direction, A);
		}

		FVector3f Bezier(const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, float T)
		{
			const float S = 1.f - T;
			return A * (S * S * S) + B * (3.f * S * S * T) + C * (3.f * S * T * T) + D * (T * T * T);
		}

		FLinearColor Shaded(const FLinearColor& Color, float Shade, float Wind)
		{
			return FLinearColor(FMath::Clamp(Color.R * Shade, 0.f, 1.f), FMath::Clamp(Color.G * Shade, 0.f, 1.f), FMath::Clamp(Color.B * Shade, 0.f, 1.f), FMath::Clamp(Wind, 0.f, 1.f));
		}

		/** One mass of leaves: an ellipsoid a limb grows into. */
		struct FMass
		{
			FVector3f Center = FVector3f::ZeroVector;
			FVector3f Half = FVector3f(150.f);
			/** Its leaves are gone: twigs alone. */
			bool bBare = false;
			/** Warmer (over 0) or greener than the crown: autumn turns a tree limb by limb. */
			float Turn = 0.f;
		};

		/** What makes a species: its trunk, how it forks and fills its crown, how its leaves hang and turn. */
		struct FHabit
		{
			int32 Seed = 1;
			/** Where the ground meets it (cm over its origin), and one step of growth along a stem. */
			float Ground = SetDown;
			float Step = 22.f;
			/** The stems leaving the ground, each leaning this far out (cm over its height), and how high they climb before the crown takes over. */
			int32 Stems = 1;
			float StemLean = 0.f;
			float StemHeight = 300.f;
			float TrunkRadius = 25.f;
			/** The stems' lines from the ground to their tips, laid out beforehand where they make the plant's shape: a bramble's arching canes. */
			TArray<TArray<FVector3f>> Canes;
			/** The trunk's lean over its height (cm) and how far it wanders from a line. */
			float Lean = 25.f;
			float Sinuous = 7.f;
			/** No limb leaves lower than this. */
			float LimbFrom = 200.f;
			/** Limbs bow this share of their length. */
			float LimbBow = 0.06f;
			/** How steeply a limb leaves its parent: 0 straight for its mass, 1 climbing along the parent first. */
			float LimbClimb = 0.45f;
			/** What leaving another limb instead of the trunk costs a limb (cm of its way). Dear where one leader carries the whole crown. */
			float OffLimb = 45.f;
			TArray<FMass> Masses;
			/** Twig ends sought in every cubic metre of leaf mass, and how near another a twig stops (cm). */
			float Fill = 1.4f;
			float Reach = 48.f;
			/** Twigs keep their heading (inertia), climb (over 0) or hang, and wander. */
			float Straight = 0.5f;
			float Rise = 0.12f;
			/** No twig heads down more steeply than this (the sine of its slope). */
			float Steepest = -1.f;
			float Wander = 0.22f;
			/** How far a twig's last pieces turn up toward the light. */
			float TipUp = 0.35f;
			/** The pipe model's power: lower, thicker limbs. */
			float Pipe = 2.3f;
			/** A twig's radius at its tip (cm). */
			float Twig = 0.45f;
			/** Where a limb runs bare this far (cm) a side branch leaves it with leaves of its own; 0 for none. */
			float ShootEvery = 0.f;
			/** Limbs turn off at their forks and jink between them (cm for a limb as thick as an arm), or run in smooth bows. */
			float Crook = 0.f;
			/** Stems swell and pinch by this share of their girth, with a collar at each fork. */
			float Knobbly = 0.f;
			/** Limbs and branches drawn more coarsely by this much, so there are triangles for more of them: a broad crown needs its branches. */
			float Coarse = 1.f;
			/** Wood ends where its last leaves are: a stem with none is not there, and none runs on bare out of the plant. */
			bool bEndInLeaves = true;

			/** The root flare: how much wider the trunk is at the ground, how high it goes; the flutes over it; roots over the ground. */
			float Flare = 0.7f;
			float FlareHeight = 95.f;
			float Flute = 0.1f;
			int32 Roots = 6;
			/** Whether they run out over the ground, or the trunk only swells toward them. */
			bool bRootsShow = true;
			int32 Burrs = 4;
			int32 Stubs = 5;

			/** A branchlet's length (cm). */
			FVector2f Leaf = FVector2f(110.f, 145.f);
			/** Branchlets at the near LOD at most; along leafy twigs one every so many cm. */
			int32 Cards = 480;
			float Spacing = 75.f;
			/** Each hangs back over its twig by this share of its length. */
			float Back = 0.38f;
			/** Drawn toward the sky (over 0) or the ground, and out of the crown. */
			float Lift = 0.15f;
			float Outward = 0.25f;
			/** The face between the sky (0) and out of the crown's side (1), and how freely it rolls. */
			FVector2f Facing = FVector2f(0.15f, 0.8f);
			float Roll = 0.6f;
			float Droop = 0.14f;
			float Cup = 0.56f;
			/**
			 * How far the lower crown's branchlets turn to whoever stands beside the tree (0 not at all): level ones are seen
			 * from under nearly edge-on, every leaf a dark dash in a row of them.
			 */
			float FaceBelow = 0.f;
			/** And how far to either side of its own the place it looks to may lie round the tree (radians). */
			float FaceRound = 0.f;
			/** The dice for FaceBelow are its own, so turning a species' sprays leaves the rest of its crown as it grew. */
			bool bFaceApart = false;
			/** The sheet's dense cells for the most part, its thin ones (2 and 3) this often, more of them at the crown's edge. */
			float Thin = 0.2f;
			/** No thin one higher than this (cm): under a slim tree's few top sprays they are a gap, and the top hung over it by itself (plant review 6). */
			float ThinTo = 1.e5f;
			/** The leaves' tint green in the shade, turned, and gone over: times the sheet's own colour. */
			FLinearColor Green = FLinearColor(0.4f, 0.8f, 0.9f);
			FLinearColor Gold = FLinearColor(0.95f, 0.95f, 0.95f);
			FLinearColor Rust = FLinearColor(0.9f, 0.55f, 0.6f);
			/** Where in that range the crown stands in its middle light, and how far light and chance move it. */
			float Turned = 0.5f;
			float TurnByLight = 0.55f;
			float TurnByChance = 0.12f;
			float Deepest = 0.54f;
			/** No leaf lower than this (cm over the ground): a metre over the eye that follows a player, or crowns kept coming between the two (2026-12-27). */
			float LeafFrom = 310.f;
			/** Twigs reach for no light lower than this over it, so their leaves have room to hang. */
			float LightFrom = 15.f;

			FLinearColor BarkTint = FLinearColor(0.6f, 0.56f, 0.5f);
			/** How many times its natural size the bark is drawn, where its plates are too fine to be seen from a few metres. */
			float BarkScale = 1.f;
			float Moss = 0.5f;
			/** How much darker the bark is at the foot, where a pale tree's splits and roughens (gone at 1.2 m). */
			float DarkFoot = 0.f;
			float Wind = 1.f;
			/** Triangles of bark at each LOD. */
			int32 BarkBudget[4] = { 5400, 1000, 210, 26 };
			/**
			 * How many of its branchlets a LOD draws and how much larger. A branchlet of 1.3 m is a dense oval; from 25 m on nothing
			 * is seen in it, and drawn whole, the larger the farther, it read as one giant leaf (plant reviews 5 and 6). A tree's
			 * LOD 1 has every one where it is near by, or the crown is another one where they change (plant review 7); its far ones
			 * are drawn as two smaller sprays each (AddHalves, AddPair).
			 */
			float CardShare[4] = { 1.f, 1.f, 0.62f, 0.3f };
			float CardGrow[4] = { 1.f, 1.f, 1.6f, 2.5f };
			/** Its last leaves hang singly and are lost in the sheet's small mips: far off a dense spray no larger than a few of them stands for each branchlet. */
			bool bSprigs = false;
		};

		struct FNode
		{
			FVector3f P = FVector3f::ZeroVector;
			int32 Parent = INDEX_NONE;
			/** The child that carries the stem on. */
			int32 Main = INDEX_NONE;
			int32 Kids = 0;
			int32 Mass = INDEX_NONE;
			float Radius = 0.f;
			float Wind = 0.f;
			/** Part of the trunk or a limb, not of the twigs. */
			bool bLimb = false;
		};

		/** A stem as drawn: from inside its parent to its own tip. */
		struct FStem
		{
			TArray<FVector3f> Points;
			TArray<float> Radii;
			TArray<float> Winds;
			bool bTrunk = false;
			/** Ends blunt where it broke. */
			bool bBroken = false;
			/** Runs over the ground from the trunk's foot. */
			bool bRoot = false;
			float Weight = 0.f;
		};

		struct FCard
		{
			FVector3f Base = FVector3f::ZeroVector;
			FVector3f Axis = FVector3f::UpVector;
			FVector3f Facing = FVector3f::ForwardVector;
			float Size = 100.f;
			int32 Cell = 0;
			bool bMirror = false;
			float Wind = 0.f;
			float Turn = 0.f;
			float Light = 1.f;
			int32 Mass = INDEX_NONE;
			/** Ranked so that however few are kept, they stay spread over the whole crown. */
			float Rank = 0.f;
		};

		/** A swelling on the trunk. */
		struct FBurr
		{
			float Height = 0.f;
			float Yaw = 0.f;
			float Size = 10.f;
			float Out = 4.f;
		};
	}

	struct FBroadleafPlan
	{
		FHabit Habit;
		TArray<FNode> Nodes;
		TArray<FStem> Stems;
		TArray<FCard> Cards;
		TArray<FBurr> Burrs;
		TArray<FVector2f> RootYaws;
		/** Leaf area in each voxel, over its volume (1/cm). */
		TArray<float> Leafy;
		FVector3f GridFrom = FVector3f::ZeroVector;
		int32 GridX = 0;
		int32 GridY = 0;
		int32 GridZ = 0;
		FVector3f CrownMiddle = FVector3f::ZeroVector;
		FVector3f CrownHalf = FVector3f(400.f);
		float BarkTile = 80.f;
		TArray<IronveilMapPlantTextures::FCardShape> Cells;
		/** The place on the leaves' sheet the thin wood is coloured from, and the tint that makes bark of it. */
		FVector2f WoodSpot = FVector2f::ZeroVector;
		FLinearColor WoodTint = FLinearColor::White;

		bool IsShrub() const { return Habit.TrunkRadius < 6.f; }
		void Grow();
		void GrowTrunks(FRandomStream& Random);
		void GrowLimbs(FRandomStream& Random);
		void GrowLimb(FRandomStream& Random, int32 Start, int32 Index);
		void GrowShoots(FRandomStream& Random);
		void GrowTwigs(FRandomStream& Random);
		void Thicken();
		void EaseTwigs();
		void DrawStems(FRandomStream& Random);
		void HangLeaves(FRandomStream& Random);
		void MeasureShade();
		float SkyAt(const FVector3f& P) const;
		void Rank();
		void TieLeaves();
		void EndInLeaves();
		TArray<int32> DrawnStems(int32 LOD) const;
		int32 Add(const FVector3f& P, int32 Parent, int32 Mass, bool bLimb);

		float TrunkRadiusAt(float Yaw, float Radius, float Height) const;
		int32 AddBark(FIronveilMeshBuilder* Mesh, const FStem& Stem, int32 LOD) const;
		void AddRoots(FIronveilMeshBuilder& Mesh, int32 LOD) const;
		int32 AddLeaf(FIronveilMeshBuilder& Mesh, const FCard& Card, const FVector3f& P, const FVector3f& Facing, const FVector3f& Slope, const FVector2f& UV, float Out, float Own) const;
		void AddLeaves(FIronveilMeshBuilder& Mesh, const FCard& Card, float Grow, int32 LOD) const;
		void AddHalves(FIronveilMeshBuilder& Mesh, const FCard& Card) const;
		void AddPair(FIronveilMeshBuilder& Mesh, const FCard& Card, float Grow) const;
	};

	int32 FBroadleafPlan::Add(const FVector3f& P, int32 Parent, int32 Mass, bool bLimb)
	{
		FNode Node;
		Node.P = P;
		Node.Parent = Parent;
		Node.Mass = Mass;
		Node.bLimb = bLimb;
		if (Parent != INDEX_NONE)
		{
			++Nodes[Parent].Kids;
		}
		return Nodes.Add(Node);
	}

	void FBroadleafPlan::GrowTrunks(FRandomStream& Random)
	{
		for (const TArray<FVector3f>& Cane : Habit.Canes)
		{
			int32 Last = INDEX_NONE;
			for (const FVector3f& Point : Cane)
			{
				Last = Add(Point, Last, INDEX_NONE, true);
			}
		}
		if (Habit.Canes.Num() > 0)
		{
			return;
		}
		const float First = Random.FRandRange(0.f, 2.f * PI);
		for (int32 Index = 0; Index < Habit.Stems; ++Index)
		{
			const float Yaw = First + Index * (Habit.Stems > 1 ? 2.f * PI / Habit.Stems : 0.f) + Random.FRandRange(-0.4f, 0.4f);
			const FVector3f Out = Around(Yaw);
			const FVector3f Aside = Around(Yaw + 1.5f);
			const float Height = Habit.StemHeight * (Habit.Stems > 1 ? Random.FRandRange(0.7f, 1.12f) : 1.f);
			const float Lean = Habit.Stems > 1 ? Habit.StemLean * Random.FRandRange(0.5f, 1.25f) : Habit.Lean;
			const float PhaseA = Random.FRandRange(0.f, 2.f * PI);
			const float PhaseB = Random.FRandRange(0.f, 2.f * PI);
			const FVector3f Foot = Habit.Stems > 1 ? Out * (Habit.TrunkRadius * Random.FRandRange(0.8f, 2.6f)) : FVector3f::ZeroVector;
			auto At = [&](float Z)
			{
				const float T = FMath::Max(Z, 0.f) / Height;
				const FVector3f Wander = Out * (FMath::Sin(T * 5.2f + PhaseA) - FMath::Sin(PhaseA)) + Aside * (FMath::Sin(T * 7.1f + PhaseB) - FMath::Sin(PhaseB));
				return Foot + Out * (Lean * T * (Habit.Stems > 1 ? FMath::Sqrt(T) : T)) + Wander * Habit.Sinuous + FVector3f(0.f, 0.f, Z);
			};
			int32 Last = Add(At(-30.f), INDEX_NONE, INDEX_NONE, true);
			for (float Z = -30.f + Habit.Step; Z < Height; Z += Habit.Step)
			{
				Last = Add(At(Z), Last, INDEX_NONE, true);
			}
		}
	}

	void FBroadleafPlan::GrowLimbs(FRandomStream& Random)
	{
		for (int32 Index = 0; Index < Habit.Masses.Num(); ++Index)
		{
			const FMass& Mass = Habit.Masses[Index];
			// The limb leaves the stem that has it easiest: near, below the mass, and rather low on the tree than off a limb's tip.
			int32 Start = INDEX_NONE;
			float Best = TNumericLimits<float>::Max();
			for (int32 Node = 0; Node < Nodes.Num(); ++Node)
			{
				const FVector3f& P = Nodes[Node].P;
				if (P.Z < Habit.LimbFrom || Nodes[Node].Kids > 2)
				{
					continue;
				}
				const FVector3f To = Mass.Center - P;
				const float Length = To.Size();
				const float Sagging = FMath::Max(Length * 0.3f - To.Z, 0.f);
				// Wood does not double back: the farther it must turn off its parent, the dearer.
				const FVector3f Heading = Nodes[Node].Parent != INDEX_NONE ? (P - Nodes[Nodes[Node].Parent].P).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector) : FVector3f::UpVector;
				const float Turning = Length > 1.f ? 1.f - FVector3f::DotProduct(Heading, To / Length) : 0.f;
				// Nor does a limb reach out and come back in over the trunk: the upper masses hang on wood nearer the axis.
				const float Inward = FMath::Max(FVector2f(P.X, P.Y).Size() - FVector2f(Mass.Center.X, Mass.Center.Y).Size() - 15.f, 0.f);
				const float Cost = Length * (1.f + 0.55f * Turning * Turning) + Inward * 2.2f + Sagging * 1.6f + (Nodes[Node].Kids > 1 ? 40.f : 0.f) + (Nodes[Node].Mass != INDEX_NONE ? Habit.OffLimb : 0.f);
				if (Cost < Best)
				{
					Best = Cost;
					Start = Node;
				}
			}
			if (Start == INDEX_NONE)
			{
				Start = Nodes.Num() - 1;
			}
			GrowLimb(Random, Start, Index);
		}
	}

	/** A limb from the node Start into the mass Index. */
	void FBroadleafPlan::GrowLimb(FRandomStream& Random, int32 Start, int32 Index)
	{
		const FMass& Mass = Habit.Masses[Index];
		const FVector3f From = Nodes[Start].P;
		const FVector3f To = Mass.Center - From;
		const float Length = To.Size();
		if (Length < Habit.Step)
		{
			Nodes[Start].Mass = Index;
			return;
		}
		const int32 Before = Nodes[Start].Parent;
		const FVector3f Along = Before != INDEX_NONE ? (From - Nodes[Before].P).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector) : FVector3f::UpVector;
		const FVector3f Toward = To / Length;
		const float Climb = Habit.LimbClimb * FMath::Clamp(0.4f + FVector3f::DotProduct(Along, Toward), 0.f, 1.f);
		const FVector3f Leaving = (Toward * (1.f - Climb) + Along * Climb).GetSafeNormal(UE_SMALL_NUMBER, Toward);
		const FVector3f Arriving = (Toward + FVector3f(0.f, 0.f, 0.25f)).GetSafeNormal();
		FVector3f A;
		FVector3f B;
		SquareTo(Toward, A, B);
		const float PhaseA = Random.FRandRange(0.f, 2.f * PI);
		const float PhaseB = Random.FRandRange(0.f, 2.f * PI);
		const float Bow = Habit.LimbBow * Length;
		const int32 Count = FMath::Max(FMath::RoundToInt(Length * 1.05f / Habit.Step), 2);
		int32 Last = Start;
		for (int32 Piece = 1; Piece <= Count; ++Piece)
		{
			const float T = static_cast<float>(Piece) / Count;
			const float Loose = FMath::Sin(PI * T);
			const FVector3f Curve = Bezier(From, From + Leaving * Length * 0.36f, Mass.Center - Arriving * Length * 0.3f, Mass.Center, T);
			const FVector3f Wander = A * (FMath::Sin(T * 6.5f + PhaseA) * Bow) + B * (FMath::Sin(T * 5.1f + PhaseB) * Bow);
			const FVector3f Kink = RandomUnit(Random) * (1.f + Bow * 0.12f);
			Last = Add(Curve + Wander * Loose + Kink * Loose, Last, Index, true);
		}
	}

	/** Side branches off the limbs' bare lengths, now to one side and now to the other, each into a small mass of leaves of its own. */
	void FBroadleafPlan::GrowShoots(FRandomStream& Random)
	{
		const int32 Masses = Habit.Masses.Num();
		const int32 Grown = Nodes.Num();
		TArray<float> Bare;
		Bare.SetNumZeroed(Grown);
		float Side = 1.f;
		for (int32 Node = 1; Node < Grown; ++Node)
		{
			const int32 Parent = Nodes[Node].Parent;
			if (Parent == INDEX_NONE || Nodes[Node].Mass == INDEX_NONE)
			{
				continue;
			}
			const FVector3f P = Nodes[Node].P;
			const FVector3f Along = (P - Nodes[Parent].P).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			float Leafy2 = TNumericLimits<float>::Max();
			for (const FMass& Mass : Habit.Masses)
			{
				Leafy2 = FMath::Min(Leafy2, ((P - Mass.Center) / Mass.Half).SizeSquared());
			}
			Bare[Node] = Leafy2 < 0.8f ? 0.f : Bare[Parent] + FVector3f::Distance(P, Nodes[Parent].P);
			if (Bare[Node] < Habit.ShootEvery || Nodes[Node].Kids > 2 || P.Z < Habit.LimbFrom + 40.f)
			{
				continue;
			}
			Bare[Node] = 0.f;
			Side = -Side;
			const FVector3f Aside = FVector3f::CrossProduct(FVector3f::UpVector, Along).GetSafeNormal(UE_SMALL_NUMBER, Around(Node * GoldenTurn)) * Side;
			const FMass& Limb = Habit.Masses[FMath::Min(Nodes[Node].Mass, Masses - 1)];
			const float Out = Random.FRandRange(0.75f, 1.15f) * Limb.Half.X;
			FMass Mass;
			Mass.Center = P + Aside * (Out * 0.75f) + Along * (Out * 0.45f) + FVector3f(0.f, 0.f, Out * Random.FRandRange(0.1f, 0.5f));
			Mass.Half = Limb.Half * Random.FRandRange(0.55f, 0.72f);
			Mass.Turn = Limb.Turn;
			if (Mass.Center.Z - Mass.Half.Z < Habit.LeafFrom)
			{
				Mass.Center.Z = Habit.LeafFrom + Mass.Half.Z;
			}
			const int32 Index = Habit.Masses.Add(Mass);
			GrowLimb(Random, Node, Index);
		}
	}

	/** Twigs grow toward the points of light in each mass; a point is spent once a twig comes near it. */
	void FBroadleafPlan::GrowTwigs(FRandomStream& Random)
	{
		struct FLight
		{
			FVector3f P;
			int32 Mass = 0;
			int32 Near = INDEX_NONE;
			float Distance2 = TNumericLimits<float>::Max();
			bool bSpent = false;
		};
		TArray<FLight> Lights;
		for (int32 Index = 0; Index < Habit.Masses.Num(); ++Index)
		{
			const FMass& Mass = Habit.Masses[Index];
			const float Volume = 4.19f * Mass.Half.X * Mass.Half.Y * Mass.Half.Z * 1e-6f;
			const int32 Count = FMath::Max(FMath::RoundToInt(Volume * Habit.Fill * (Mass.bBare ? 0.6f : 1.f)), 6);
			for (int32 Point = 0; Point < Count; ++Point)
			{
				// In the mass's outer half for the most part: leaves live where the light is.
				const FVector3f Unit = RandomUnit(Random) * FMath::Pow(Random.FRandRange(0.12f, 1.f), 0.4f);
				FLight Light;
				Light.P = Mass.Center + Unit * Mass.Half;
				Light.Mass = Index;
				if (Light.P.Z > Habit.LeafFrom + Habit.LightFrom)
				{
					Lights.Add(Light);
				}
			}
		}
		const float Reach2 = FMath::Square(Habit.Reach);
		const float Seen2 = FMath::Square(320.f);
		auto See = [&](int32 FirstNew)
		{
			for (FLight& Light : Lights)
			{
				if (Light.bSpent)
				{
					continue;
				}
				for (int32 Node = FirstNew; Node < Nodes.Num(); ++Node)
				{
					if (Nodes[Node].P.Z < Habit.LimbFrom)
					{
						continue;
					}
					const float Distance2 = FVector3f::DistSquared(Nodes[Node].P, Light.P);
					if (Distance2 < Light.Distance2)
					{
						Light.Distance2 = Distance2;
						Light.Near = Node;
					}
				}
				Light.bSpent = Light.Distance2 < Reach2;
			}
		};
		See(0);
		TArray<FVector3f> Pull;
		TArray<int32> Heads;
		for (int32 Round = 0; Round < 90; ++Round)
		{
			Pull.Reset();
			Pull.SetNumZeroed(Nodes.Num());
			Heads.Reset();
			Heads.SetNumZeroed(Nodes.Num());
			TArray<int32> Masses;
			Masses.Init(INDEX_NONE, Nodes.Num());
			for (const FLight& Light : Lights)
			{
				if (!Light.bSpent && Light.Near != INDEX_NONE && Light.Distance2 < Seen2)
				{
					Pull[Light.Near] += (Light.P - Nodes[Light.Near].P).GetSafeNormal();
					++Heads[Light.Near];
					Masses[Light.Near] = Light.Mass;
				}
			}
			const int32 Known = Nodes.Num();
			for (int32 Node = 0; Node < Known; ++Node)
			{
				if (Heads[Node] == 0 || Nodes[Node].Kids > 3)
				{
					continue;
				}
				const FVector3f P = Nodes[Node].P;
				const int32 Before = Nodes[Node].Parent;
				const FVector3f Along = Before != INDEX_NONE ? (P - Nodes[Before].P).GetSafeNormal() : FVector3f::UpVector;
				FVector3f Direction = (Pull[Node] / static_cast<float>(Heads[Node]) + Along * Habit.Straight + FVector3f(0.f, 0.f, Habit.Rise) + RandomUnit(Random) * Habit.Wander)
					.GetSafeNormal(UE_SMALL_NUMBER, Along);
				// A shrub's stem that turned over for the light below it stood out of the leaves as a hoop.
				Direction.Z = FMath::Max(Direction.Z, Habit.Steepest);
				Add(P + Direction * Habit.Step, Node, Masses[Node], false);
			}
			if (Nodes.Num() == Known)
			{
				break;
			}
			See(Known);
		}
	}

	/** Each stem as thick as what it carries, the whole tree scaled so its trunk has the species' girth. */
	void FBroadleafPlan::Thicken()
	{
		TArray<float> Load;
		Load.SetNumZeroed(Nodes.Num());
		// Children always come after their parents.
		for (int32 Node = Nodes.Num() - 1; Node >= 0; --Node)
		{
			if (Nodes[Node].Kids == 0)
			{
				Load[Node] = FMath::Pow(Habit.Twig, Habit.Pipe);
			}
			// Growth of its own along the way, so a stem without a fork still tapers.
			Load[Node] *= 1.012f;
			Nodes[Node].Radius = FMath::Pow(Load[Node], 1.f / Habit.Pipe);
			if (Nodes[Node].Parent != INDEX_NONE)
			{
				Load[Nodes[Node].Parent] += Load[Node];
			}
		}
		float Thickest = Habit.Twig * 1.5f;
		for (const FNode& Node : Nodes)
		{
			Thickest = FMath::Max(Thickest, Node.Radius);
		}
		const float Power = FMath::Loge(Habit.TrunkRadius / Habit.Twig) / FMath::Loge(Thickest / Habit.Twig);
		for (FNode& Node : Nodes)
		{
			Node.Radius = Habit.Twig * FMath::Pow(Node.Radius / Habit.Twig, Power);
		}
		// The stem goes on through its thickest child, the straighter of two alike.
		for (int32 Node = 1; Node < Nodes.Num(); ++Node)
		{
			const int32 Parent = Nodes[Node].Parent;
			if (Parent == INDEX_NONE)
			{
				continue;
			}
			auto Score = [&](int32 Child)
			{
				const int32 Before = Nodes[Parent].Parent;
				const FVector3f Along = Before != INDEX_NONE ? (Nodes[Parent].P - Nodes[Before].P).GetSafeNormal() : FVector3f::UpVector;
				return Nodes[Child].Radius * (1.f + 0.35f * FVector3f::DotProduct((Nodes[Child].P - Nodes[Parent].P).GetSafeNormal(), Along));
			};
			if (Nodes[Parent].Main == INDEX_NONE || Score(Node) > Score(Nodes[Parent].Main))
			{
				Nodes[Parent].Main = Node;
			}
		}
		// The growth's small zigzags eased out of the stems, the forks kept.
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			TArray<FVector3f> Eased;
			for (const FNode& Node : Nodes)
			{
				Eased.Add(Node.Parent != INDEX_NONE && Node.Main != INDEX_NONE ? FMath::Lerp(Node.P, (Nodes[Node.Parent].P + Nodes[Node.Main].P) * 0.5f, 0.45f) : Node.P);
			}
			for (int32 Node = 0; Node < Nodes.Num(); ++Node)
			{
				Nodes[Node].P = Eased[Node];
			}
		}
		if (Habit.Crook > 0.f)
		{
			// A limb turns off where it forks, away from what leaves it there, and jinks now and then between: straight runs with
			// elbows, not one bow. Every node's own number decides, so nothing else is drawn differently for it.
			TArray<FVector3f> Moved;
			for (int32 Node = 0; Node < Nodes.Num(); ++Node)
			{
				const FNode& Here = Nodes[Node];
				FVector3f Off = FVector3f::ZeroVector;
				if (Here.Parent != INDEX_NONE && Here.Main != INDEX_NONE && Here.Radius > 1.2f && Here.P.Z > Habit.LimbFrom)
				{
					const FVector3f Along = (Nodes[Here.Main].P - Nodes[Here.Parent].P).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
					const float Thick = FMath::Clamp(Here.Radius / 5.f, 0.35f, 1.f);
					if (Here.Kids > 1)
					{
						for (int32 Child = Node + 1; Child < Nodes.Num(); ++Child)
						{
							if (Nodes[Child].Parent == Node && Child != Here.Main)
							{
								const FVector3f Way = (Nodes[Child].P - Here.P).GetSafeNormal();
								Off += (Way - Along * FVector3f::DotProduct(Way, Along)) * (Habit.Crook * FMath::Clamp(Nodes[Child].Radius / Here.Radius, 0.2f, 1.f));
							}
						}
					}
					else if (Node % 3 == 0)
					{
						FRandomStream Own(Node * 7919 + Habit.Seed);
						const FVector3f Way = RandomUnit(Own);
						Off = (Way - Along * FVector3f::DotProduct(Way, Along)) * (Habit.Crook * 0.8f);
					}
					Off *= Thick;
				}
				Moved.Add(Here.P + Off);
			}
			for (int32 Node = 0; Node < Nodes.Num(); ++Node)
			{
				Nodes[Node].P = Moved[Node];
			}
		}
		// Thin wood sways, thick wood stands; everything higher up sways more.
		for (FNode& Node : Nodes)
		{
			const float Thin = 1.f - FMath::Pow(FMath::Clamp(Node.Radius / Habit.TrunkRadius, 0.f, 1.f), 0.45f);
			Node.Wind = Habit.Wind * 0.85f * Thin * FMath::SmoothStep(60.f, 420.f, Node.P.Z);
		}
	}

	/**
	 * Twigs bend as wood does. Grown toward points of light they turned back on themselves in one corner, and with the leaves
	 * round the eye thinned away they stood against the sky like bent wire (lead's review, 2026-12-24). Each goes on the way it
	 * came and turns, a little at every node, toward where it had grown to, but never back on itself; its last pieces turn up.
	 * Before the leaves are hung, so these sit on the wood as drawn.
	 */
	void FBroadleafPlan::EaseTwigs()
	{
		constexpr float ThickestTwig = 4.f;
		/** The most a twig turns at one node, where it leaves another twig, where it leaves a limb, and in all from there on. */
		constexpr float TurnOn = 0.38f;
		constexpr float TurnOffTwig = 0.85f;
		constexpr float TurnOffLimb = 1.15f;
		constexpr float TurnInAll = 1.2f;
		/** None heads down more steeply than this, but on a species whose twigs hang. */
		const float Lowest = Habit.TipUp > 0.f ? -0.25f : -1.f;
		auto Within = [](const FVector3f& Way, const FVector3f& Along, float Most)
		{
			const float Straight = FVector3f::DotProduct(Way, Along);
			if (Straight >= FMath::Cos(Most))
			{
				return Way;
			}
			FVector3f A;
			FVector3f B;
			SquareTo(Along, A, B);
			return Along * FMath::Cos(Most) + (Way - Along * Straight).GetSafeNormal(UE_SMALL_NUMBER, A) * FMath::Sin(Most);
		};
		TArray<FVector3f> Grown;
		TArray<FVector3f> Ways;
		/** The way each node's twig set out on. */
		TArray<FVector3f> Starts;
		TArray<int32> ToTip;
		Grown.Reserve(Nodes.Num());
		for (const FNode& Node : Nodes)
		{
			Grown.Add(Node.P);
		}
		Ways.Init(FVector3f::UpVector, Nodes.Num());
		Starts.Init(FVector3f::UpVector, Nodes.Num());
		ToTip.SetNumZeroed(Nodes.Num());
		// Children always come after their parents.
		for (int32 Node = Nodes.Num() - 1; Node >= 0; --Node)
		{
			ToTip[Node] = Nodes[Node].Main != INDEX_NONE ? ToTip[Nodes[Node].Main] + 1 : 0;
		}
		for (int32 Node = 0; Node < Nodes.Num(); ++Node)
		{
			FNode& Here = Nodes[Node];
			if (Here.Parent == INDEX_NONE)
			{
				continue;
			}
			const FVector3f& Along = Ways[Here.Parent];
			const FVector3f Piece = Grown[Node] - Grown[Here.Parent];
			if (Here.Radius > ThickestTwig)
			{
				Ways[Node] = Piece.GetSafeNormal(UE_SMALL_NUMBER, Along);
				Starts[Node] = Ways[Node];
				continue;
			}
			const FVector3f From = Nodes[Here.Parent].P;
			const FVector3f Goal = Here.Main != INDEX_NONE ? (Grown[Node] + Grown[Here.Main]) * 0.5f : Grown[Node];
			FVector3f Way = (Goal - From).GetSafeNormal(UE_SMALL_NUMBER, Along);
			const bool bGoesOn = Nodes[Here.Parent].Main == Node;
			if (bGoesOn)
			{
				Way = Within(Way, Starts[Here.Parent], TurnInAll);
			}
			Way.Z = FMath::Max(Way.Z, Lowest);
			if (ToTip[Node] < 2 && Habit.TipUp > 0.f)
			{
				Way.Z = FMath::Max(Way.Z, Along.Z) + Habit.TipUp;
			}
			Way = Within(Way.GetSafeNormal(UE_SMALL_NUMBER, Along), Along, bGoesOn ? TurnOn : (Nodes[Here.Parent].Radius > ThickestTwig ? TurnOffLimb : TurnOffTwig));
			Here.P = From + Way * Piece.Size();
			Ways[Node] = Way;
			Starts[Node] = bGoesOn ? Starts[Here.Parent] : Way;
		}
	}

	void FBroadleafPlan::DrawStems(FRandomStream& Random)
	{
		for (int32 Node = 0; Node < Nodes.Num(); ++Node)
		{
			const int32 Parent = Nodes[Node].Parent;
			if (Parent != INDEX_NONE && Nodes[Parent].Main == Node)
			{
				continue;
			}
			FStem Stem;
			Stem.bTrunk = Parent == INDEX_NONE;
			if (Parent != INDEX_NONE)
			{
				// From thin inside its parent, so it wedges out of the bark with no cut end showing, to swollen just outside.
				Stem.Points.Add(Nodes[Parent].P);
				Stem.Radii.Add(FMath::Min(Nodes[Node].Radius * 0.75f, Nodes[Parent].Radius * 0.55f));
				Stem.Winds.Add(Nodes[Parent].Wind);
			}
			for (int32 At = Node; At != INDEX_NONE; At = Nodes[At].Main)
			{
				Stem.Points.Add(Nodes[At].P);
				Stem.Radii.Add(Nodes[At].Radius);
				Stem.Winds.Add(Nodes[At].Wind);
			}
			if (!Stem.bTrunk)
			{
				Stem.Radii[1] = FMath::Min(Stem.Radii[1] * 1.2f, Nodes[Parent].Radius * 0.9f);
			}
			// The girth's steps at the forks run out over the stem below and above them.
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				for (int32 Point = Stem.bTrunk ? 1 : 2; Point + 1 < Stem.Radii.Num(); ++Point)
				{
					Stem.Radii[Point] = FMath::Lerp(Stem.Radii[Point], (Stem.Radii[Point - 1] + Stem.Radii[Point + 1]) * 0.5f, 0.6f);
				}
			}
			if (!Stem.bTrunk && Stem.Radii[1] < ThinWood && !IsShrub())
			{
				// A twig thins evenly to its tip.
				const int32 Pieces = Stem.Radii.Num() - 1;
				for (int32 Point = 2; Point <= Pieces; ++Point)
				{
					Stem.Radii[Point] = FMath::Lerp(Stem.Radii[1], FMath::Min(Habit.Twig, Stem.Radii[1]), static_cast<float>(Point - 1) / (Pieces - 1));
				}
			}
			if (Habit.Knobbly > 0.f)
			{
				int32 At = Node;
				for (int32 Point = Stem.bTrunk ? 0 : 1; Point < Stem.Radii.Num() && At != INDEX_NONE; ++Point, At = Nodes[At].Main)
				{
					if (Stem.Radii[Point] > 1.5f && Stem.Points[Point].Z > (Stem.bTrunk ? Habit.LimbFrom : 0.f))
					{
						FRandomStream Own(At * 6151 + Habit.Seed);
						Stem.Radii[Point] *= 1.f + Habit.Knobbly * (Own.FRandRange(-0.6f, 0.6f) + (Nodes[At].Kids > 1 ? 1.1f : 0.f));
					}
				}
			}
			float Length = 0.f;
			for (int32 Point = 1; Point < Stem.Points.Num(); ++Point)
			{
				Length += FVector3f::Distance(Stem.Points[Point], Stem.Points[Point - 1]);
			}
			// The fattest and longest first where there are more than a LOD can draw; of the twigs, those low down before those
			// nobody sees from the ground.
			const float Base = Stem.Radii[FMath::Min(1, Stem.Radii.Num() - 1)];
			Stem.Weight = Stem.bTrunk ? 1e9f : Base * FMath::Sqrt(Length) * (Base < ThinWood ? FMath::Lerp(1.6f, 0.8f, FMath::SmoothStep(400.f, 900.f, Stem.Points[0].Z)) : 1.f);
			Stems.Add(MoveTemp(Stem));
		}
		// Stubs of lost branches on the trunk under the crown and along the limbs' first metres.
		const int32 Grown = Stems.Num();
		for (int32 Index = 0; Index < Habit.Stubs; ++Index)
		{
			const FStem& From = Stems[Index < (Habit.Stubs + 1) / 2 ? 0 : Random.RandRange(0, FMath::Min(Grown - 1, 40))];
			if (From.Radii[0] < 6.f)
			{
				continue;
			}
			const int32 Count = From.Points.Num();
			const float Share = From.bTrunk ? Random.FRandRange(0.12f, 0.5f) : Random.FRandRange(0.12f, 0.4f);
			const int32 Point = FMath::Clamp(FMath::RoundToInt(Share * Count), 1, Count - 2);
			const float Radius = From.Radii[Point];
			if (From.Points[Point].Z < 110.f || Radius < 5.f)
			{
				continue;
			}
			const FVector3f Along = (From.Points[Point + 1] - From.Points[Point]).GetSafeNormal();
			FVector3f A;
			FVector3f B;
			SquareTo(Along, A, B);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			const FVector3f Out = ((A * FMath::Cos(Yaw) + B * FMath::Sin(Yaw)) + Along * Random.FRandRange(0.1f, 0.6f)).GetSafeNormal();
			const float Thick = FMath::Clamp(static_cast<float>(Radius * Random.FRandRange(0.2f, 0.36f)), 1.8f, 7.f);
			const float Long = Radius + Thick * Random.FRandRange(0.9f, 3.2f);
			FStem Stub;
			Stub.bBroken = true;
			Stub.Points = { From.Points[Point], From.Points[Point] + Out * (Radius * 0.9f), From.Points[Point] + Out * Long + FVector3f(0.f, 0.f, -Thick * 0.4f) };
			Stub.Radii = { Thick * 1.7f, Thick * 1.35f, Thick * 0.85f };
			Stub.Winds = { From.Winds[Point], From.Winds[Point], From.Winds[Point] };
			Stub.Weight = Thick * 20.f;
			Stems.Add(MoveTemp(Stub));
		}
		Stems.StableSort([](const FStem& A, const FStem& B) { return A.Weight > B.Weight; });
	}

	void FBroadleafPlan::HangLeaves(FRandomStream& Random)
	{
		for (int32 Node = 0; Node < Nodes.Num(); ++Node)
		{
			const FNode& Here = Nodes[Node];
			if (Here.Mass == INDEX_NONE || Here.Parent == INDEX_NONE)
			{
				continue;
			}
			const bool bTip = Here.Kids == 0;
			// Leafy twigs carry them along their length too, but no wood thick enough to have lost its leaves.
			if (!bTip && (Here.Radius > 2.6f || Random.FRand() > Habit.Step / Habit.Spacing))
			{
				continue;
			}
			const FMass& Mass = Habit.Masses[Here.Mass];
			const FNode& Before = Nodes[Here.Parent];
			const FVector3f Root = Before.Parent != INDEX_NONE ? Nodes[Before.Parent].P : Before.P;
			const FVector3f Along = (Here.P - Root).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			const FVector3f Out = FVector3f(Here.P.X - CrownMiddle.X, Here.P.Y - CrownMiddle.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, Around(Node * GoldenTurn));
			FVector3f A;
			FVector3f B;
			SquareTo(Along, A, B);
			const float Yaw = Node * GoldenTurn + Random.FRandRange(-0.5f, 0.5f);
			const FVector3f Aside = A * FMath::Cos(Yaw) + B * FMath::Sin(Yaw);

			FCard Card;
			Card.Mass = Here.Mass;
			Card.Size = Random.FRandRange(Habit.Leaf.X, Habit.Leaf.Y) * (bTip ? 1.f : 0.86f);
			Card.Axis = ((bTip ? Along : Along * 0.55f + Aside * 0.8f) + FVector3f(0.f, 0.f, Habit.Lift) + Out * Habit.Outward).GetSafeNormal(UE_SMALL_NUMBER, Along);
			Card.Base = Here.P - Card.Axis * (Card.Size * Habit.Back * (bTip ? 1.f : 0.4f));
			// Its tip off the ground and out of a walking player's face.
			const float Lowest = Card.Base.Z + Card.Axis.Z * Card.Size - Habit.Droop * Card.Size;
			if (Lowest < Habit.LeafFrom)
			{
				Card.Axis.Z += FMath::Min((Habit.LeafFrom - Lowest) / Card.Size, 0.9f);
				Card.Axis = Card.Axis.GetSafeNormal();
			}
			const FVector3f Skyward = (FVector3f::UpVector - Card.Axis * Card.Axis.Z).GetSafeNormal(UE_SMALL_NUMBER, Out);
			const FVector3f Sideward = (Out - Card.Axis * FVector3f::DotProduct(Out, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, Skyward);
			const FVector3f Face = FMath::Lerp(Skyward, Sideward, static_cast<float>(Random.FRandRange(Habit.Facing.X, Habit.Facing.Y))).GetSafeNormal(UE_SMALL_NUMBER, Skyward);
			const float Roll = Random.FRandRange(-Habit.Roll, Habit.Roll);
			Card.Facing = (Face * FMath::Cos(Roll) + FVector3f::CrossProduct(Card.Axis, Face) * FMath::Sin(Roll)).GetSafeNormal(UE_SMALL_NUMBER, Face);
			if (Habit.FaceBelow > 0.f)
			{
				// To the eye of a man a few steps out from the crown's edge, on this branchlet's own side of the tree.
				FRandomStream Own(Habit.Seed * 911 + Node);
				FRandomStream& Dice = Habit.bFaceApart ? Own : Random;
				const FVector3f Middle = Card.Base + Card.Axis * (Card.Size * 0.5f);
				// Or of one some way round the tree from there: a clump whose sprays all look one way is rows of dashes from its side.
				const float Round = FMath::Atan2(Out.Y, Out.X) + FRandomStream(Habit.Seed * 1361 + Node * 7).FRandRange(-Habit.FaceRound, Habit.FaceRound);
				const FVector3f Eye = Around(Round) * (FVector2f(Middle.X, Middle.Y).Size() + Dice.FRandRange(150.f, 700.f)) + FVector3f(0.f, 0.f, 170.f);
				const FVector3f Ray = (Eye - Middle).GetSafeNormal(UE_SMALL_NUMBER, Out);
				FVector3f Toward = (Ray - Card.Axis * FVector3f::DotProduct(Ray, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, Card.Facing);
				Toward = FVector3f::DotProduct(Toward, Card.Facing) < 0.f ? -Toward : Toward;
				const float Low = 1.f - FMath::SmoothStep(450.f, 950.f, Middle.Z);
				const float Share = Habit.FaceBelow * FMath::Lerp(0.3f, 1.f, Low) * Dice.FRandRange(0.5f, 1.f);
				Card.Facing = FMath::Lerp(Card.Facing, Toward, Share).GetSafeNormal(UE_SMALL_NUMBER, Card.Facing);
			}
			Card.bMirror = Random.FRand() < 0.5f;
			const FVector3f Off = (Here.P - Mass.Center) / Mass.Half;
			const float Edge = FMath::SmoothStep(0.75f, 1.15f, Off.Size());
			const bool bThin = Random.FRand() < Habit.Thin * (0.6f + 1.1f * Edge);
			Card.Cell = Mass.bBare ? 3 : (bThin ? (Random.FRand() < 0.7f ? 2 : 3) : Random.RandRange(0, 1));
			Card.Cell -= Card.Cell > 1 && !Mass.bBare && Here.P.Z > Habit.ThinTo ? 2 : 0;
			Card.Cell = FMath::Min(Card.Cell, Cells.Num() - 1);
			Card.Wind = Here.Wind;
			Card.Turn = Mass.Turn + Random.FRandRange(-1.f, 1.f) * Habit.TurnByChance;
			Card.Light = Random.FRandRange(0.88f, 1.f);
			if (Card.Base.Z + FMath::Min(Card.Axis.Z * Card.Size, 0.f) > Habit.LeafFrom - 40.f)
			{
				Cards.Add(Card);
			}
		}
	}

	/** Leaf area into voxels, so any point can be asked how much of the sky it sees through the crown. */
	void FBroadleafPlan::MeasureShade()
	{
		FBox3f Box(ForceInit);
		for (const FCard& Card : Cards)
		{
			Box += Card.Base;
			Box += Card.Base + Card.Axis * Card.Size;
		}
		GridFrom = Box.Min - FVector3f(Voxel * 1.5f);
		const FVector3f Extent = Box.Max - GridFrom + FVector3f(Voxel * 1.5f);
		GridX = FMath::CeilToInt(Extent.X / Voxel) + 1;
		GridY = FMath::CeilToInt(Extent.Y / Voxel) + 1;
		GridZ = FMath::CeilToInt(Extent.Z / Voxel) + 1;
		Leafy.SetNumZeroed(GridX * GridY * GridZ);
		for (const FCard& Card : Cards)
		{
			const FVector3f Side = FVector3f::CrossProduct(Card.Facing, Card.Axis);
			// About half of a card is leaf, less on the thin cells.
			const float Area = Card.Size * Card.Size * (Card.Cell >= 3 ? 0.08f : (Card.Cell == 2 ? 0.25f : 0.42f)) / 9.f;
			for (int32 Along = 0; Along < 3; ++Along)
			{
				for (int32 Across = -1; Across <= 1; ++Across)
				{
					const FVector3f P = (Card.Base + Card.Axis * (Card.Size * (0.25f + 0.28f * Along)) + Side * (Card.Size * 0.26f * Across) - GridFrom) / Voxel;
					const int32 X = FMath::Clamp(FMath::FloorToInt(P.X), 0, GridX - 1);
					const int32 Y = FMath::Clamp(FMath::FloorToInt(P.Y), 0, GridY - 1);
					const int32 Z = FMath::Clamp(FMath::FloorToInt(P.Z), 0, GridZ - 1);
					Leafy[(Z * GridY + Y) * GridX + X] += Area / (Voxel * Voxel * Voxel);
				}
			}
		}
	}

	/** The share of the sky seen from P through the leaves: 1 in the open, near 0 deep inside. */
	float FBroadleafPlan::SkyAt(const FVector3f& P) const
	{
		static const FVector3f Ways[] = { { 0.f, 0.f, 1.f }, { 0.7f, 0.f, 0.71f }, { -0.7f, 0.f, 0.71f }, { 0.f, 0.7f, 0.71f }, { 0.f, -0.7f, 0.71f },
			{ 0.68f, 0.68f, 0.26f }, { -0.68f, 0.68f, 0.26f }, { 0.68f, -0.68f, 0.26f }, { -0.68f, -0.68f, 0.26f } };
		static const float Weights[] = { 1.6f, 1.2f, 1.2f, 1.2f, 1.2f, 0.8f, 0.8f, 0.8f, 0.8f };
		float Sum = 0.f;
		float Total = 0.f;
		for (int32 Way = 0; Way < UE_ARRAY_COUNT(Ways); ++Way)
		{
			float Depth = 0.f;
			for (float Distance = Voxel * 0.7f; Distance < 700.f; Distance += Voxel)
			{
				const FVector3f At = (P + Ways[Way] * Distance - GridFrom) / Voxel;
				const int32 X = FMath::FloorToInt(At.X);
				const int32 Y = FMath::FloorToInt(At.Y);
				const int32 Z = FMath::FloorToInt(At.Z);
				if (X < 0 || Y < 0 || Z < 0 || X >= GridX || Y >= GridY || Z >= GridZ)
				{
					break;
				}
				Depth += Leafy[(Z * GridY + Y) * GridX + X] * Voxel;
			}
			Sum += Weights[Way] * FMath::Exp(-0.55f * Depth);
			Total += Weights[Way];
		}
		return Sum / Total;
	}

	/** The leaves ordered so that every LOD's share of them is spread evenly: each next one is the farthest from those before it. */
	void FBroadleafPlan::Rank()
	{
		const int32 Count = Cards.Num();
		TArray<float> Away;
		Away.Init(TNumericLimits<float>::Max(), Count);
		TArray<FCard> Ordered;
		Ordered.Reserve(Count);
		auto Middle = [](const FCard& Card) { return Card.Base + Card.Axis * (Card.Size * 0.5f); };
		int32 Next = 0;
		for (int32 Taken = 0; Taken < Count; ++Taken)
		{
			const FVector3f From = Middle(Cards[Next]);
			Ordered.Add(Cards[Next]);
			Away[Next] = -1.f;
			int32 Farthest = INDEX_NONE;
			float Best = -1.f;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (Away[Index] < 0.f)
				{
					continue;
				}
				// The dense cells first: far off, the thin ones add nothing.
				const float Distance = FVector3f::Distance(Middle(Cards[Index]), From) * (Cards[Index].Cell >= 2 ? 0.8f : 1.f);
				Away[Index] = FMath::Min(Away[Index], Distance);
				if (Away[Index] > Best)
				{
					Best = Away[Index];
					Farthest = Index;
				}
			}
			Next = Farthest;
		}
		Cards = MoveTemp(Ordered);
	}

	/** The stems a LOD has the triangles for, the heaviest first (DrawStems' order). */
	TArray<int32> FBroadleafPlan::DrawnStems(int32 LOD) const
	{
		TArray<int32> Drawn;
		int32 Left = Habit.BarkBudget[LOD];
		for (int32 Index = 0; Index < Stems.Num(); ++Index)
		{
			const int32 Cost = AddBark(nullptr, Stems[Index], LOD);
			if (Cost <= Left || Index == 0)
			{
				Left -= Cost;
				Drawn.Add(Index);
			}
		}
		return Drawn;
	}

	/**
	 * No branchlet hangs in the air: one whose twig there were no triangles for is drawn up to the nearest wood that is
	 * there, and one with no wood near it is left out.
	 */
	void FBroadleafPlan::TieLeaves()
	{
		TArray<FVector3f> Wood;
		for (const int32 Index : DrawnStems(0))
		{
			const FStem& Stem = Stems[Index];
			for (int32 Point = 0; Point < Stem.Points.Num(); ++Point)
			{
				Wood.Add(Stem.Points[Point]);
				if (Point > 0)
				{
					Wood.Add((Stem.Points[Point] + Stem.Points[Point - 1]) * 0.5f);
				}
			}
		}
		auto Middle = [](const FCard& Card) { return Card.Base + Card.Axis * (Card.Size * 0.5f); };
		TArray<FCard> Tied;
		TArray<FCard> Outer;
		for (FCard Card : Cards)
		{
			// One spray by itself out beyond the crown reads as a mistake, not as a twig; a few together out there go before the
			// others where fewer are drawn, or one of them would be left on its own.
			int32 Company = 0;
			for (int32 Other = 0; Other < Cards.Num() && Company < 5; ++Other)
			{
				Company += FVector3f::DistSquared(Middle(Cards[Other]), Middle(Card)) < FMath::Square(Card.Size * 0.95f) ? 1 : 0;
			}
			if (Company < 3)
			{
				continue;
			}
			// Its painted twig runs from its foot up its middle.
			FVector3f Nearest = FVector3f::ZeroVector;
			FVector3f Hold = Card.Base;
			float Best = TNumericLimits<float>::Max();
			for (const float Up : { 0.f, 0.2f, 0.4f })
			{
				const FVector3f On = Card.Base + Card.Axis * (Card.Size * Up);
				for (const FVector3f& Point : Wood)
				{
					const float Distance2 = FVector3f::DistSquared(Point, On);
					if (Distance2 < Best)
					{
						Best = Distance2;
						Nearest = Point;
						Hold = On;
					}
				}
			}
			const float Off = FMath::Sqrt(Best);
			const float Near = Card.Size * 0.1f;
			if (Off > Card.Size * 0.85f)
			{
				continue;
			}
			if (Off > Near)
			{
				Card.Base += (Nearest - Hold) * ((Off - Near * 0.5f) / Off);
			}
			(Company < 5 ? Outer : Tied).Add(Card);
			if (Tied.Num() + Outer.Num() == Habit.Cards)
			{
				break;
			}
		}
		Tied.Append(Outer);
		Cards = MoveTemp(Tied);
	}

	/**
	 * Cuts every stem back to its last leaves or the last branch that has some, and takes out the stems that have neither.
	 * A tree's triangles for that wood are saved, not spent on more twigs, which would be as bare: its leaves are tied by now.
	 */
	void FBroadleafPlan::EndInLeaves()
	{
		TArray<int32> Drawn[UE_ARRAY_COUNT(Habit.BarkBudget)];
		for (int32 LOD = 0; LOD < UE_ARRAY_COUNT(Drawn) && !IsShrub(); ++LOD)
		{
			Drawn[LOD] = DrawnStems(LOD);
		}
		TArray<FVector3f> Leafed;
		for (const FCard& Card : Cards)
		{
			for (const float Up : { 0.f, 0.2f, 0.4f })
			{
				Leafed.Add(Card.Base + Card.Axis * (Card.Size * Up));
			}
		}
		const float Near2 = FMath::Square(Habit.Leaf.X * 0.17f);
		TArray<int32> Ends;
		for (const FStem& Stem : Stems)
		{
			int32 End = Stem.Points.Num() - 1;
			for (; End > 0 && !Stem.bBroken; --End)
			{
				bool bLeafed = false;
				for (int32 At = 0; At < Leafed.Num() && !bLeafed; ++At)
				{
					bLeafed = FVector3f::DistSquared(Leafed[At], Stem.Points[End]) < Near2;
				}
				if (bLeafed)
				{
					break;
				}
			}
			Ends.Add(End);
		}
		// What a branch keeps, the stem it leaves must reach.
		for (bool bMoved = true; bMoved;)
		{
			bMoved = false;
			for (int32 Child = 0; Child < Stems.Num(); ++Child)
			{
				if (Ends[Child] == 0 || Stems[Child].bTrunk || Stems[Child].bBroken)
				{
					continue;
				}
				for (int32 Index = 0; Index < Stems.Num(); ++Index)
				{
					for (int32 Point = Stems[Index].Points.Num() - 1; Index != Child && Point > Ends[Index]; --Point)
					{
						if (FVector3f::DistSquared(Stems[Index].Points[Point], Stems[Child].Points[0]) < 0.01f)
						{
							Ends[Index] = Point;
							bMoved = true;
						}
					}
				}
			}
		}
		TArray<FStem> Kept;
		int32 Budget[UE_ARRAY_COUNT(Drawn)] = {};
		for (int32 Index = 0; Index < Stems.Num(); ++Index)
		{
			const int32 End = Ends[Index];
			if (End == 0)
			{
				continue;
			}
			FStem Stem = MoveTemp(Stems[Index]);
			if (End + 1 < Stem.Points.Num())
			{
				Stem.Points.SetNum(End + 1);
				Stem.Radii.SetNum(End + 1);
				Stem.Winds.SetNum(End + 1);
				// A twig's tip, not a cut end: a limb runs out to it over its last few pieces.
				const int32 Pieces = IsShrub() ? 2 : 5;
				for (int32 Point = FMath::Max(End - Pieces + 1, 1); Point <= End; ++Point)
				{
					Stem.Radii[Point] = FMath::Min(Stem.Radii[Point], IsShrub() ? Habit.Twig * (End - Point + 1) : FMath::Lerp(Habit.Twig, Stem.Radii[FMath::Max(End - Pieces, 0)], static_cast<float>(End - Point) / Pieces));
				}
			}
			for (int32 LOD = 0; LOD < UE_ARRAY_COUNT(Drawn); ++LOD)
			{
				Budget[LOD] += Drawn[LOD].Contains(Index) ? AddBark(nullptr, Stem, LOD) : 0;
			}
			Kept.Add(MoveTemp(Stem));
		}
		Stems = MoveTemp(Kept);
		for (int32 LOD = 0; LOD < UE_ARRAY_COUNT(Drawn) && !IsShrub(); ++LOD)
		{
			Habit.BarkBudget[LOD] = FMath::Min(Habit.BarkBudget[LOD], Budget[LOD]);
		}
	}

	void FBroadleafPlan::Grow()
	{
		FRandomStream Random(Habit.Seed * 131 + 17);
		FBox3f Crown(ForceInit);
		for (const FMass& Mass : Habit.Masses)
		{
			Crown += Mass.Center - Mass.Half;
			Crown += Mass.Center + Mass.Half;
		}
		CrownMiddle = (Crown.Min + Crown.Max) * 0.5f;
		CrownHalf = (Crown.Max - Crown.Min) * 0.5f;
		GrowTrunks(Random);
		GrowLimbs(Random);
		if (Habit.ShootEvery > 0.f)
		{
			GrowShoots(Random);
		}
		GrowTwigs(Random);
		Thicken();
		if (!IsShrub())
		{
			EaseTwigs();
		}
		DrawStems(Random);
		HangLeaves(Random);
		Rank();
		TieLeaves();
		if (Habit.bEndInLeaves)
		{
			EndInLeaves();
		}
		MeasureShade();

		FRandomStream Marks(Habit.Seed * 57 + 5);
		const float First = Marks.FRandRange(0.f, 2.f * PI);
		for (int32 Index = 0; Index < Habit.Roots; ++Index)
		{
			// The angle it runs out at, and its strength.
			RootYaws.Add(FVector2f(First + (Index + Marks.FRandRange(-0.3f, 0.3f)) * 2.f * PI / Habit.Roots, Marks.FRandRange(0.55f, 1.15f)));
		}
		for (int32 Index = 0; Index < Habit.Burrs; ++Index)
		{
			FBurr Burr;
			Burr.Height = Marks.FRandRange(90.f, FMath::Max(Habit.StemHeight * 0.8f, 160.f));
			Burr.Yaw = Marks.FRandRange(0.f, 2.f * PI);
			Burr.Size = Habit.TrunkRadius * Marks.FRandRange(0.45f, 0.8f);
			Burr.Out = Habit.TrunkRadius * Marks.FRandRange(0.1f, 0.24f);
			Burrs.Add(Burr);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Drawing.

	/** The trunk's section: swelling into its roots at the foot, fluted above them, burred here and there. */
	float FBroadleafPlan::TrunkRadiusAt(float Yaw, float Radius, float Height) const
	{
		const float Over = FMath::Max(Height - Habit.Ground, 0.f);
		const float Flaring = Habit.Flare * FMath::Pow(1.f - FMath::SmoothStep(0.f, Habit.FlareHeight, Over), 1.8f);
		const float Fluting = Habit.Flute * (1.f - FMath::SmoothStep(Habit.FlareHeight, Habit.FlareHeight * 3.6f, Over));
		float Ridge = 0.f;
		for (const FVector2f& Root : RootYaws)
		{
			// The ridges wind a little round the trunk as they climb.
			const float Off = FMath::Atan2(FMath::Sin(Yaw - Root.X - Over * 0.0016f), FMath::Cos(Yaw - Root.X - Over * 0.0016f));
			Ridge += Root.Y * FMath::Exp(-FMath::Square(Off / 0.36f));
		}
		float Result = Radius * (1.f + Flaring * (0.22f + 0.95f * Ridge) + Fluting * (Ridge - 0.45f));
		Result *= 1.f + 0.035f * FMath::Sin(2.f * Yaw + Height * 0.013f) + 0.025f * FMath::Sin(3.f * Yaw - Height * 0.021f + 1.3f);
		for (const FBurr& Burr : Burrs)
		{
			const float Off = FMath::Atan2(FMath::Sin(Yaw - Burr.Yaw), FMath::Cos(Yaw - Burr.Yaw)) * Radius;
			Result += Burr.Out * FMath::Exp(-(FMath::Square(Off) + FMath::Square((Height - Burr.Height) * 0.8f)) / FMath::Square(Burr.Size));
		}
		return Result;
	}

	/**
	 * A stem as tubes of ever fewer sides as it thins, a ring only where it bends or tapers. The triangles it takes; with no
	 * Mesh it only counts them.
	 *
	 * The leaves thin away within two metres of the eye, and wood of their own size left there stood against the sky as bent
	 * wire (gate 3, 2026-12-25). It is drawn with them, coloured from one spot of their sheet: a tree's thin wood near by,
	 * and all of a shrub's, which so takes one draw instead of two.
	 */
	int32 FBroadleafPlan::AddBark(FIronveilMeshBuilder* Mesh, const FStem& Stem, int32 LOD) const
	{
		// A twig near by: two short lengths of three sides running out to a point, so there are triangles for ten times as many.
		const bool bTwig = LOD == 0 && !Stem.bTrunk && !Stem.bBroken && Stem.Radii[FMath::Min(1, Stem.Radii.Num() - 1)] < ThinWood && !IsShrub();
		auto SidesFor = [LOD, bTwig, &Stem, Coarse = Habit.Coarse](float Radius)
		{
			if (LOD == 0)
			{
				if (bTwig)
				{
					return 3;
				}
				Radius /= Stem.bTrunk ? 1.f : FMath::Sqrt(Coarse);
				return Stem.bTrunk && Radius > 14.f ? 16 : (Radius > 11.f ? 10 : (Radius > 6.5f ? 8 : (Radius > 3.6f ? 6 : (Radius > 2.f ? 5 : (Radius > 1.4f ? 4 : 3)))));
			}
			if (LOD == 1)
			{
				return Radius > 14.f ? 10 : (Radius > 7.f ? 6 : (Radius > 3.f ? 4 : 3));
			}
			return LOD == 2 ? (Radius > 10.f ? 6 : (Radius > 5.f ? 4 : 3)) : (Radius > 8.f ? 4 : 3);
		};
		// Near by, a slim trunk is as round as a stout one where it swells into its roots: with eight sides the birch stood on a block.
		auto SidesAt = [this, LOD, &Stem, &SidesFor](int32 Point)
		{
			const bool bSwells = LOD == 0 && Stem.bTrunk && Habit.TrunkRadius > 8.f && Stem.Points[Point].Z < Habit.Ground + Habit.FlareHeight;
			return bSwells ? 16 : SidesFor(Stem.Radii[Point]);
		};
		const float Loose[] = { bTwig ? 3.f / Habit.Coarse : (Stem.bTrunk ? 0.5f : 0.8f), 1.8f, 5.f, 14.f };
		const int32 Last = Stem.Points.Num() - 1;
		// The rings: the ends, and where leaving a point out would move the stem's line or its girth too far.
		TArray<bool> Kept;
		Kept.Init(false, Last + 1);
		Kept[0] = true;
		Kept[Last] = true;
		TArray<FVector2f> Spans;
		Spans.Add(FVector2f(0.f, static_cast<float>(Last)));
		while (Spans.Num() > 0)
		{
			const int32 From = FMath::RoundToInt(Spans.Last().X);
			const int32 To = FMath::RoundToInt(Spans.Last().Y);
			Spans.SetNum(Spans.Num() - 1);
			float Worst = 0.f;
			int32 Where = INDEX_NONE;
			for (int32 Point = From + 1; Point < To; ++Point)
			{
				const float T = static_cast<float>(Point - From) / (To - From);
				const float Bend = FVector3f::Distance(Stem.Points[Point], FMath::Lerp(Stem.Points[From], Stem.Points[To], T));
				const float Girth = FMath::Abs(Stem.Radii[Point] - FMath::Lerp(Stem.Radii[From], Stem.Radii[To], T)) * 1.6f;
				const float Off = FMath::Max(Bend, Girth) / ((Loose[LOD] + Stem.Radii[Point] * (LOD == 0 ? 0.1f : 0.2f)) * (Stem.bTrunk && Habit.Canes.Num() == 0 ? 1.f : Habit.Coarse));
				if (Off > Worst)
				{
					Worst = Off;
					Where = Point;
				}
			}
			// The trunk's lowest metres keep every ring near by, for its flare and its burrs.
			const bool bFoot = Stem.bTrunk && LOD == 0 && To - From > 1 && Stem.Points[From].Z < FMath::Min(Habit.StemHeight, 330.f) && Habit.TrunkRadius > 6.f;
			if (Where != INDEX_NONE && (Worst > 1.f || bFoot))
			{
				Kept[Where] = true;
				Spans.Add(FVector2f(static_cast<float>(From), static_cast<float>(Where)));
				Spans.Add(FVector2f(static_cast<float>(Where), static_cast<float>(To)));
			}
		}
		// The trunk's foot stands where the camera cannot go; what is over it draws in too (DrawsInAt).
		const bool bDrawsIn = LOD == 0 && !Stem.bRoot && (!Stem.bTrunk || IsShrub());
		if (bDrawsIn && !IsShrub())
		{
			// Where the camera comes near a limb draws in ring by ring (IronveilMapTrees' LimbDrawsIn): with none for a metre, half the limb went in one picture.
			constexpr float Every = 28.f;
			float Since = 0.f;
			for (int32 Point = 1; Point < Last; ++Point)
			{
				Since += FVector3f::Distance(Stem.Points[Point], Stem.Points[Point - 1]);
				if (Kept[Point])
				{
					Since = 0.f;
				}
				else if (Since >= Every && Stem.Radii[Point] >= ThinWood && Stem.Points[Point].Z > 120.f && Stem.Points[Point].Z < 430.f)
				{
					Kept[Point] = true;
					Since = 0.f;
				}
			}
		}
		if (Stem.bTrunk && LOD == 1 && Habit.TrunkRadius > 6.f)
		{
			for (int32 Point = 2; Point < Last && Stem.Points[Point].Z < 200.f; Point += 3)
			{
				Kept[Point] = true;
			}
		}
		TArray<int32> Rings;
		for (int32 Point = 0; Point <= Last; ++Point)
		{
			if (Kept[Point])
			{
				Rings.Add(Point);
			}
		}
		// Over its own height a trunk's stem is its stoutest limb, and higher than any camera on foot only one that comes down from the
		// sky gets near it: left whole it lay across a player who landed behind it (drop gate 6).
		const float TrunkTo = FMath::Min(Habit.StemHeight, 430.f);
		auto DrawsInAt = [&](int32 Ring) { return bDrawsIn || (LOD == 0 && Stem.bTrunk && Stem.Points[Rings[Ring]].Z > TrunkTo); };

		// The first ring drawn with the leaves; a limb's bark runs out to a point inside its thin end.
		int32 LeafyFrom = 0;
		if (!IsShrub())
		{
			LeafyFrom = Rings.Num();
			while (LOD == 0 && !Stem.bBroken && !Stem.bRoot && LeafyFrom > 0 && Stem.Radii[Rings[LeafyFrom - 1]] < ThinWood)
			{
				--LeafyFrom;
			}
			LeafyFrom = LeafyFrom + 1 < Rings.Num() ? LeafyFrom : Rings.Num();
		}

		// A shrub's stems bow with the whole plant instead of drawing in (BowsLow).
		const float Mark = IronveilMapBroadleaves::LimbMark * (IsShrub() ? -2.f : -1.f);
		int32 Triangles = 0;
		FVector3f A;
		FVector3f B;
		SquareTo((Stem.Points[Rings[1]] - Stem.Points[Rings[0]]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector), A, B);
		const float Tile = BarkTile * Habit.BarkScale;
		const int32 Wraps = FMath::Max(1, FMath::RoundToInt(2.f * PI * Stem.Radii[FMath::Min(Last, 1)] / Tile));
		// Wood too thin for the whole width of the bark's picture wears a part of it at its true size, laid from one side of the
		// stem round both ways and meeting itself on the other: squeezed on whole, its plates were too fine to be seen and the
		// limbs read as smooth pipes. A trunk goes over to it where it has thinned to a limb.
		auto IsThin = [&Stem, Tile](float Radius) { return 2.f * PI * Radius < Tile * (Stem.bTrunk ? 0.5f : 0.8f); };
		bool bThin = IsThin(Stem.Radii[FMath::Min(Last, 1)]);
		float V = 0.f;
		int32 Sides = SidesAt(0);
		TArray<int32> Before;
		auto TangentAt = [&](int32 Ring)
		{
			const FVector3f& Low = Stem.Points[Rings[FMath::Max(Ring - 1, 0)]];
			const FVector3f& High = Stem.Points[Rings[FMath::Min(Ring + 1, Rings.Num() - 1)]];
			return (High - Low).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		};
		auto DrawRing = [&](int32 Ring, int32 Round, bool bLeafy)
		{
			TArray<int32> Now;
			if (!Mesh)
			{
				return Now;
			}
			const int32 Point = Rings[Ring];
			const FVector3f& Center = Stem.Points[Point];
			const float Radius = Stem.Radii[Point];
			const FVector3f Tangent = TangentAt(Ring);
			const float Taper = Ring + 1 < Rings.Num() ? (Stem.Radii[Rings[Ring + 1]] - Radius) / FMath::Max(FVector3f::Distance(Stem.Points[Rings[Ring + 1]], Center), 1.f) : 0.f;
			// Dark where it meets the ground and in the crotch, and in the crown's own shade inside it.
			const float Foot = Stem.bTrunk ? FMath::Lerp(0.62f, 1.f, FMath::SmoothStep(Habit.Ground - 8.f, Habit.Ground + 70.f, Center.Z)) : FMath::Lerp(0.7f, 1.f, FMath::Clamp(Ring / 2.f, 0.f, 1.f));
			const float Weathered = 1.f - Habit.DarkFoot * (1.f - FMath::SmoothStep(Habit.Ground + 6.f, Habit.Ground + 120.f, Center.Z));
			const float Shade = Foot * Weathered * FMath::Lerp(0.55f, 1.f, FMath::SmoothStep(0.08f, 0.6f, SkyAt(Center)));
			if (bLeafy)
			{
				for (int32 Corner = 0; Corner < Round; ++Corner)
				{
					const float Yaw = 2.f * PI * Corner / Round;
					const FVector3f Radial = A * FMath::Cos(Yaw) + B * FMath::Sin(Yaw);
					const int32 Vertex = Mesh->AddVertex(Center + Radial * Radius, (Radial - Tangent * Taper).GetSafeNormal(), Shaded(WoodTint, Shade, Stem.Winds[Point]), WoodSpot);
					Mesh->SetTangent(Vertex, Tangent, 1.f);
					Mesh->SetData(Vertex, FVector2f(IronveilMapBroadleaves::LimbMark, 0.f));
					Now.Add(Vertex);
				}
				const int32 First = Now[0];
				Now.Add(First);
				return Now;
			}
			// Laid both ways, the side where the two halves meet has a corner for each.
			const int32 Meet = bThin ? Round / 2 : INDEX_NONE;
			for (int32 Corner = 0; Corner <= Round + (bThin ? 1 : 0); ++Corner)
			{
				const bool bBack = bThin && Corner > Meet;
				const int32 Column = Corner - (bBack ? 1 : 0);
				const float Yaw = 2.f * PI * (Column % Round) / Round;
				const FVector3f Radial = A * FMath::Cos(Yaw) + B * FMath::Sin(Yaw);
				float Girth = Radius;
				FVector3f Normal = (Radial - Tangent * Taper).GetSafeNormal();
				FLinearColor Color = Habit.BarkTint;
				if (Stem.bTrunk && Habit.TrunkRadius > 6.f)
				{
					// Its compass angle, so the ridges meet the roots; the section's slope turns the normal with it.
					const float Compass = FMath::Atan2(Radial.Y, Radial.X);
					const float Here = TrunkRadiusAt(Compass, Radius, Center.Z);
					const float Slope = (TrunkRadiusAt(Compass + 0.15f, Radius, Center.Z) - TrunkRadiusAt(Compass - 0.15f, Radius, Center.Z)) / 0.3f;
					const float Climb = (TrunkRadiusAt(Compass, Radius, Center.Z + 10.f) - TrunkRadiusAt(Compass, Radius, Center.Z - 10.f)) / 20.f;
					const FVector3f Aside(-Radial.Y, Radial.X, 0.f);
					Girth = Here;
					Normal = (Radial - Aside * (Slope / FMath::Max(Here, 1.f)) - Tangent * (Climb + Taper)).GetSafeNormal(UE_SMALL_NUMBER, Radial);
					// Algae low down on the side away from the sun.
					const float Green = Habit.Moss * (1.f - FMath::SmoothStep(20.f, 230.f, Center.Z)) * FMath::Clamp(0.35f + 0.75f * FMath::Cos(Compass - 0.6f), 0.f, 1.f);
					Color = FMath::Lerp(Color, FLinearColor(Color.R * 0.62f, Color.G * 0.86f, Color.B * 0.42f), Green);
				}
				const float U = bThin ? (bBack ? Round - Column : Column) * (2.f * PI / Round) * Radius / Tile : static_cast<float>(Column) / Round * Wraps;
				const int32 Vertex = Mesh->AddVertex(Center + Radial * Girth, Normal, Shaded(Color, Shade, Stem.Winds[Point]), FVector2f(U, V));
				const FVector3f Across = FVector3f::CrossProduct(Tangent, Normal).GetSafeNormal();
				Mesh->SetTangent(Vertex, bBack ? -Across : Across, bBack ? 1.f : -1.f);
				if (DrawsInAt(Ring))
				{
					// Where a trunk begins to it narrows and stays, or the foot would end in an open pipe.
					const bool bStays = Ring > 0 && !DrawsInAt(Ring - 1);
					// So far along its normal it lies on the axis: the normal leans with the taper.
					Mesh->SetData(Vertex, FVector2f(Mark * (bStays ? IronveilMapBroadleaves::StaysMark : 1.f), Girth / FMath::Max(FVector3f::DotProduct(Normal, Radial), 0.5f)));
				}
				Now.Add(Vertex);
			}
			return Now;
		};
		auto Turn = [&](int32 Ring)
		{
			// Carried along the stem without twisting.
			const FVector3f Tangent = TangentAt(Ring);
			A = (A - Tangent * FVector3f::DotProduct(A, Tangent)).GetSafeNormal(UE_SMALL_NUMBER, A);
			B = FVector3f::CrossProduct(Tangent, A);
		};
		// The last ring run out to a point: a stem's end, or its bark's.
		auto Close = [&](int32 Ring, float Out, float Shade, bool bLeafy)
		{
			if (Mesh)
			{
				const int32 Point = Rings[Ring];
				const FVector3f Tangent = TangentAt(Ring);
				const int32 Tip = Mesh->AddVertex(Stem.Points[Point] + Tangent * (Stem.Radii[Point] * Out), Tangent, Shaded(bLeafy ? WoodTint : Habit.BarkTint, Shade, Stem.Winds[Point]),
					bLeafy ? WoodSpot : Mesh->GetVertices()[Before[0]].UV + FVector2f(0.f, 0.03f));
				if (bLeafy || DrawsInAt(Ring))
				{
					Mesh->SetData(Tip, FVector2f(bLeafy ? IronveilMapBroadleaves::LimbMark : Mark, 0.f));
				}
				for (int32 Column = 0; Column + 1 < Before.Num(); ++Column)
				{
					if (bThin && !bLeafy && Column == Sides / 2)
					{
						continue;
					}
					Mesh->AddTriangle(bLeafy ? LeafSection : BarkSection, Before[Column], Before[Column + 1], Tip, Tangent);
				}
			}
			Triangles += Sides;
		};
		Turn(0);
		Before = DrawRing(0, Sides, LeafyFrom == 0);
		for (int32 Ring = 1; Ring < Rings.Num(); ++Ring)
		{
			const int32 Point = Rings[Ring];
			const float Length = FVector3f::Distance(Stem.Points[Point], Stem.Points[Rings[Ring - 1]]);
			// Square texels, but thin twigs do not shrink the bark to dust.
			V += bThin ? Length / Tile : Length * Wraps / (2.f * PI * FMath::Max((Stem.Radii[Point] + Stem.Radii[Rings[Ring - 1]]) * 0.5f, 4.f));
			Turn(Ring);
			if (bTwig && Ring + 1 == Rings.Num())
			{
				break;
			}
			const bool bLeafy = Ring > LeafyFrom || LeafyFrom == 0;
			const TArray<int32> Now = DrawRing(Ring, Sides, bLeafy);
			if (Mesh)
			{
				for (int32 Column = 0; Column + 1 < Now.Num(); ++Column)
				{
					if (bThin && !bLeafy && Column == Sides / 2)
					{
						continue;
					}
					const FVector3f Facing = Mesh->GetVertices()[Now[Column]].Normal + Mesh->GetVertices()[Now[Column + 1]].Normal + Mesh->GetVertices()[Before[Column]].Normal;
					Mesh->AddQuad(bLeafy ? LeafSection : BarkSection, Before[Column], Before[Column + 1], Now[Column + 1], Now[Column], Facing);
				}
			}
			Triangles += Sides * 2;
			const int32 Next = SidesAt(Point);
			const bool bThins = !bThin && IsThin(Stem.Radii[Point]);
			if (Ring == LeafyFrom)
			{
				Before = Now;
				Close(Ring, FVector3f::Distance(Stem.Points[Rings[Ring + 1]], Stem.Points[Point]) * 0.8f / Stem.Radii[Point], 0.9f, false);
			}
			if (Ring + 1 < Rings.Num() && (Next < Sides || bThins || Ring == LeafyFrom))
			{
				Sides = FMath::Min(Next, Sides);
				bThin |= bThins;
				Before = DrawRing(Ring, Sides, bLeafy || Ring == LeafyFrom);
			}
			else
			{
				Before = Now;
			}
		}
		if (LOD < 2 || Stem.Radii[Last] > 2.f)
		{
			Close(Rings.Num() - 1, Stem.bBroken ? -0.35f : (bTwig ? 0.f : 1.6f), Stem.bBroken ? 0.5f : 0.9f, LeafyFrom < Rings.Num());
		}
		return Triangles;
	}

	/** Roots running out over the ground from the flare and down into it. */
	void FBroadleafPlan::AddRoots(FIronveilMeshBuilder& Mesh, int32 LOD) const
	{
		if (!Habit.bRootsShow)
		{
			return;
		}
		if (LOD > 1 || Stems.Num() == 0)
		{
			return;
		}
		FRandomStream Random(Habit.Seed * 23 + 9);
		for (const FVector2f& Root : RootYaws)
		{
			// Out of the ridge above it, over the ground for half a metre or so and steeply down, so a slope bares no hanging tip.
			const float Thick = Habit.TrunkRadius * 0.3f * Root.Y;
			const float Long = Habit.TrunkRadius * Random.FRandRange(1.f, 1.9f) * Root.Y;
			const float At = Habit.TrunkRadius * (1.f + Habit.Flare * 0.5f);
			const float Yaws[] = { Root.X, Root.X + Random.FRandRange(-0.25f, 0.25f), Root.X + Random.FRandRange(-0.6f, 0.6f) };
			const FVector3f Foot = Around(Yaws[0]) * At + FVector3f(0.f, 0.f, Habit.Ground);
			FStem Stem;
			Stem.Points = { Around(Yaws[0]) * (Habit.TrunkRadius * 0.6f) + FVector3f(0.f, 0.f, Habit.Ground + Thick * 2.4f), Foot + FVector3f(0.f, 0.f, Thick * 0.5f),
				Foot + Around(Yaws[1]) * (Long * 0.4f) + FVector3f(0.f, 0.f, -Thick * 0.1f), Foot + Around(Yaws[2]) * (Long * 0.75f) + FVector3f(0.f, 0.f, -Thick * 0.75f - Long * 0.08f),
				Foot + Around(Yaws[2]) * Long + FVector3f(0.f, 0.f, -Thick * 1.9f - Long * 0.25f) };
			Stem.Radii = { Thick * 1.2f, Thick * 1.35f, Thick, Thick * 0.72f, Thick * 0.5f };
			Stem.Winds = { 0.f, 0.f, 0.f, 0.f, 0.f };
			Stem.bRoot = true;
			AddBark(&Mesh, Stem, LOD);
		}
	}

	/**
	 * One corner of a branchlet, at P, Out along it (0 to 1). It is lit as part of its mass and of the crown, its own Slope on
	 * top, on whichever side of the leaf the light comes from (Facing). Own: how far its light and its colour are its own, 1
	 * near by; from afar a branchlet that stands out from its neighbours is one great leaf.
	 */
	int32 FBroadleafPlan::AddLeaf(FIronveilMeshBuilder& Mesh, const FCard& Card, const FVector3f& P, const FVector3f& Facing, const FVector3f& Slope, const FVector2f& UV, float Out, float Own) const
	{
		const FMass& Mass = Habit.Masses[Card.Mass];
		const FVector3f OfMass = ((P - Mass.Center) / Mass.Half).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f OfCrown = ((P - CrownMiddle) / CrownHalf).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f Volume = (OfMass * 0.6f + OfCrown * 0.5f + FVector3f(0.f, 0.f, 0.2f)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f Lies = FVector3f::DotProduct(Facing, Volume) < 0.f ? -Slope : Slope;
		const FVector3f Normal = (Lies.GetSafeNormal() * (0.5f * Own) + Volume * 0.7f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);

		const float Sky = SkyAt(P);
		const float Turned = FMath::Clamp(Habit.Turned + FMath::Lerp(Mass.Turn, Card.Turn, Own) + Habit.TurnByLight * (Sky - 0.55f), 0.f, 1.f);
		const FLinearColor Tint = Turned < 0.5f ? FMath::Lerp(Habit.Green, Habit.Gold, Turned * 2.f) : FMath::Lerp(Habit.Gold, Habit.Rust, Turned * 2.f - 1.f);
		const float Shade = FMath::Lerp(0.94f, Card.Light, Own) * FMath::Lerp(Habit.Deepest, 1.f, FMath::SmoothStep(0.12f, 0.8f, Sky));
		return Mesh.AddVertex(P, Normal, Shaded(Tint, Shade, Card.Wind + 0.14f * Habit.Wind * FMath::Max(Out, 0.f)), UV);
	}

	/** How far a far branchlet's light and colour are its own (AddLeaf). */
	constexpr float FarOwn = 0.55f;

	/**
	 * A branchlet from some way off (LOD 1): its two halves on a quad each, falling away to both sides of its stalk like a roof,
	 * so each takes the light its own way and nothing stands where nothing stood near by. Three twigs of it, tipped and spread
	 * apart, were flat scraps of paper from 25 m on, and the crown changed at a stroke as one came near (plant review 7).
	 */
	void FBroadleafPlan::AddHalves(FIronveilMeshBuilder& Mesh, const FCard& Card) const
	{
		constexpr float Fall = 0.35f;
		const IronveilMapPlantTextures::FCardShape& Shape = Cells[Card.Cell];
		const float Mirror = Card.bMirror ? -1.f : 1.f;
		const FVector3f Side = FVector3f::CrossProduct(Card.Facing, Card.Axis).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::RightVector);
		for (const float Half : { -1.f, 1.f })
		{
			// The box round what the outline has on this side of the stalk.
			FBox2f Bounds(ForceInit);
			for (int32 Index = 0; Index < Shape.Outline.Num(); ++Index)
			{
				const FVector2f& From = Shape.Outline[Index];
				const FVector2f& To = Shape.Outline[(Index + 1) % Shape.Outline.Num()];
				if (From.X * Half >= 0.f)
				{
					Bounds += From;
				}
				if (From.X * To.X < 0.f)
				{
					Bounds += FVector2f(0.f, FMath::Lerp(From.Y, To.Y, From.X / (From.X - To.X)));
				}
			}
			const FVector3f Across = (Side * FMath::Cos(Fall) - Card.Facing * (Half * Mirror * FMath::Sin(Fall))) * Mirror;
			const FVector3f Facing = Card.Facing * FMath::Cos(Fall) + Side * (Half * Mirror * FMath::Sin(Fall));
			auto Vertex = [&](float X, float Y)
			{
				const float FromMiddle = Y - Shape.Middle.Y;
				const FVector3f P = Card.Base + (Across * X + Card.Axis * Y - Card.Facing * (0.6f * Habit.Cup * FromMiddle * FromMiddle)) * Card.Size
					- FVector3f(0.f, 0.f, Habit.Droop * Card.Size * FMath::Square(FMath::Max(Y, 0.f)));
				const FVector3f Slope = Facing + Card.Axis * (1.2f * Habit.Cup * FromMiddle);
				const int32 Index = AddLeaf(Mesh, Card, P, Card.Facing, Slope, Shape.UV(FVector2f(X, Y)), Y, 1.f);
				Mesh.SetTangent(Index, Across, Mirror);
				Mesh.SetData(Index, FIronveilMeshBuilder::PackDirection(Slope));
				return Index;
			};
			const int32 A = Vertex(Bounds.Min.X, Bounds.Min.Y);
			const int32 B = Vertex(Bounds.Max.X, Bounds.Min.Y);
			const int32 C = Vertex(Bounds.Max.X, Bounds.Max.Y);
			const int32 D = Vertex(Bounds.Min.X, Bounds.Max.Y);
			Mesh.AddQuad(LeafSection, A, B, C, D, Facing);
		}
	}

	/** A branchlet from far off (LODs 2 and 3): one quad over the sheet's two dense sprays, which lie side by side, so two small ones for the triangles of one large one. */
	void FBroadleafPlan::AddPair(FIronveilMeshBuilder& Mesh, const FCard& Card, float Grow) const
	{
		FBox2f Shown(ForceInit);
		for (int32 Cell = 0; Cell < 2; ++Cell)
		{
			for (const FVector2f& Corner : Cells[Cell].Outline)
			{
				Shown += Cells[Cell].UV(Corner);
			}
		}
		const float Mirror = Card.bMirror ? -1.f : 1.f;
		const FVector3f Side = FVector3f::CrossProduct(Card.Facing, Card.Axis).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::RightVector);
		const FVector3f Middle = Card.Base + Card.Axis * (Cells[Card.Cell].Middle.Y * Card.Size);
		const FVector2f UVMiddle = (Shown.Min + Shown.Max) * 0.5f;
		auto Vertex = [&](float U, float V)
		{
			// Grow is the width of the whole sheet's, whose upper half the two take up.
			const FVector3f P = Middle + Side * ((U - UVMiddle.X) * Mirror * Card.Size * Grow) + Card.Axis * ((UVMiddle.Y - V) * Card.Size * Grow);
			const int32 Index = AddLeaf(Mesh, Card, P, Card.Facing, Card.Facing, FVector2f(U, V), V == Shown.Min.Y ? 1.f : 0.f, FarOwn);
			Mesh.SetTangent(Index, Side * Mirror, Mirror);
			Mesh.SetData(Index, FIronveilMeshBuilder::PackDirection(Card.Facing));
			return Index;
		};
		const int32 A = Vertex(Shown.Min.X, Shown.Max.Y);
		const int32 B = Vertex(Shown.Max.X, Shown.Max.Y);
		const int32 C = Vertex(Shown.Max.X, Shown.Min.Y);
		const int32 D = Vertex(Shown.Min.X, Shown.Min.Y);
		Mesh.AddQuad(LeafSection, A, B, C, D, Card.Facing);
	}

	/** A branchlet cut to its painting's outline and bent like a shallow umbrella; its bounding quad alone for the far LODs. */
	void FBroadleafPlan::AddLeaves(FIronveilMeshBuilder& Mesh, const FCard& Card, float Grow, int32 LOD) const
	{
		const IronveilMapPlantTextures::FCardShape& Shape = Cells[Card.Cell];
		const float Size = Card.Size * Grow;
		const float Mirror = Card.bMirror ? -1.f : 1.f;
		const FVector3f Side = FVector3f::CrossProduct(Card.Facing, Card.Axis).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::RightVector);
		// Grown about its middle, so the crown keeps its outline.
		const FVector3f Base = Card.Base + Card.Axis * (Shape.Middle.Y * Card.Size * (1.f - Grow));
		auto Vertex = [&](const FVector2f& Local)
		{
			const float FromMiddle = Local.Y - Shape.Middle.Y;
			const float Bend = LOD < 2 ? Habit.Cup * (Local.X * Local.X + 0.6f * FromMiddle * FromMiddle) : 0.f;
			const FVector3f P = Base + Side * (Local.X * Mirror * Size) + Card.Axis * (Local.Y * Size) - Card.Facing * (Bend * Size)
				- FVector3f(0.f, 0.f, Habit.Droop * Size * FMath::Max(Local.Y, 0.f) * FMath::Max(Local.Y, 0.f));
			const FVector3f Slope = Card.Facing + Side * (2.f * Habit.Cup * Local.X * Mirror) + Card.Axis * (1.2f * Habit.Cup * FromMiddle);
			const int32 Index = AddLeaf(Mesh, Card, P, Card.Facing, Slope, Shape.UV(Local), Local.Y, 1.f);
			// Along the painting's right, for its normal map.
			Mesh.SetTangent(Index, Side * Mirror, Mirror);
			// Which way the leaf lies here, for its fade when the eye sees it edge-on (MakeLeavesMaterial).
			Mesh.SetData(Index, FIronveilMeshBuilder::PackDirection(LOD < 2 ? Slope : Card.Facing));
			return Index;
		};
		if (LOD >= 2)
		{
			FBox2f Bounds(ForceInit);
			for (const FVector2f& Corner : Shape.Outline)
			{
				Bounds += Corner;
			}
			const int32 A = Vertex(Bounds.Min);
			const int32 B = Vertex(FVector2f(Bounds.Max.X, Bounds.Min.Y));
			const int32 C = Vertex(Bounds.Max);
			const int32 D = Vertex(FVector2f(Bounds.Min.X, Bounds.Max.Y));
			Mesh.AddQuad(LeafSection, A, B, C, D, Card.Facing);
			return;
		}
		TArray<int32> Rim;
		for (const FVector2f& Corner : Shape.Outline)
		{
			Rim.Add(Vertex(Corner));
		}
		if (LOD == 1)
		{
			// Its middle's bulge is no longer seen: the outline alone, still bent.
			for (int32 Index = 1; Index + 1 < Rim.Num(); ++Index)
			{
				Mesh.AddTriangle(LeafSection, Rim[0], Rim[Index], Rim[Index + 1], Card.Facing);
			}
			return;
		}
		const int32 Middle = Vertex(Shape.Middle);
		for (int32 Index = 0; Index < Rim.Num(); ++Index)
		{
			Mesh.AddTriangle(LeafSection, Middle, Rim[Index], Rim[(Index + 1) % Rim.Num()], Card.Facing);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The species.

	namespace
	{
		/** Leaf masses set round the crown's axis in tiers, each a little off its place, some left out. */
		struct FTiers
		{
			FHabit& Habit;
			FRandomStream Random;
			float Yaw = 0.f;
			/** The crown drawn to one side as it rises: wind, or a neighbour's shade (cm at the top). */
			FVector3f Drawn = FVector3f::ZeroVector;
			float Top = 1100.f;
			/** How unevenly the masses are set and sized (1 the usual; less closes the gaps a broad crown shows). */
			float Loose = 1.f;
			/** No mass farther out than this share of its tier's distance: one thrown past the rest stands off as a ball on a twig. */
			float Farthest = 1.2f;

			FTiers(FHabit& InHabit, float InTop, float Side)
				: Habit(InHabit), Random(InHabit.Seed), Top(InTop)
			{
				Yaw = Random.FRandRange(0.f, 2.f * PI);
				Drawn = Around(Random.FRandRange(0.f, 2.f * PI)) * Side;
			}

			void Tier(float Height, float Out, int32 Count, const FVector3f& Half, float Missing = 0.f, float Bare = 0.f)
			{
				Yaw += GoldenTurn * 0.5f;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const float Turn = Yaw + (Index + Random.FRandRange(-0.22f, 0.22f) * Loose) * 2.f * PI / Count;
					const float Size = 1.f + (static_cast<float>(Random.FRandRange(0.78f, 1.18f)) - 1.f) * Loose;
					const float Far = Out * FMath::Min(1.f + (static_cast<float>(Random.FRandRange(0.8f, 1.2f)) - 1.f) * Loose, Farthest);
					const float Up = Height + Random.FRandRange(-0.45f, 0.45f) * Half.Z;
					const float Warm = Random.FRandRange(-1.f, 1.f);
					const bool bMissing = Random.FRand() < Missing;
					const bool bBare = Random.FRand() < Bare;
					if (bMissing)
					{
						continue;
					}
					FMass Mass;
					Mass.Center = Around(Turn) * Far + Drawn * FMath::Square(Up / Top) + FVector3f(0.f, 0.f, Up);
					Mass.Half = Half * Size;
					Mass.bBare = bBare;
					Mass.Turn = Warm * Habit.TurnByChance * 1.3f;
					Habit.Masses.Add(Mass);
				}
			}
		};

		/** The spreading oak: a short stout trunk, heavy crooked limbs reaching out nearly level, a broad crown of many domes. */
		FHabit Oak(int32 Seed, float Size, float Wide)
		{
			FHabit Habit;
			Habit.Seed = Seed;
			Habit.TurnByChance = 0.14f;
			Habit.StemHeight = 390.f * Size;
			Habit.TrunkRadius = 31.f * Size;
			Habit.Lean = 26.f;
			Habit.Sinuous = 6.f;
			Habit.LimbFrom = 300.f;
			Habit.LimbBow = 0.06f;
			Habit.LimbClimb = 0.36f;
			FTiers Crown(Habit, 1150.f * Size, 70.f);
			Crown.Loose = 0.7f;
			Crown.Tier(415.f * Size, 420.f * Size * Wide, 6, FVector3f(180.f, 180.f, 92.f) * Size);
			Crown.Tier(640.f * Size, 130.f * Size * Wide, 2, FVector3f(165.f, 165.f, 110.f) * Size);
			Crown.Tier(590.f * Size, 390.f * Size * Wide, 6, FVector3f(180.f, 180.f, 118.f) * Size);
			Crown.Tier(790.f * Size, 270.f * Size * Wide, 5, FVector3f(172.f, 172.f, 120.f) * Size);
			Crown.Tier(965.f * Size, 120.f * Size * Wide, 3, FVector3f(165.f, 165.f, 112.f) * Size);
			Habit.Fill = 3.2f;
			Habit.Reach = 44.f;
			Habit.Straight = 0.35f;
			Habit.Wander = 0.4f;
			Habit.Rise = 0.1f;
			Habit.Pipe = 2.35f;
			Habit.Flare = 0.85f;
			Habit.FlareHeight = 110.f;
			Habit.Flute = 0.1f;
			Habit.Roots = 7;
			Habit.Burrs = 6;
			Habit.Stubs = 7;
			Habit.Leaf = FVector2f(108.f, 142.f);
			Habit.Lift = 0.22f;
			Habit.Facing = FVector2f(0.3f, 1.f);
			Habit.Roll = 0.75f;
			Habit.Green = FLinearColor(0.6f, 0.86f, 0.9f);
			Habit.Gold = FLinearColor(0.98f, 0.86f, 0.78f);
			Habit.Rust = FLinearColor(1.f, 0.62f, 0.52f);
			Habit.Turned = 0.42f;
			Habit.BarkTint = FLinearColor(0.62f, 0.57f, 0.5f);
			Habit.Cards = 540;
			Habit.Coarse = 1.8f;
			Habit.TurnByLight = 0.7f;
			return Habit;
		}

		/** What the limbs of a tree seen from right under it need: side branches where they run bare, elbows, swellings at the forks. */
		void Gnarl(FHabit& Habit, float ShootEvery, float Crook, float Knobbly)
		{
			Habit.ShootEvery = ShootEvery;
			Habit.Crook = Crook;
			Habit.Knobbly = Knobbly;
		}

		/** The great oak standing alone: half as wide again as the others, its crown closed over its limbs on every side. */
		FHabit GreatOak(int32 Seed)
		{
			constexpr float Size = 1.06f;
			// Its tiers set as wide as their farthest masses used to be thrown, so it is no narrower for keeping these in.
			constexpr float Wide = 1.02f;
			FHabit Habit = Oak(Seed, Size, 1.f);
			Habit.Masses.Reset();
			FTiers Crown(Habit, 1150.f * Size, 40.f);
			Crown.Loose = 0.3f;
			Crown.Farthest = 1.f;
			Crown.Tier(425.f, 440.f * Wide, 8, FVector3f(190.f, 190.f, 102.f));
			Crown.Tier(480.f, 215.f * Wide, 4, FVector3f(175.f, 175.f, 92.f));
			Crown.Tier(620.f, 420.f * Wide, 8, FVector3f(195.f, 195.f, 125.f));
			Crown.Tier(670.f, 150.f * Wide, 3, FVector3f(180.f, 180.f, 118.f));
			Crown.Tier(810.f, 300.f * Wide, 7, FVector3f(188.f, 188.f, 128.f));
			Crown.Tier(975.f, 130.f * Wide, 4, FVector3f(180.f, 180.f, 112.f));
			Habit.Fill = 2.4f;
			Habit.Reach = 52.f;
			Habit.Leaf = FVector2f(124.f, 160.f);
			Habit.Cards = 520;
			Habit.Coarse = 2.4f;
			Habit.Turned = 0.5f;
			Habit.BarkBudget[0] = 5700;
			Habit.BarkBudget[1] = 1250;
			Gnarl(Habit, 120.f, 5.f, 0.1f);
			return Habit;
		}

		/** The upright maple: a clean trunk running on as a leader, limbs climbing off it, a tall egg of layered sprays. */
		FHabit Maple(int32 Seed, float Size, float Wide, float Farthest = 1.2f)
		{
			FHabit Habit;
			Habit.Seed = Seed;
			Habit.StemHeight = 640.f * Size;
			Habit.TrunkRadius = 21.f * Size;
			Habit.Lean = 30.f;
			Habit.Sinuous = 6.f;
			Habit.LimbFrom = 300.f;
			Habit.LimbBow = 0.04f;
			Habit.LimbClimb = 0.5f;
			FTiers Crown(Habit, 1200.f * Size, 85.f);
			Crown.Farthest = Farthest;
			Crown.Tier(400.f * Size, 225.f * Size * Wide, 4, FVector3f(156.f, 156.f, 84.f) * Size);
			Crown.Tier(545.f * Size, 265.f * Size * Wide, 6, FVector3f(154.f, 154.f, 92.f) * Size);
			Crown.Tier(720.f * Size, 235.f * Size * Wide, 6, FVector3f(150.f, 150.f, 96.f) * Size);
			Crown.Tier(890.f * Size, 160.f * Size * Wide, 4, FVector3f(138.f, 138.f, 95.f) * Size);
			Crown.Tier(1055.f * Size, 55.f * Size * Wide, 2, FVector3f(118.f, 118.f, 100.f) * Size);
			Habit.Fill = 4.4f;
			Habit.Reach = 34.f;
			Habit.Straight = 0.6f;
			Habit.Wander = 0.2f;
			Habit.Rise = 0.16f;
			Habit.Flare = 0.7f;
			Habit.FlareHeight = 90.f;
			Habit.Flute = 0.13f;
			Habit.Burrs = 4;
			Habit.Stubs = 5;
			Habit.Leaf = FVector2f(98.f, 130.f);
			// Its sprays lie in layers, level or falling a little outward, the lower ones tipped so their leaves show from the ground.
			Habit.Lift = 0.1f;
			Habit.FaceBelow = 0.85f;
			Habit.FaceRound = 1.1f;
			Habit.Deepest = 0.64f;
			Habit.Facing = FVector2f(0.3f, 0.95f);
			Habit.Roll = 0.6f;
			Habit.Droop = 0.2f;
			Habit.Green = FLinearColor(0.4f, 0.82f, 0.9f);
			Habit.Gold = FLinearColor(0.95f, 0.88f, 0.85f);
			Habit.Rust = FLinearColor(0.95f, 0.46f, 0.52f);
			Habit.Turned = 0.58f;
			Habit.TurnByLight = 0.8f;
			Habit.BarkTint = FLinearColor(0.64f, 0.59f, 0.52f);
			Habit.BarkScale = 1.7f;
			Habit.Cards = 520;
			Habit.TurnByChance = 0.18f;
			return Habit;
		}

		/** The birch: a slim white trunk to the top, thin branches climbing off it and hanging at their ends. */
		FHabit Birch(int32 Seed, float Size)
		{
			FHabit Habit;
			Habit.Seed = Seed;
			Habit.StemHeight = 1000.f * Size;
			Habit.TrunkRadius = 10.5f * Size;
			Habit.Lean = 14.f;
			Habit.Sinuous = 6.f;
			Habit.LimbFrom = 300.f;
			Habit.LimbBow = 0.03f;
			Habit.LimbClimb = 0.28f;
			// One leader to the top: a side limb that took the upper leaves over climbed bare outside the crown.
			Habit.OffLimb = 260.f;
			Habit.Step = 18.f;
			// Not drawn to one side: it is so slim that its leader then climbed bare beside its leaves.
			FTiers Crown(Habit, 1120.f * Size, 0.f);
			for (int32 Tier = 0; Tier < 8; ++Tier)
			{
				const float T = Tier / 7.f;
				Crown.Tier(FMath::Lerp(415.f, 1040.f, T) * Size, FMath::Lerp(150.f, 34.f, FMath::Pow(T, 1.3f)) * Size, Tier < 5 ? 4 : 3,
					FVector3f(72.f, 72.f, 78.f) * 1.12f * Size);
			}
			// One tuft on the leader itself: without it the top was a notch, two tufts with the bare tip between them (2026-12-28).
			Crown.Tier(1070.f * Size, 0.f, 1, FVector3f(56.f, 56.f, 66.f) * Size);
			Habit.Fill = 8.f;
			Habit.Reach = 27.f;
			Habit.Straight = 0.7f;
			Habit.Wander = 0.16f;
			Habit.Rise = -0.12f;
			Habit.TipUp = 0.f;
			Habit.Pipe = 2.1f;
			Habit.Flare = 0.55f;
			// It swells into the ground with no roots lying on top of it: on a white tree they were toes, and sunk deep enough to hide
			// them the trunk met the grass like a pipe (2026-12-25). Nor stubs, which stood out of it as white tubes.
			Habit.FlareHeight = 85.f;
			Habit.Flute = 0.03f;
			Habit.Roots = 5;
			Habit.bRootsShow = false;
			Habit.Burrs = 2;
			Habit.Stubs = 0;
			Habit.Leaf = FVector2f(78.f, 112.f);
			Habit.Back = 0.2f;
			Habit.Lift = -0.75f;
			Habit.Outward = 0.15f;
			Habit.Facing = FVector2f(0.5f, 1.f);
			Habit.Droop = 0.22f;
			Habit.ThinTo = 860.f * Size;
			Habit.Cards = 400;
			// Deep gold, not lemon: the sky lights both faces of a leaf and the map's grade lifts them again, so against the sky a
			// lighter one came out pale and flat, like cut paper (2026-12-28).
			Habit.Green = FLinearColor(0.47f, 0.74f, 0.765f);
			Habit.Gold = FLinearColor(0.84f, 0.81f, 0.71f);
			Habit.Rust = FLinearColor(0.92f, 0.7f, 0.62f);
			Habit.Turned = 0.48f;
			Habit.Deepest = 0.62f;
			Habit.BarkTint = FLinearColor(0.86f, 0.85f, 0.82f);
			Habit.Moss = 0.25f;
			Habit.DarkFoot = 0.72f;
			// Enough for the twig of every spray: cut to fit, a spray hung in the air by itself.
			Habit.BarkBudget[0] = 3300;
			Habit.BarkBudget[1] = 700;
			Habit.BarkBudget[2] = 220;
			// Slim as it is, far off its few sprays stood apart as loose yellow scraps: larger ones than the other trees', and more
			// of them last. Their own tufts, with sky between, keep them from reading as single giant leaves.
			Habit.CardGrow[2] = 2.f;
			Habit.CardShare[3] = 0.36f;
			Habit.CardGrow[3] = 2.6f;
			Habit.LeafFrom = 310.f;
			return Habit;
		}

		/** The thorn, the hedge's small tree: a twisted trunk, browsed bare as high as cattle reach, forking into a dense, flat-topped tangle over a player's head. */
		FHabit Thorn(int32 Seed, float Size)
		{
			FHabit Habit;
			Habit.Seed = Seed;
			Habit.StemHeight = 305.f * Size;
			Habit.TrunkRadius = 12.5f * Size;
			Habit.Lean = 20.f;
			Habit.Sinuous = 4.f;
			Habit.LimbFrom = 225.f;
			Habit.LimbBow = 0.035f;
			Habit.LimbClimb = 0.3f;
			Habit.Step = 15.f;
			FTiers Crown(Habit, 635.f * Size, 60.f);
			// Held in on both counts: a low crown of few masses, and one thrown past the rest stood off it as a flag on a bare twig.
			Crown.Farthest = 1.05f;
			Crown.Loose = 0.5f;
			Crown.Tier(350.f * Size, 170.f * Size, 5, FVector3f(82.f, 82.f, 48.f) * Size);
			Crown.Tier(395.f * Size, 62.f * Size, 3, FVector3f(80.f, 80.f, 50.f) * Size);
			Crown.Tier(440.f * Size, 150.f * Size, 5, FVector3f(84.f, 84.f, 54.f) * Size);
			Crown.Tier(530.f * Size, 62.f * Size, 3, FVector3f(82.f, 82.f, 54.f) * Size);
			Habit.Fill = 14.f;
			Habit.Reach = 21.f;
			Habit.Straight = 0.4f;
			Habit.Wander = 0.4f;
			Habit.Pipe = 2.2f;
			Habit.Flare = 0.6f;
			Habit.FlareHeight = 50.f;
			Habit.Flute = 0.2f;
			Habit.Roots = 5;
			Habit.Burrs = 4;
			Habit.Stubs = 6;
			Habit.Leaf = FVector2f(56.f, 78.f);
			Habit.Cards = 360;
			Habit.Spacing = 46.f;
			Habit.LeafFrom = 275.f;
			Habit.Facing = FVector2f(0.3f, 1.f);
			Habit.Roll = 0.9f;
			Habit.Green = FLinearColor(0.72f, 0.95f, 0.95f);
			Habit.Gold = FLinearColor(1.f, 0.85f, 0.75f);
			Habit.Rust = FLinearColor(1.f, 0.55f, 0.45f);
			Habit.Turned = 0.5f;
			Habit.BarkTint = FLinearColor(0.78f, 0.7f, 0.6f);
			Habit.BarkBudget[0] = 2700;
			Habit.BarkBudget[1] = 700;
			Habit.BarkBudget[2] = 240;
			return Habit;
		}

		/** The old ash: a great fluted and burred trunk, long limbs climbing off it, an open crown of light yellow leaf. */
		FHabit Ash(int32 Seed, float Size)
		{
			FHabit Habit = Maple(Seed, Size, 1.f);
			Habit.Masses.Reset();
			Habit.StemHeight = 800.f * Size;
			Habit.TrunkRadius = 29.f * Size;
			Habit.Lean = 58.f;
			Habit.Sinuous = 5.f;
			Habit.LimbBow = 0.035f;
			Habit.LimbClimb = 0.4f;
			FTiers Crown(Habit, 1150.f * Size, 90.f);
			Crown.Loose = 0.8f;
			Crown.Tier(430.f * Size, 270.f * Size, 5, FVector3f(145.f, 145.f, 85.f) * Size);
			Crown.Tier(600.f * Size, 300.f * Size, 6, FVector3f(148.f, 148.f, 98.f) * Size);
			Crown.Tier(640.f * Size, 95.f * Size, 2, FVector3f(135.f, 135.f, 95.f) * Size);
			Crown.Tier(800.f * Size, 235.f * Size, 5, FVector3f(142.f, 142.f, 105.f) * Size);
			Crown.Tier(985.f * Size, 115.f * Size, 3, FVector3f(130.f, 130.f, 112.f) * Size);
			Habit.Fill = 5.f;
			Habit.Thin = 0.2f;
			Habit.Leaf = FVector2f(104.f, 138.f);
			Gnarl(Habit, 100.f, 6.f, 0.1f);
			Habit.Coarse = 1.4f;
			Habit.Flute = 0.2f;
			Habit.Flare = 0.9f;
			Habit.Burrs = 9;
			Habit.Stubs = 12;
			Habit.Cards = 480;
			Habit.Green = FLinearColor(0.55f, 0.9f, 0.9f);
			Habit.Gold = FLinearColor(0.95f, 0.92f, 0.8f);
			Habit.Rust = FLinearColor(0.95f, 0.72f, 0.6f);
			Habit.Turned = 0.5f;
			Habit.BarkTint = FLinearColor(0.6f, 0.58f, 0.54f);
			Habit.BarkScale = 1.f;
			Habit.BarkBudget[0] = 6000;
			Habit.BarkBudget[1] = 1300;
			Habit.Reach = 32.f;
			return Habit;
		}

		/** What every shrub shares: many thin stems from the ground, no sway (players brush through them), leaves just off the ground. */
		FHabit Shrub(int32 Seed)
		{
			FHabit Habit;
			Habit.Seed = Seed;
			Habit.Ground = 0.f;
			Habit.Step = 9.f;
			Habit.LimbFrom = 6.f;
			Habit.Roots = 0;
			Habit.Burrs = 0;
			Habit.Stubs = 0;
			Habit.Flare = 0.f;
			Habit.Flute = 0.f;
			Habit.Moss = 0.f;
			Habit.Wind = 0.f;
			// Straight out of the ground for its leaves, and thin at the tip: a stem that climbed first and came down again into the
			// low masses stood out of the bush as a bare hoop with a cut end.
			Habit.LimbClimb = 0.12f;
			Habit.OffLimb = 160.f;
			Habit.Steepest = 0.f;
			Habit.LimbBow = 0.03f;
			Habit.Twig = 0.17f;
			Habit.LeafFrom = 14.f;
			Habit.Sinuous = 3.f;
			Habit.Pipe = 2.f;
			Habit.BarkTint = FLinearColor(0.55f, 0.5f, 0.45f);
			Habit.Deepest = 0.62f;
			Habit.BarkBudget[0] = 620;
			Habit.BarkBudget[1] = 180;
			Habit.BarkBudget[2] = 40;
			Habit.CardShare[1] = 0.5f;
			Habit.CardShare[2] = 0.5f;
			Habit.CardGrow[1] = 1.3f;
			Habit.CardGrow[2] = 1.35f;
			// Low as a bush is, a tree's few and large sprays made it three or four giant leaves.
			Habit.CardShare[3] = 0.22f;
			Habit.CardGrow[3] = 2.f;
			return Habit;
		}

		/** A shrub's leaves: olive with a little gold on top, or turned to rust. */
		void Colour(FHabit& Habit, bool bRust)
		{
			Habit.Green = FLinearColor(0.6f, 0.76f, 0.64f);
			Habit.Gold = FLinearColor(0.78f, 0.62f, 0.54f);
			Habit.Rust = FLinearColor(0.78f, 0.4f, 0.38f);
			Habit.Turned = bRust ? 0.78f : 0.1f;
			Habit.TurnByLight = bRust ? 0.6f : 0.4f;
		}

		/** One plume of leaves up a stem that leans out: from a little over the ground to its top, narrower toward it. */
		void Plume(FHabit& Habit, float Yaw, float Out, float Top, float Wide, int32 Masses, float From = 0.4f)
		{
			for (int32 Index = 0; Index < Masses; ++Index)
			{
				const float T = FMath::Lerp(From, 0.9f, Masses > 1 ? static_cast<float>(Index) / (Masses - 1) : 1.f);
				const float Half = Wide * FMath::Lerp(1.12f, 0.8f, T);
				FMass Mass;
				Mass.Center = Around(Yaw + 0.35f * FMath::Sin(Index * 2.4f + Yaw)) * (Out * FMath::Pow(T, 1.3f)) + FVector3f(0.f, 0.f, Top * T);
				Mass.Half = FVector3f(Half, Half, FMath::Max(Top * 0.5f / Masses, Wide * 0.6f));
				Mass.Turn = 0.16f * FMath::Sin(Yaw * 3.f + Index);
				Habit.Masses.Add(Mass);
			}
		}

		/** One clump of leaves where it is put. */
		void Clump(FHabit& Habit, float X, float Y, float Z, float Wide, float High, float Turn = 0.f)
		{
			FMass Mass;
			Mass.Center = FVector3f(X, Y, Z);
			Mass.Half = FVector3f(Wide, Wide, High);
			Mass.Turn = Turn;
			Habit.Masses.Add(Mass);
		}

		/** A low spreading mound, knee to thigh high: many thin stems lying outward, dense small leaves. */
		FHabit Mound(int32 Seed, bool bRust)
		{
			FHabit Habit = Shrub(Seed);
			Habit.Stems = 6;
			Habit.StemLean = 22.f;
			Habit.StemHeight = 20.f;
			Habit.TrunkRadius = 1.3f;
			Habit.Step = 7.f;
			if (bRust)
			{
				// Three tufts of one root, each its own height, with the ground showing between them.
				Clump(Habit, 22.f, 8.f, 33.f, 22.f, 14.f);
				Clump(Habit, 28.f, 14.f, 50.f, 16.f, 13.f, 0.12f);
				Clump(Habit, -12.f, 20.f, 28.f, 23.f, 12.f, -0.1f);
				Clump(Habit, -26.f, 28.f, 31.f, 20.f, 11.f);
				Clump(Habit, -8.f, -20.f, 33.f, 22.f, 13.f, 0.1f);
				Clump(Habit, 2.f, -34.f, 38.f, 21.f, 12.f);
			}
			else
			{
				// Creeping downhill: thigh high on one side, running out along the ground on the other.
				Clump(Habit, -24.f, 4.f, 44.f, 23.f, 16.f);
				Clump(Habit, -34.f, -16.f, 30.f, 21.f, 13.f, -0.1f);
				Clump(Habit, -12.f, 24.f, 32.f, 22.f, 13.f);
				Clump(Habit, 10.f, -8.f, 32.f, 22.f, 12.f, 0.08f);
				Clump(Habit, 34.f, 14.f, 25.f, 22.f, 9.f);
				Clump(Habit, 38.f, -22.f, 24.f, 20.f, 8.f, 0.1f);
				Clump(Habit, 62.f, -4.f, 23.f, 18.f, 7.f);
			}
			Habit.Fill = 760.f;
			Habit.Reach = 7.f;
			Habit.Leaf = FVector2f(27.f, 37.f);
			// The three tufts closer set, or the smallest one is left without leaves farther off.
			Habit.Cards = bRust ? 52 : 46;
			Habit.Spacing = bRust ? 12.f : 18.f;
			Habit.LeafFrom = 14.f;
			Habit.BarkBudget[0] = 320;
			Colour(Habit, bRust);
			return Habit;
		}

		/** An upright vase of many stems, over head height at its tallest, open at its foot. */
		FHabit Vase(int32 Seed, bool bRust)
		{
			FHabit Habit = Shrub(Seed);
			Habit.Stems = 8;
			Habit.StemLean = 36.f;
			Habit.StemHeight = 88.f;
			Habit.TrunkRadius = 1.9f;
			Habit.Step = 10.f;
			Habit.LimbFrom = 30.f;
			if (bRust)
			{
				// A fan the light has pulled one way: its tallest stems on one side, falling to waist height on the other.
				Plume(Habit, 0.2f, 40.f, 172.f, 25.f, 4);
				Plume(Habit, 1.2f, 54.f, 142.f, 25.f, 3);
				Plume(Habit, -0.9f, 56.f, 126.f, 25.f, 3);
				Plume(Habit, 2.4f, 54.f, 96.f, 25.f, 2, 0.5f);
				Plume(Habit, -2.3f, 56.f, 84.f, 24.f, 2, 0.5f);
			}
			else
			{
				// Upright rods, each with a plume of its own height, the sky between their tops.
				Plume(Habit, 0.4f, 34.f, 176.f, 23.f, 4);
				Plume(Habit, 1.9f, 48.f, 140.f, 23.f, 3);
				Plume(Habit, 3.2f, 42.f, 160.f, 22.f, 4);
				Plume(Habit, 4.3f, 56.f, 114.f, 24.f, 2, 0.5f);
				Plume(Habit, 5.4f, 52.f, 130.f, 22.f, 3);
			}
			Habit.Fill = 175.f;
			Habit.Reach = 10.5f;
			Habit.Rise = 0.4f;
			Habit.Leaf = FVector2f(37.f, 53.f);
			Habit.Cards = 104;
			Habit.Spacing = 28.f;
			Habit.Lift = 0.45f;
			Habit.LeafFrom = 28.f;
			Colour(Habit, bRust);
			return Habit;
		}

		/** A rounded thorn bush, waist to chest high, ragged, with arching stems out of it. */
		FHabit Bramble(int32 Seed, bool bRust)
		{
			FHabit Habit = Shrub(Seed);
			Habit.Stems = 5;
			Habit.StemLean = 18.f;
			Habit.StemHeight = 44.f;
			Habit.TrunkRadius = 2.f;
			Habit.LimbFrom = 15.f;
			if (bRust)
			{
				// Storeys: flat shelves of leaf one over the other, stems showing between them, wider than it is high.
				Clump(Habit, 36.f, 8.f, 46.f, 28.f, 10.f, -0.1f);
				Clump(Habit, -24.f, 36.f, 40.f, 27.f, 9.f);
				Clump(Habit, -40.f, -34.f, 42.f, 27.f, 9.f, 0.1f);
				Clump(Habit, 10.f, -48.f, 52.f, 25.f, 9.f);
				Clump(Habit, 20.f, 30.f, 74.f, 28.f, 9.f, 0.1f);
				Clump(Habit, 52.f, 32.f, 70.f, 22.f, 8.f);
				Clump(Habit, -30.f, 2.f, 80.f, 29.f, 9.f);
				Clump(Habit, 14.f, -26.f, 88.f, 25.f, 9.f, 0.14f);
				Clump(Habit, -8.f, 12.f, 108.f, 22.f, 9.f);
			}
			else
			{
				// Two domes grown into one another, the second no higher than the first one's shoulder.
				Clump(Habit, -28.f, -6.f, 92.f, 30.f, 22.f);
				Clump(Habit, -50.f, 12.f, 66.f, 28.f, 21.f, -0.1f);
				Clump(Habit, -14.f, 28.f, 64.f, 28.f, 21.f);
				Clump(Habit, -30.f, -34.f, 60.f, 28.f, 21.f, 0.1f);
				Clump(Habit, -44.f, 2.f, 36.f, 27.f, 16.f);
				Clump(Habit, 6.f, -8.f, 44.f, 26.f, 18.f);
				Clump(Habit, 46.f, 14.f, 50.f, 26.f, 17.f, 0.12f);
				Clump(Habit, 60.f, -14.f, 34.f, 25.f, 14.f);
				Clump(Habit, 34.f, 40.f, 32.f, 24.f, 13.f);
			}
			Habit.Fill = 300.f;
			Habit.Reach = 9.f;
			Habit.Wander = 0.5f;
			Habit.Leaf = FVector2f(33.f, 46.f);
			Habit.Cards = 94;
			Habit.Spacing = 22.f;
			Habit.LeafFrom = 15.f;
			Habit.BarkBudget[0] = 460;
			Colour(Habit, bRust);
			return Habit;
		}

		/** A bush with most of its leaves down: a dozen thin dark stems fanning up from one stool, fine twigs, a few leaves still hanging. */
		FHabit BareBush(int32 Seed)
		{
			FHabit Habit = Shrub(Seed);
			FRandomStream Random(Seed * 7 + 3);
			constexpr int32 Stems = 11;
			for (int32 Index = 0; Index < Stems; ++Index)
			{
				const float Yaw = Index * GoldenTurn + Random.FRandRange(-0.3f, 0.3f);
				const float Top = Random.FRandRange(72.f, 126.f);
				const float Out = Random.FRandRange(18.f, 66.f) * (1.25f - 0.4f * Top / 126.f);
				const FVector3f Foot = Around(Yaw) * Random.FRandRange(3.f, 11.f);
				const FVector3f Aside = Around(Yaw + 1.57f) * Random.FRandRange(-9.f, 9.f);
				const float Phase = Random.FRandRange(0.f, 2.f * PI);
				TArray<FVector3f> Cane;
				constexpr int32 Points = 13;
				for (int32 Point = 0; Point <= Points; ++Point)
				{
					const float T = static_cast<float>(Point) / Points;
					Cane.Add(Foot + Around(Yaw) * (Out * FMath::Pow(T, 1.35f)) + Aside * FMath::Sin(T * 5.f + Phase) + FVector3f(0.f, 0.f, FMath::Lerp(-10.f, Top, T)));
				}
				for (const float T : { 0.5f, 0.78f, 1.f })
				{
					FMass Mass;
					Mass.Center = Cane[FMath::RoundToInt(T * Points)];
					Mass.Half = FVector3f(21.f, 21.f, 17.f);
					// The last leaves hang on low down and inside, out of the wind.
					Mass.bBare = T > 0.6f || Index % 3 > 0;
					Mass.Turn = Random.FRandRange(-0.12f, 0.12f);
					Habit.Masses.Add(Mass);
				}
				Habit.Canes.Add(MoveTemp(Cane));
			}
			Habit.bEndInLeaves = false;
			Habit.Steepest = -1.f;
			Habit.TrunkRadius = 1.25f;
			Habit.LimbFrom = 22.f;
			Habit.Fill = 95.f;
			Habit.Reach = 13.f;
			Habit.Rise = 0.5f;
			Habit.Straight = 0.8f;
			Habit.Wander = 0.3f;
			Habit.Leaf = FVector2f(38.f, 56.f);
			Habit.Cards = 72;
			Habit.Spacing = 34.f;
			Habit.Lift = 0.4f;
			Habit.Thin = 1.f;
			Habit.LeafFrom = 22.f;
			Habit.BarkTint = FLinearColor(0.42f, 0.33f, 0.28f);
			Habit.Coarse = 2.5f;
			Habit.BarkBudget[0] = 380;
			Habit.BarkBudget[1] = 150;
			// Every stem and every leaf from far off as well: with half of them, and those gone in the mips, it faded in out of nothing on
			// the lawn as one ran toward it (plant review 7).
			Habit.BarkBudget[2] = 100;
			Habit.BarkBudget[3] = 40;
			Habit.bSprigs = true;
			Habit.CardShare[1] = 1.f;
			Habit.CardGrow[1] = 1.25f;
			Habit.CardShare[2] = 1.f;
			Habit.CardShare[3] = 0.7f;
			Habit.Green = FLinearColor(0.7f, 0.72f, 0.6f);
			Habit.Gold = FLinearColor(0.9f, 0.72f, 0.58f);
			Habit.Rust = FLinearColor(0.85f, 0.5f, 0.42f);
			Habit.Turned = 0.55f;
			return Habit;
		}

		/** A bramble: long canes that arch over and come down to root at their tips, small dark leaves along them, crimson in the light. */
		FHabit LowBramble(int32 Seed)
		{
			FHabit Habit = Shrub(Seed);
			FRandomStream Random(Seed * 13 + 5);
			constexpr int32 Stems = 7;
			for (int32 Index = 0; Index < Stems; ++Index)
			{
				const float Yaw = Index * 2.f * PI / Stems + Random.FRandRange(-0.25f, 0.25f);
				const float Out = Random.FRandRange(46.f, 90.f);
				const float High = Random.FRandRange(22.f, 40.f);
				const float Swing = Random.FRandRange(-0.5f, 0.5f);
				const FVector3f Foot = Around(Yaw + 1.f) * Random.FRandRange(2.f, 16.f);
				TArray<FVector3f> Cane;
				constexpr int32 Points = 14;
				for (int32 Point = 0; Point <= Points; ++Point)
				{
					const float T = static_cast<float>(Point) / Points;
					// Steep out of the ground, over its height at two fifths of the way, then down to the soil.
					const float Arch = T < 0.4f ? FMath::Sin(T / 0.4f * PI * 0.5f) : FMath::Cos((T - 0.4f) / 0.6f * PI * 0.5f);
					Cane.Add(Foot + Around(Yaw + Swing * T) * (Out * FMath::Pow(T, 1.15f)) + FVector3f(0.f, 0.f, FMath::Lerp(-6.f, 1.f, FMath::Min(T * 4.f, 1.f)) + High * Arch));
				}
				for (const float T : { 0.16f, 0.38f, 0.58f, 0.78f, 0.96f })
				{
					FMass Mass;
					Mass.Center = Cane[FMath::RoundToInt(T * Points)] + FVector3f(0.f, 0.f, 3.f);
					Mass.Half = FVector3f(17.f, 17.f, 8.f);
					Mass.Turn = Random.FRandRange(-0.25f, 0.3f);
					Habit.Masses.Add(Mass);
				}
				Habit.Canes.Add(MoveTemp(Cane));
			}
			Habit.bEndInLeaves = false;
			Habit.Steepest = -1.f;
			Habit.TrunkRadius = 0.85f;
			Habit.LimbFrom = 4.f;
			Habit.Fill = 900.f;
			Habit.Reach = 7.f;
			Habit.Step = 7.f;
			Habit.Rise = 0.05f;
			Habit.Leaf = FVector2f(32.f, 45.f);
			Habit.Cards = 54;
			Habit.Spacing = 11.f;
			// Every cane must be drawn, or its leaves go with it: a few straight lengths each, under the leaves.
			Habit.Coarse = 3.6f;
			Habit.Lift = 0.1f;
			Habit.Thin = 0.45f;
			Habit.LeafFrom = 7.f;
			Habit.LightFrom = 3.f;
			Habit.BarkTint = FLinearColor(0.5f, 0.3f, 0.28f);
			Habit.BarkBudget[0] = 262;
			Habit.BarkBudget[1] = 110;
			Habit.Green = FLinearColor(0.4f, 0.58f, 0.5f);
			Habit.Gold = FLinearColor(0.6f, 0.46f, 0.42f);
			Habit.Rust = FLinearColor(0.72f, 0.26f, 0.32f);
			Habit.Turned = 0.22f;
			Habit.TurnByLight = 0.45f;
			Habit.TurnByChance = 0.2f;
			return Habit;
		}

		FHabit HabitOf(EDesign Design)
		{
			switch (Design)
			{
			case EDesign::Oak:
			{
				// Its low sprays turned to the eye of a man near by: seen along their edge they were long pale streaks.
				FHabit Habit = Oak(3, 1.f, 1.f);
				Habit.FaceBelow = 0.6f;
				Habit.FaceRound = 1.1f;
				Habit.bFaceApart = true;
				Habit.Roll = 0.5f;
				return Habit;
			}
			case EDesign::OakGreat: return GreatOak(40);
			case EDesign::Maple: return Maple(3, 1.f, 1.f);
			case EDesign::MapleRed:
			{
				// One dome to its top: the upper masses set as high as the other maple's stood on a neck, the same ball from every side.
				FHabit Habit = Maple(27, 0.94f, 0.94f, 1.f);
				for (int32 Top = 1; Top <= 2; ++Top)
				{
					FMass& Mass = Habit.Masses[Habit.Masses.Num() - Top];
					Mass.Center.Z -= 45.f;
					Mass.Half *= 1.1f;
				}
				// Its trunk runs on up into the lowered dome: it ended thick and blunt under it. The low sprays droop and turn less,
				// or one hung from the crown's edge like a strip (2026-12-25).
				Habit.StemHeight = 780.f;
				Habit.Droop = 0.1f;
				Habit.FaceBelow = 0.6f;
				Habit.Green = FLinearColor(0.8f, 0.42f, 0.65f);
				Habit.Gold = FLinearColor(0.95f, 0.34f, 0.5f);
				Habit.Rust = FLinearColor(0.92f, 0.22f, 0.5f);
				Habit.Turned = 0.8f;
				return Habit;
			}
			case EDesign::Birch: return Birch(3, 0.94f);
			case EDesign::Thorn:
			{
				// Turned far, to rust and dull crimson, so the hedge is not all one olive.
				FHabit Habit = Thorn(26, 1.12f);
				Habit.TrunkRadius = 11.5f;
				Habit.Cards = 345;
				Habit.Fill = 13.f;
				Habit.Reach = 22.f;
				Gnarl(Habit, 45.f, 4.f, 0.16f);
				Habit.Coarse = 1.7f;
				Habit.Gold = FLinearColor(1.f, 0.66f, 0.55f);
				Habit.Rust = FLinearColor(1.f, 0.44f, 0.4f);
				Habit.Turned = 0.7f;
				return Habit;
			}
			case EDesign::Ash: return Ash(3, 0.95f);
			case EDesign::Mound: return Mound(31, false);
			case EDesign::Vase: return Vase(37, false);
			case EDesign::Bramble: return Bramble(43, false);
			case EDesign::MoundRust: return Mound(52, true);
			case EDesign::VaseRust: return Vase(58, true);
			case EDesign::BareBush: return BareBush(71);
			case EDesign::LowBramble: return LowBramble(83);
			default: return Bramble(66, true);
			}
		}
	}

	FPlant::FPlant(EDesign Design, const IronveilMapPlantTextures::FSheet& Sheet, float BarkTile)
		: Plan(MakeUnique<FBroadleafPlan>())
	{
		Plan->Habit = HabitOf(Design);
		Plan->BarkTile = BarkTile;
		Plan->Cells = Sheet.Sprays;
		auto Tint = [](float Bark, float Wanted, float Leaf) { return FMath::Clamp(Bark * Wanted / FMath::Max(Leaf, 0.001f), 0.f, 1.f); };
		const FLinearColor& Bark = Plan->Habit.BarkTint;
		Plan->WoodTint = FLinearColor(Tint(Bark.R, BarkMean.R, Sheet.Spot.Color.R), Tint(Bark.G, BarkMean.G, Sheet.Spot.Color.G), Tint(Bark.B, BarkMean.B, Sheet.Spot.Color.B));
		if (Design == EDesign::Birch)
		{
			// Only the trunk and the thick limbs are white; the thin wood is dark, and in the trunk's colour it was bare tan sticks.
			Plan->WoodTint = Plan->WoodTint * 0.5f;
		}
		Plan->WoodSpot = Sheet.Spot.UV;
		Plan->Grow();
	}

	FPlant::~FPlant() = default;

	void FPlant::Build(FIronveilMeshBuilder& Mesh, int32 LOD) const
	{
		// A branchlet with less of the sky than this is deep in the crown, where nobody sees whether it is flat.
		constexpr float InTheDark = 0.3f;
		const int32 Detail = FMath::Clamp(LOD, 0, 3);
		for (const int32 Index : Plan->DrawnStems(Detail))
		{
			Plan->AddBark(&Mesh, Plan->Stems[Index], Detail);
		}
		Plan->AddRoots(Mesh, Detail);
		const int32 Kept = FMath::Min(FMath::RoundToInt(Plan->Cards.Num() * Plan->Habit.CardShare[Detail]), Plan->Cards.Num());
		for (int32 Index = 0; Index < Kept; ++Index)
		{
			const FCard& Card = Plan->Cards[Index];
			const float Grow = Plan->Habit.CardGrow[Detail];
			if (Plan->Habit.bSprigs && (Detail > 1 || (Detail == 1 && Index % 2 == 1)))
			{
				FCard Sprig = Card;
				Sprig.Cell %= 2;
				// Each level's as large as keeps the bush as dense as the one before it where they change: the smaller it is drawn, the more
				// of a small leaf is lost in the mips (plant review 8, 2026-12-28: it thinned out, then filled again at 27 m).
				const float Large = Detail == 1 ? 0.25f : Detail == 2 ? 0.21f : 0.27f;
				Plan->AddLeaves(Mesh, Sprig, Large, 2);
			}
			// A shrub is never far off for its size.
			else if (Detail == 0 || Plan->IsShrub())
			{
				Plan->AddLeaves(Mesh, Card, Grow, Detail);
			}
			else if (Detail == 1 && Plan->SkyAt(Card.Base + Card.Axis * (0.5f * Card.Size)) > InTheDark)
			{
				Plan->AddHalves(Mesh, Card);
			}
			// The loose sprays (cells 2 and 3) are single leaves on a twig already.
			else if (Detail == 1 || Card.Cell > 1)
			{
				Plan->AddLeaves(Mesh, Card, Grow, 2);
			}
			else
			{
				Plan->AddPair(Mesh, Card, Grow);
			}
		}
	}

	void FPlant::BuildShadow(FIronveilMeshBuilder& Mesh, int32 LOD) const
	{
		// The wood slimmer and the leaves a hand lower than those they stand for, or they would shade their own lit sides in patches.
		constexpr float Slimmer = 0.78f;
		const bool bTree = Plan->Habit.TrunkRadius > 6.f;
		const float Lower = bTree ? 14.f : 7.f;
		const int32 Detail = LOD == 0 ? 2 : 3;
		for (const int32 Index : Plan->DrawnStems(Detail))
		{
			FStem Stem = Plan->Stems[Index];
			for (float& Radius : Stem.Radii)
			{
				Radius *= Slimmer;
			}
			// Near by the trunk keeps to its line, for its shadow starts at its foot.
			Plan->AddBark(&Mesh, Stem, LOD == 0 && Stem.bTrunk && bTree ? 1 : Detail);
		}
		// Fewer branchlets, but as much shade; the crown's outline stays, for the first of them are spread over the whole of it.
		const float Share[] = { bTree ? 0.62f : 0.46f, 0.3f, 0.105f };
		const float Grow[] = { bTree ? 1.2f : 1.36f, 1.7f, 2.9f };
		const int32 Kept = FMath::RoundToInt(Plan->Cards.Num() * Share[LOD]);
		for (int32 Index = 0; Index < Kept; ++Index)
		{
			FCard Card = Plan->Cards[Index];
			Card.Base.Z -= Lower;
			Plan->AddLeaves(Mesh, Card, Grow[LOD], Detail);
		}
	}

	FIronveilMeshCollisionShapes FPlant::Collision() const
	{
		FIronveilMeshCollisionShapes Shapes;
		if (Plan->Habit.TrunkRadius < 6.f)
		{
			return Shapes;
		}
		// Up the trunk to where the crown hides it, a capsule for every 1.4 m, so a leaning one is met where it stands.
		const FStem& Trunk = Plan->Stems[0];
		int32 From = 0;
		for (int32 Point = 1; Point < Trunk.Points.Num(); ++Point)
		{
			const bool bEnd = Point + 1 == Trunk.Points.Num() || Trunk.Points[Point].Z > 520.f || Trunk.Radii[Point] < 5.f;
			if (Trunk.Points[Point].Z - Trunk.Points[From].Z < 140.f && !bEnd)
			{
				continue;
			}
			const FVector3f& Low = Trunk.Points[From];
			const FVector3f& High = Trunk.Points[Point];
			Shapes.Capsules.Add({ (Low + High) * 0.5f, (Trunk.Radii[From] + Trunk.Radii[Point]) * 0.5f * 1.04f, FMath::Max(High.Z - Low.Z, 0.f) });
			From = Point;
			if (bEnd)
			{
				break;
			}
		}
		return Shapes;
	}

	IronveilMapPlantTextures::EBark FPlant::Bark(EDesign Design)
	{
		using IronveilMapPlantTextures::EBark;
		switch (Design)
		{
		case EDesign::Oak:
		case EDesign::OakGreat:
		case EDesign::Ash: return EBark::Furrowed;
		case EDesign::Maple:
		case EDesign::MapleRed:
		case EDesign::Thorn: return EBark::Oak;
		case EDesign::Birch: return EBark::Birch;
		default: return EBark::Smooth;
		}
	}

	IronveilMapPlantTextures::ESheet FPlant::Sheet(EDesign Design)
	{
		using IronveilMapPlantTextures::ESheet;
		switch (Design)
		{
		case EDesign::Oak:
		case EDesign::OakGreat: return ESheet::Canopy;
		case EDesign::Maple:
		case EDesign::MapleRed: return ESheet::Shade;
		case EDesign::Birch: return ESheet::Birch;
		case EDesign::Ash: return ESheet::Autumn;
		default: return ESheet::Shrub;
		}
	}

	const TCHAR* FPlant::AssetName(EDesign Design)
	{
		static const TCHAR* const Names[] = { TEXT("SM_BD_OakTree"), TEXT("SM_BD_GreatTree"), TEXT("SM_BD_MapleTree"), TEXT("SM_BD_MapleTree3"), TEXT("SM_BD_Birch2"), TEXT("SM_BD_ThornTree2"), TEXT("SM_BD_OldAsh2"),
			TEXT("SM_BD_ShrubMound"), TEXT("SM_BD_ShrubVase"), TEXT("SM_BD_ShrubBramble"), TEXT("SM_BD_ShrubMound2"), TEXT("SM_BD_ShrubVase2"), TEXT("SM_BD_ShrubBramble2"),
			TEXT("SM_BD_BareBush"), TEXT("SM_BD_LowBramble") };
		static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EDesign::Count), "a name for every design");
		return Names[static_cast<int32>(Design)];
	}
}
