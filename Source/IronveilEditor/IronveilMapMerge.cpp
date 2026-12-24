#include "IronveilMapMerge.h"

#include "IronveilMapGeography.h"
#include "IronveilMapWallArt.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapMergeDetail
{
	using namespace IronveilMapMerge;
	using IronveilMapWallArt::EGrain;
	using IronveilMapWallArt::EProfile;

	constexpr double GridCell = 100.0;
	/** What keeps the rain off is at least this wide (cm). */
	constexpr double LeastCover = 40.0;
	/** How far out of a room's corners the shade in them reaches (cm). */
	constexpr double CornerReach = 80.0;
	constexpr int32 LODCount = 3;

	enum class EDetail : uint8
	{
		Full,
		Plain,
		Flat
	};

	float Chance(int32 A, int32 B)
	{
		uint32 N = static_cast<uint32>(A) * 7919u + static_cast<uint32>(B) * 104729u + 97u;
		N = (N ^ (N >> 16)) * 0x45d9f3bu;
		N = (N ^ (N >> 16)) * 0x45d9f3bu;
		return ((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** How a part is finished: its skin, or its plain material where it has none. */
	struct FFinish
	{
		IronveilMapWallArt::FSkin Skin;
		int32 Section = 0;
		bool bPlain = false;
		bool bSmall = false;
	};

	/** The pattern's place on a face: U and V grow along DU and DV from where Ref lies, at (U0, V0). */
	struct FLay
	{
		FVector Ref = FVector::ZeroVector;
		FVector DU = FVector::ForwardVector;
		FVector DV = -FVector::UpVector;
		double U0 = 0.0;
		double V0 = 0.0;

		FVector2f At(const FVector& Point) const
		{
			return FVector2f(static_cast<float>(FVector::DotProduct(Point - Ref, DU) + U0), static_cast<float>(FVector::DotProduct(Point - Ref, DV) + V0));
		}
	};

	/** A flat face: Base plus S times its run plus R times its rise, the rise between Low and High. */
	struct FFace
	{
		FVector Base;
		FVector S;
		FVector R;
		FVector N;
		double S0 = 0.0;
		double S1 = 0.0;
		TFunction<double(double)> Low;
		TFunction<double(double)> High;
		TArray<double> Breaks;
		/** How far in from S0 and S1 the run-off and the shade of the ledge over it thin out (FeatherEnds). */
		double Feather[2] = { 0.0, 0.0 };
		/** A room's, and which of its edges meet something standing out of it (S0, S1, Low, High): its corners, where less light comes. */
		bool bRoom = false;
		bool bMeets[4] = {};

		float RunAt(double Along) const
		{
			const double In = FMath::Min(Feather[0] > 0.0 ? (Along - S0) / Feather[0] : 1.0, Feather[1] > 0.0 ? (S1 - Along) / Feather[1] : 1.0);
			return static_cast<float>(FMath::Clamp(In, 0.0, 1.0));
		}
	};

	/**
	 * A line up a face where its relief turns: how deep it lies there, how open it is, which board it belongs to, and how far
	 * along the pattern is drawn there from where it would lie on a flat face (Slip).
	 */
	struct FStation
	{
		double S;
		double Depth;
		float Open;
		int32 Board;
		double Slip = 0.0;
	};

	/** Part of a window or a doorway as a room sees it: its middle on the wall's inner face, the way into the room, its size (cm2). */
	struct FOpening
	{
		FVector At = FVector::ZeroVector;
		FVector In = FVector::ZeroVector;
		double Area = 0.0;
	};

	class FDrawing
	{
	public:
		FDrawing(const FParts& InScene, FDrawn& InOut, bool bAtOrigin) : Scene(InScene), Out(InOut)
		{
			FBox Feet(ForceInit);
			double Largest = -1.0;
			for (int32 Index = 0; Index < Scene.Pieces.Num(); ++Index)
			{
				const FPiece& Piece = Scene.Pieces[Index];
				Feet += Piece.Transform.GetLocation();
				const FBox Box = BoundsOf(Piece);
				Bounds.Add(Box);
				const FVector Low = Box.Min / GridCell;
				const FVector High = Box.Max / GridCell;
				for (int32 X = FMath::FloorToInt(Low.X - 0.03); X <= FMath::FloorToInt(High.X + 0.03); ++X)
				{
					for (int32 Y = FMath::FloorToInt(Low.Y - 0.03); Y <= FMath::FloorToInt(High.Y + 0.03); ++Y)
					{
						for (int32 Z = FMath::FloorToInt(Low.Z - 0.03); Z <= FMath::FloorToInt(High.Z + 0.03); ++Z)
						{
							Grid.FindOrAdd(FIntVector(X, Y, Z)).Add(Index);
						}
					}
				}
				const FVector Size = Piece.Transform.GetScale3D().GetAbs();
				Covers.Add((Size.X + Size.Y + Size.Z - Size.GetMin() - Size.GetMax()) * 100.0 >= LeastCover);
				if (Size.X * Size.Y * Size.Z > Largest)
				{
					Largest = Size.X * Size.Y * Size.Z;
					Along = Piece.Transform.GetRotation().RotateVector(FVector::ForwardVector);
				}
			}
			Bounds.Append(Scene.Others);
			for (const FBox& Box : Scene.Others)
			{
				Covers.Add(FMath::Min(Box.GetSize().X, Box.GetSize().Y) >= LeastCover);
			}
			for (int32 Index = 0; Index < Bounds.Num(); ++Index)
			{
				for (int32 X = FMath::FloorToInt(Bounds[Index].Min.X / GridCell - 0.03); X <= FMath::FloorToInt(Bounds[Index].Max.X / GridCell + 0.03); ++X)
				{
					for (int32 Y = FMath::FloorToInt(Bounds[Index].Min.Y / GridCell - 0.03); Y <= FMath::FloorToInt(Bounds[Index].Max.Y / GridCell + 0.03); ++Y)
					{
						Plan.FindOrAdd(FIntPoint(X, Y)).Add(Index);
					}
				}
			}
			Along = FVector(Along.X, Along.Y, 0.0).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			Out.Origin = bAtOrigin ? FVector::ZeroVector
				: FVector(FMath::RoundToDouble(Feet.GetCenter().X), FMath::RoundToDouble(Feet.GetCenter().Y), FMath::RoundToDouble(Feet.Min.Z));
			ChooseFinishes();
			FindOpenings();
			for (int32 LOD = 0; LOD < LODCount; ++LOD)
			{
				Out.LODs.Emplace(Out.Materials.Num());
			}
		}

		void Run()
		{
			for (int32 Index = 0; Index < Scene.Pieces.Num(); ++Index)
			{
				switch (Scene.Pieces[Index].Shape)
				{
				case EMapMesh::Cylinder:
					DrawCylinder(Index);
					break;
				case EMapMesh::Prism:
					DrawPrism(Index);
					break;
				default:
					DrawBox(Index);
					break;
				}
			}
		}

	private:
		static FBox BoundsOf(const FPiece& Piece)
		{
			const double Bottom = Piece.Shape == EMapMesh::Prism ? 0.0 : -50.0;
			FBox Box(ForceInit);
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				Box += Piece.Transform.TransformPosition(FVector(Corner & 1 ? 50.0 : -50.0, Corner & 2 ? 50.0 : -50.0, Corner & 4 ? Bottom + 100.0 : Bottom));
			}
			return Box;
		}

		/** Whether a point lies in a part, give or take Slack cm (the unit shapes are 100 cm across; a prism's base is at 0). */
		static bool Holds(const FPiece& Piece, const FVector& Point, double Slack)
		{
			const FVector Scale = Piece.Transform.GetScale3D().GetAbs().ComponentMax(FVector(0.001));
			const FVector Local = Piece.Transform.InverseTransformPosition(Point);
			const FVector Give = FVector(Slack) / Scale;
			switch (Piece.Shape)
			{
			case EMapMesh::Prism:
				return FMath::Abs(Local.X) <= 50.0 + Give.X && FMath::Abs(Local.Y) <= 50.0 + Give.Y && Local.Z >= -Give.Z
					&& Local.Z <= 100.0 * (1.0 - FMath::Abs(Local.Y) / 50.0) + Give.Z;
			case EMapMesh::Cylinder:
				return FVector2D(Local.X * Scale.X, Local.Y * Scale.Y).Size() <= 50.0 * FMath::Min(Scale.X, Scale.Y) + Slack && FMath::Abs(Local.Z) <= 50.0 + Give.Z;
			default:
				return FMath::Abs(Local.X) <= 50.0 + Give.X && FMath::Abs(Local.Y) <= 50.0 + Give.Y && FMath::Abs(Local.Z) <= 50.0 + Give.Z;
			}
		}

		int32 PartAt(const FVector& Point, int32 Except, double Slack, int32 AlsoExcept = INDEX_NONE) const
		{
			const TArray<int32>* Cell = Grid.Find(FIntVector(FMath::FloorToInt(Point.X / GridCell), FMath::FloorToInt(Point.Y / GridCell), FMath::FloorToInt(Point.Z / GridCell)));
			if (Cell)
			{
				for (const int32 Index : *Cell)
				{
					if (Index != Except && Index != AlsoExcept && Holds(Scene.Pieces[Index], Point, Slack))
					{
						return Index;
					}
				}
			}
			return INDEX_NONE;
		}

		/** The height of a part's top over a point: a prism's sloping edge, any other part's top face. */
		static double TopOver(const FPiece& Piece, const FVector& Point)
		{
			if (Piece.Shape == EMapMesh::Prism)
			{
				const FVector Local = Piece.Transform.InverseTransformPosition(Point);
				const double Rise = 100.0 * (1.0 - FMath::Min(FMath::Abs(Local.Y), 50.0) / 50.0);
				return Piece.Transform.TransformPosition(FVector(Local.X, Local.Y, Rise)).Z;
			}
			return Piece.Transform.TransformPosition(FVector(0.0, 0.0, 50.0)).Z;
		}

		/**
		 * The height the rain that runs down a point on a part's face comes from: the part's own top, or, where something
		 * sits flush on it (an upper storey's wall, the gable over an end wall), that one's, and so on up; a ledge
		 * standing out over the face (a sill, a coping, the eaves) stops it, as the water drips from its edge.
		 */
		double RunsFrom(int32 Self, const FVector& Point, const FVector& Normal) const
		{
			double Top = TopOver(Scene.Pieces[Self], Point);
			const FVector Outward = FVector(Normal.X, Normal.Y, 0.0).GetSafeNormal();
			int32 Current = Self;
			for (int32 Step = 0; Step < 6; ++Step)
			{
				const FVector Above(Point.X - Outward.X, Point.Y - Outward.Y, Top + 3.0);
				const FVector Beyond(Point.X + Outward.X * 3.0, Point.Y + Outward.Y * 3.0, Top + 3.0);
				const int32 Over = PartAt(Above, Current, 1.0);
				if (Over == INDEX_NONE || Outward.IsZero() || PartAt(Beyond, Current, 1.0) != INDEX_NONE
					|| Scene.Others.ContainsByPredicate([&Beyond](const FBox& Other) { return Other.IsInsideOrOn(Beyond); }))
				{
					break;
				}
				Top = TopOver(Scene.Pieces[Over], Point);
				Current = Over;
			}
			return Top;
		}

		/**
		 * Whether a roof or a ceiling lies over a point: not a cable or a pipe, whose box when it runs askew covers a yard, nor
		 * a skip standing by the wall, which is over the wall's buried foot. A room's ceiling ends in its corners, and so do
		 * its walls: what lies in line with an edge is under it.
		 */
		bool Sheltered(const FVector& Point) const
		{
			const TArray<int32>* Cell = Plan.Find(FIntPoint(FMath::FloorToInt(Point.X / GridCell), FMath::FloorToInt(Point.Y / GridCell)));
			return Cell && Cell->ContainsByPredicate([&](int32 Index)
			{
				constexpr double Edge = 2.0;
				constexpr double LeastRoom = 60.0;
				const FBox& Box = Bounds[Index];
				return Covers[Index] && Box.Min.Z > Point.Z + 1.0 && Point.X > Box.Min.X - Edge && Point.X < Box.Max.X + Edge && Point.Y > Box.Min.Y - Edge && Point.Y < Box.Max.Y + Edge
					&& Box.Min.Z > GroundUnder(Point) + LeastRoom;
			});
		}

		double GroundUnder(const FVector& Point) const
		{
			return Scene.Geography ? Scene.Geography->GroundAt(FIronveilMapGeography::Unshifted(FIronveilMapGeography::MapFromWorld2D(FVector2D(Point)))).Z : 0.0;
		}

		/**
		 * Whether a part's face looks into a room. Asked once for the whole face: asked point by point, the few that lay
		 * under a door's canopy came out as indoors, a hard bright patch on the shaded wall beside it (gate 1, 2026-12-23).
		 */
		bool Indoors(int32 Self, const FVector& Normal) const
		{
			if (Normal.Z < -0.7)
			{
				return true;
			}
			const TPair<int32, FIntVector> Key(Self, FIntVector(FMath::RoundToInt(Normal.X * 16.0), FMath::RoundToInt(Normal.Y * 16.0), FMath::RoundToInt(Normal.Z * 16.0)));
			if (const bool* Known = Inside.Find(Key))
			{
				return *Known;
			}
			const FPiece& Piece = Scene.Pieces[Self];
			const FVector Half = Piece.Transform.GetScale3D().GetAbs() * 50.0;
			const FQuat Rotation = Piece.Transform.GetRotation();
			const FVector Local = Rotation.UnrotateVector(Normal);
			const FVector Size = Local.GetAbs();
			const int32 Axis = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : (Size.Y >= Size.Z ? 1 : 2);
			// A post and a gable are asked from their middles: what they stand in, they stand in all round.
			const bool bRound = Piece.Shape == EMapMesh::Cylinder && Axis != 2;
			FVector Middle = Piece.Transform.GetLocation() + (Piece.Shape == EMapMesh::Prism ? Rotation.RotateVector(FVector(0.0, 0.0, Half.Z * 0.6)) : FVector::ZeroVector);
			if (!bRound)
			{
				FVector Up = FVector::ZeroVector;
				Up[Axis] = Local[Axis] > 0.0 ? Half[Axis] : -Half[Axis];
				Middle += Rotation.RotateVector(Up);
			}
			TArray<FVector, TInlineAllocator<5>> Samples = { Middle };
			for (int32 Other = 0; Other < 3; ++Other)
			{
				if (Other != Axis && !bRound && Piece.Shape != EMapMesh::Prism)
				{
					FVector Along3 = FVector::ZeroVector;
					Along3[Other] = Half[Other] * 0.6;
					Samples.Add(Middle + Rotation.RotateVector(Along3));
					Samples.Add(Middle - Rotation.RotateVector(Along3));
				}
			}
			const bool bWall = Normal.Z < 0.7;
			const FVector Facing = FVector(Normal.X, Normal.Y, 0.0).GetSafeNormal();
			int32 Within = 0;
			for (const FVector& Sample : Samples)
			{
				if (Scene.Rooms.Num() > 0)
				{
					const FVector Seen = Sample + Normal * 5.0;
					Within += Scene.Rooms.ContainsByPredicate([&](const FRoom& Room)
					{
						return Room.Box.IsInsideOrOn(Room.Frame.InverseTransformPosition(Seen)) && (!Room.bUnderRoof || Sheltered(Seen + FVector(0.0, 0.0, 4.0)));
					}) ? 1 : 0;
					continue;
				}
				// A room's wall runs up behind its ceiling, where nothing lies over it any more: asked from lower down, and from
				// far enough into the room that an awning or a porch outside does not pass for one.
				const FVector Lower = Sample - FVector(0.0, 0.0, 80.0);
				Within += (bWall ? Sheltered(Sample + Facing * 100.0) || (Sheltered(Lower + Facing * 100.0) && Sheltered(Lower + Facing * 250.0)) : Sheltered(Sample + FVector(0.0, 0.0, 4.0))) ? 1 : 0;
			}
			// Nothing outside lies within a hand of a room; without rooms to ask, most of the face decides.
			return Inside.Add(Key, Scene.Rooms.Num() > 0 ? Within > 0 : Within * 2 > Samples.Num());
		}

		/** Where the rooms' outer walls are open, felt out from inside every 25 cm and taken together by the square of 75. */
		void FindOpenings()
		{
			constexpr double Square = 75.0;
			constexpr int32 Finer = 3;
			for (const FRoom& Room : Scene.Rooms)
			{
				if (Room.bUnderRoof)
				{
					continue;
				}
				const FVector Size = Room.Box.GetSize();
				for (int32 Side = 0; Side < 4; ++Side)
				{
					const int32 Axis = Side / 2;
					const int32 Other = 1 - Axis;
					const double Outward = Side % 2 ? 1.0 : -1.0;
					const double Face = Side % 2 ? Room.Box.Max[Axis] : Room.Box.Min[Axis];
					const FIntPoint Squares(FMath::Max(1, FMath::RoundToInt(Size[Other] / Square)), FMath::Max(1, FMath::RoundToInt(Size.Z / Square)));
					for (int32 Index = 0; Index < Squares.X * Squares.Y; ++Index)
					{
						FVector Middle = FVector::ZeroVector;
						int32 Open = 0;
						for (int32 Part = 0; Part < Finer * Finer; ++Part)
						{
							FVector Local;
							Local[Other] = Room.Box.Min[Other] + Size[Other] * (Index % Squares.X + (Part % Finer + 0.5) / Finer) / Squares.X;
							Local.Z = Room.Box.Min.Z + Size.Z * (Index / Squares.X + (Part / Finer + 0.5) / Finer) / Squares.Y;
							Local[Axis] = Face + Outward * 5.0;
							const bool bThrough = PartAt(Room.Frame.TransformPosition(Local), INDEX_NONE, 0.0) == INDEX_NONE;
							Local[Axis] = Face + Outward * 14.0;
							if (bThrough && PartAt(Room.Frame.TransformPosition(Local), INDEX_NONE, 0.0) == INDEX_NONE)
							{
								Local[Axis] = Face;
								Middle += Local;
								++Open;
							}
						}
						if (Open > 0)
						{
							FVector In = FVector::ZeroVector;
							In[Axis] = -Outward;
							Openings.Add({ Room.Frame.TransformPosition(Middle / Open), Room.Frame.TransformVectorNoScale(In), Size[Other] / Squares.X * Size.Z / Squares.Y * Open / (Finer * Finer) });
						}
					}
				}
			}
		}

		/**
		 * How much of the day reaches a point on a room's side, one by its windows and least in the far corner: a phone lights a
		 * room as evenly as a field, and it read as flat as one (gate 2, 2026-12-24).
		 */
		float DayAt(const FVector& Point, const FVector& Normal) const
		{
			if (Openings.IsEmpty())
			{
				return 1.f;
			}
			const TPair<FIntVector, FIntVector> Key(FIntVector(FMath::RoundToInt(Point.X / 3.0), FMath::RoundToInt(Point.Y / 3.0), FMath::RoundToInt(Point.Z / 3.0)),
				FIntVector(FMath::RoundToInt(Normal.X * 8.0), FMath::RoundToInt(Normal.Y * 8.0), FMath::RoundToInt(Normal.Z * 8.0)));
			if (const float* Known = Days.Find(Key))
			{
				return *Known;
			}
			// Seen from a little way off the surface, clear of what it meets in a corner.
			FVector From = Point + Normal * 10.0;
			for (const FRoom& Room : Scene.Rooms)
			{
				const FVector Local = Room.Frame.InverseTransformPosition(From);
				if (!Room.bUnderRoof && Room.Box.ExpandBy(30.0).IsInsideOrOn(Local))
				{
					From = Room.Frame.TransformPosition(Room.Box.ExpandBy(-15.0).GetClosestPointTo(Local));
					break;
				}
			}
			double Sum = 0.0;
			for (const FOpening& Opening : Openings)
			{
				const FVector To = Opening.At + Opening.In * 12.0 - From;
				const double Away = FMath::Max(To.Size(), 30.0);
				const FVector Way = To / Away;
				const double Given = Opening.Area * FMath::Max(0.0, -FVector::DotProduct(Way, Opening.In)) * (0.35 + 0.65 * FMath::Max(0.0, FVector::DotProduct(Way, Normal)))
					/ (UE_DOUBLE_PI * Away * Away + Opening.Area);
				bool bSeen = Given > 0.0005;
				for (double Step = 25.0; bSeen && Step < Away - 20.0; Step += 35.0)
				{
					bSeen = PartAt(From + Way * Step, INDEX_NONE, -1.0) == INDEX_NONE;
				}
				Sum += bSeen ? Given : 0.0;
			}
			const float Day = static_cast<float>(FMath::Lerp(0.62, 1.0, FMath::Clamp(FMath::Log2(FMath::Max(Sum, 1.e-4) / 0.012) / 3.6, 0.0, 1.0)));
			return Days.Add(Key, Day);
		}

		/** M_BD_Wall's (cm below the ledge the rain falls from, cm over the ground); indoors neither rain nor splashed earth. */
		FVector2f WeatherAt(int32 Self, const FVector& Point, const FVector& Normal) const
		{
			const bool bWall = FMath::Abs(Normal.Z) < 0.7;
			if (Indoors(Self, Normal))
			{
				return FVector2f(20000.f, 900.f);
			}
			// Below the ground too (a plinth's buried foot), so the height runs true up the face between its corners.
			// A split log lies loose on the ground, wetted at most where it touches: it is no wall's foot.
			const double Loose = Scene.Pieces[Self].Shape == EMapMesh::Prism ? 16.0 : 0.0;
			const double OverGround = FMath::Clamp(Point.Z - GroundUnder(Point) + Loose, -400.0, 900.0);
			return bWall ? FVector2f(static_cast<float>(FMath::Max(RunsFrom(Self, Point, Normal) - Point.Z, 0.0)), static_cast<float>(OverGround))
				: FVector2f(300.f, static_cast<float>(OverGround + 14.0));
		}

		/**
		 * Where a wall goes on flush beside a face but the rain falls on it from higher up (either side of a window, over and
		 * under it), the face's streaks and shade thin out toward it: ended at the joint they drew a panel with ruled
		 * edges under every window (gate 1, 2026-12-23).
		 */
		void FeatherEnds(int32 Self, FFace& Face) const
		{
			if (FMath::Abs(Face.N.Z) > 0.3 || Finishes[Self].bPlain || Indoors(Self, Face.N))
			{
				return;
			}
			const double Middle = (Face.S0 + Face.S1) * 0.5;
			const double Top = Face.High(Middle);
			const double Own = RunsFrom(Self, Face.Base + Face.S * Middle + Face.R * Top, Face.N);
			for (int32 End = 0; End < 2; ++End)
			{
				const double S = End ? Face.S1 + 3.0 : Face.S0 - 3.0;
				const FVector Beside = Face.Base + Face.S * S + Face.R * FMath::Max(Top - 6.0, (Top + Face.Low(Middle)) * 0.5) - Face.N;
				const int32 Next = PartAt(Beside, Self, 0.0);
				if (Next != INDEX_NONE && FMath::Abs(RunsFrom(Next, Beside, Face.N) - Own) > 10.0)
				{
					Face.Feather[End] = FMath::Min((Face.S1 - Face.S0) * 0.45, 15.0 + 16.0 * Chance(Self * 2 + End, 31));
				}
			}
		}

		/** Which edges of an indoor face meet a wall, a floor or a ceiling standing out of it. */
		void FindCorners(int32 Self, FFace& Face) const
		{
			if (Finishes[Self].bPlain || !Indoors(Self, Face.N))
			{
				return;
			}
			Face.bRoom = true;
			const double Low = Face.Low(0.0);
			const double High = Face.High(0.0);
			for (int32 Edge = 0; Edge < 4; ++Edge)
			{
				int32 Met = 0;
				for (const double Share : { 0.12, 0.5, 0.88 })
				{
					const double S = Edge == 0 ? Face.S0 - 2.5 : (Edge == 1 ? Face.S1 + 2.5 : FMath::Lerp(Face.S0, Face.S1, Share));
					const double R = Edge == 2 ? Low - 2.5 : (Edge == 3 ? High + 2.5 : FMath::Lerp(Low, High, Share));
					Met += PartAt(Face.Base + Face.S * S + Face.R * R + Face.N * 6.0, Self, 0.0) != INDEX_NONE ? 1 : 0;
				}
				Face.bMeets[Edge] = Met > 1;
			}
		}

		/** The plain surfaces' own data, for a look the finished material does not take over: see M_BD_Surface. */
		FVector2f PlainWeatherAt(int32 Self, const FVector& Point, const FVector& Normal) const
		{
			const FVector2f Weather = WeatherAt(Self, Point, Normal);
			return FVector2f(static_cast<float>(Point.Z) + Weather.X, -1000.f - Weather.Y);
		}

		void ChooseFinishes()
		{
			// A wall's pieces between and over its openings can be narrow, but they are as thick as its long ones; that tells
			// them from the fittings in the same look.
			TMultiMap<UMaterialInterface*, double> Thick;
			for (const FPiece& Piece : Scene.Pieces)
			{
				const FVector Size = Piece.Transform.GetScale3D().GetAbs() * 100.0;
				TArray<double, TInlineAllocator<3>> Sides = { Size.X, Size.Y, Size.Z };
				Sides.Sort();
				if (Sides[1] >= 100.0 || Piece.Shape == EMapMesh::Prism)
				{
					Thick.Add(Piece.Material, Piece.Shape == EMapMesh::Prism ? Size.X : Sides[0]);
				}
			}
			for (const FPiece& Piece : Scene.Pieces)
			{
				const FVector Size = Piece.Transform.GetScale3D().GetAbs() * 100.0;
				TArray<double, TInlineAllocator<3>> Sides = { Size.X, Size.Y, Size.Z };
				Sides.Sort();
				FFinish Finish;
				Finish.bSmall = Piece.Shape == EMapMesh::Cylinder || Sides[1] < 60.0;
				if (Finish.bSmall && Piece.Shape != EMapMesh::Cylinder)
				{
					TArray<double> Walls;
					Thick.MultiFind(Piece.Material, Walls);
					Finish.bSmall = !Walls.ContainsByPredicate([&Sides](double Wall) { return FMath::Abs(Wall - Sides[0]) < 0.6 || FMath::Abs(Wall - Sides[1]) < 0.6; });
				}
				UMaterialInterface* Material = Piece.Material;
				if (const IronveilMapWallArt::FSkin* Skin = IronveilMapWallArt::SkinOf(Piece.Material, Finish.bSmall))
				{
					Finish.Skin = *Skin;
					Material = Skin->Material;
				}
				else
				{
					Finish.bPlain = true;
				}
				Finish.Section = Out.Materials.AddUnique(Material);
				Finishes.Add(Finish);
			}
		}

		// -----------------------------------------------------------------------------------------------------------
		// Faces.

		int32 Point(FIronveilMeshBuilder& Into, int32 Self, const FVector& Position, const FVector& Weathered, const FVector& FaceNormal, const FVector& Normal, const FLay& Lay,
			float Tone, float Open, bool bEdge, float Run = 1.f) const
		{
			const FFinish& Finish = Finishes[Self];
			const FVector2f UV = Lay.At(Position);
			Open *= !Finish.bPlain && Indoors(Self, FaceNormal) ? DayAt(Position, FaceNormal) : 1.f;
			const int32 Added = Into.AddVertex(FVector3f(Position - Out.Origin), FVector3f(Normal),
				Finish.bPlain ? FLinearColor::White : IronveilMapWallArt::VertexData(Tone, Open, Run, bEdge), UV);
			const FVector Tangent = (Lay.DU - Normal * FVector::DotProduct(Lay.DU, Normal)).GetSafeNormal();
			if (!Tangent.IsNearlyZero())
			{
				Into.SetTangent(Added, FVector3f(Tangent), FVector::DotProduct(FVector::CrossProduct(Tangent, Normal), Lay.DV) >= 0.0 ? -1.f : 1.f);
			}
			Into.SetData(Added, Finish.bPlain ? PlainWeatherAt(Self, Weathered, FaceNormal) : WeatherAt(Self, Weathered, FaceNormal));
			return Added;
		}

		/** The pattern's place on a part's face, by its look's grain. */
		FLay LayOn(int32 Self, const FVector& Normal, const FVector& S, const FVector& R) const
		{
			const FPiece& Piece = Scene.Pieces[Self];
			FLay Lay;
			// Boarding is laid as a wall is and stood upright from there (UprightBoards), whatever way its piece is longest.
			if (Finishes[Self].Skin.Grain == EGrain::Along && Finishes[Self].Skin.Profile != EProfile::Boards)
			{
				const FVector Size = Piece.Transform.GetScale3D().GetAbs();
				const int32 Longest = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : (Size.Y >= Size.Z ? 1 : 2);
				FVector Axis = FVector::ZeroVector;
				Axis[Longest] = 1.0;
				Axis = Piece.Transform.GetRotation().RotateVector(Axis);
				const bool bEnd = FMath::Abs(FVector::DotProduct(Axis, Normal)) > 0.7;
				Lay.Ref = Piece.Transform.GetLocation();
				Lay.DU = bEnd ? S : (Axis - Normal * FVector::DotProduct(Axis, Normal)).GetSafeNormal();
				Lay.DV = FVector::CrossProduct(Lay.DU, Normal);
				// Each part from its own stretch of one scanned plank, in the plank's middle where it is no wider than one.
				Lay.U0 = FMath::FloorToDouble(Chance(Self, 1) * 900.f);
				Lay.V0 = (FMath::FloorToInt(Chance(Self, 2) * IronveilMapWallArt::PlankRows) + 0.5) * IronveilMapWallArt::PlankRow;
				return Lay;
			}
			Lay.Ref = Out.Origin;
			if (FMath::Abs(Normal.Z) > 0.95)
			{
				// Floors and tops lie with the building, one pattern through every part; a part set askew lies with itself.
				const FVector Across = FVector::CrossProduct(FVector::UpVector, Along);
				const bool bAskew = FMath::Max(FMath::Abs(FVector::DotProduct(S, Along)), FMath::Abs(FVector::DotProduct(S, Across))) < 0.999;
				Lay.DU = bAskew ? S : Along;
				Lay.DV = FVector::CrossProduct(Lay.DU, FVector::UpVector);
				return Lay;
			}
			Lay.DU = S;
			Lay.DV = -R;
			// The four sides start from places of their own in the pattern, whole sheets apart, so no wall repeats the next.
			const double Turn = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Along, Normal), FVector::UpVector), FVector::DotProduct(Along, Normal));
			const int32 Side = (FMath::RoundToInt(Turn / UE_HALF_PI) + 4) % 4;
			Lay.U0 = Side * 3.0 * IronveilMapWallArt::SheetWidth;
			// On sheeting whole rows of screws apart too, on the rest whole courses of brick: those run on round a corner.
			Lay.V0 = Side * (Finishes[Self].Skin.Profile == EProfile::Ribs ? 2.0 * IronveilMapWallArt::ScrewRows : 300.0);
			return Lay;
		}

		/** Whether nothing of a face can be seen: another part covers it whole, or the ground does. */
		bool Covered(int32 Self, const FFace& Face) const
		{
			TArray<FVector, TInlineAllocator<9>> Samples;
			bool bBuried = true;
			for (const double Across : { 0.02, 0.5, 0.98 })
			{
				const double S = FMath::Lerp(Face.S0, Face.S1, Across);
				for (const double Up : { 0.02, 0.5, 0.98 })
				{
					Samples.Add(Face.Base + Face.S * S + Face.R * FMath::Lerp(Face.Low(S), Face.High(S), Up));
					bBuried &= Samples.Last().Z < GroundUnder(Samples.Last()) - 3.0;
				}
			}
			if (bBuried)
			{
				return true;
			}
			const TArray<int32>* Cell = Grid.Find(FIntVector(FMath::FloorToInt((Samples[4] + Face.N * 0.3).X / GridCell), FMath::FloorToInt((Samples[4] + Face.N * 0.3).Y / GridCell),
				FMath::FloorToInt((Samples[4] + Face.N * 0.3).Z / GridCell)));
			return Cell && Cell->ContainsByPredicate([&](int32 Index)
			{
				if (Index == Self)
				{
					return false;
				}
				for (const FVector& Sample : Samples)
				{
					if (!Holds(Scene.Pieces[Index], Sample + Face.N * 0.3, 0.0))
					{
						return false;
					}
				}
				return true;
			});
		}

		/** The lines a face's relief turns on, from S0 to S1; Shift is what turns its run into the pattern's U. */
		TArray<FStation> StationsOf(const FFace& Face, EProfile Profile, double Shift, double Deepest, EDetail Detail) const
		{
			TArray<FStation> Raw;
			const double From = Face.S0 + Shift;
			const double To = Face.S1 + Shift;
			auto Add = [&Raw, Shift](double U, double Depth, float Open, int32 Board = 0, double Slip = 0.0) { Raw.Add({ U - Shift, Depth, Open, Board, Slip }); };
			if (Profile == EProfile::Ribs)
			{
				const double Depth = FMath::Min(2.5, Deepest);
				// The pattern goes round each rib as paint on the sheet does, not straight through it, which drew it out down the
				// ribs' sides: every rib's own stretch of it shared out by the way round, the crests' middles left in their places.
				const double Flank = FMath::Sqrt(9.0 + Depth * Depth);
				const double Share = 20.0 / (14.0 + 2.0 * Flank);
				const double AtCrest = 4.5 * Share - 4.5;
				const double AtFoot = (4.5 + Flank) * Share - 7.5;
				for (int32 Rib = FMath::FloorToInt(From / 20.0) - 1; Rib <= FMath::CeilToInt(To / 20.0) + 1; ++Rib)
				{
					const double Crest = Rib * 20.0;
					if (Detail == EDetail::Full)
					{
						Add(Crest - 7.5, Depth, 0.72f, 0, -AtFoot);
						Add(Crest - 4.5, 0.0, 1.f, 0, -AtCrest);
						Add(Crest + 4.5, 0.0, 1.f, 0, AtCrest);
						Add(Crest + 7.5, Depth, 0.72f, 0, AtFoot);
					}
					else
					{
						Add(Crest - 10.0, Depth, 0.8f);
						Add(Crest, 0.0, 1.f);
					}
				}
			}
			else if (Profile == EProfile::Boards)
			{
				const double Row = IronveilMapWallArt::PlankRow;
				const double Depth = Detail == EDetail::Full ? FMath::Min(1.6, Deepest) : 0.0;
				for (int32 Board = FMath::FloorToInt(From / Row) - 1; Board <= FMath::CeilToInt(To / Row) + 1; ++Board)
				{
					// From further off a joint is a line and no more: with only its two edges drawn, a board as dark as they are up
					// close would be dark all over.
					const float Joint = Detail == EDetail::Full ? 0.2f : 0.95f;
					Add(Board * Row, Depth, Joint, Board);
					if (Detail == EDetail::Full)
					{
						Add(Board * Row + 0.5, 0.0, 1.f, Board);
						Add((Board + 1) * Row - 0.5, 0.0, 1.f, Board);
					}
					Add((Board + 1) * Row, Depth, Joint, Board);
				}
			}
			else
			{
				constexpr double Slat = 8.0;
				const double Depth = FMath::Min(1.4, Deepest);
				for (int32 Index = FMath::FloorToInt(From / Slat) - 1; Index <= FMath::CeilToInt(To / Slat) + 1; ++Index)
				{
					Add(Index * Slat, Depth, 0.35f);
					Add(Index * Slat + 1.6, 0.25, 1.f);
					Add(Index * Slat + 4.0, 0.0, 1.f);
					Add(Index * Slat + 6.8, 0.25, 1.f);
				}
			}
			// Cut to the face, closed at both ends back to its own plane.
			TArray<FStation> Cut;
			for (int32 Index = 0; Index + 1 < Raw.Num(); ++Index)
			{
				const FStation& A = Raw[Index];
				const FStation& B = Raw[Index + 1];
				if (B.S <= Face.S0 || A.S >= Face.S1)
				{
					continue;
				}
				auto Between = [&A, &B](double S)
				{
					const double Share = B.S > A.S ? FMath::Clamp((S - A.S) / (B.S - A.S), 0.0, 1.0) : 0.0;
					return FStation{ FMath::Clamp(S, A.S, B.S), FMath::Lerp(A.Depth, B.Depth, Share), FMath::Lerp(A.Open, B.Open, static_cast<float>(Share)), B.Board,
						FMath::Lerp(A.Slip, B.Slip, Share) };
				};
				if (Cut.Num() == 0)
				{
					const FStation First = Between(Face.S0);
					if (First.Depth > 0.05)
					{
						Cut.Add({ First.S, 0.0, First.Open, First.Board, First.Slip });
					}
					Cut.Add(First);
				}
				Cut.Add(Between(FMath::Min(B.S, Face.S1)));
			}
			if (Cut.Num() > 0 && Cut.Last().Depth > 0.05)
			{
				const FStation Last = Cut.Last();
				Cut.Add({ Last.S, 0.0, Last.Open, Last.Board, Last.Slip });
			}
			return Cut;
		}

		void DrawFace(int32 LOD, int32 Self, const FFace& Face, bool bProfiled)
		{
			FIronveilMeshBuilder& Into = Out.LODs[LOD];
			const FFinish& Finish = Finishes[Self];
			const EDetail Detail = static_cast<EDetail>(LOD);
			const FLay Lay = LayOn(Self, Face.N, Face.S, Face.R);
			const float Tone = Finish.Skin.Grain == EGrain::Along ? 0.86f + 0.14f * Chance(Self, 3) : 0.95f;
			const EProfile Profile = bProfiled && Detail != EDetail::Flat ? Finish.Skin.Profile : EProfile::Flat;
			auto Place = [&Face](double S, double R, double Depth) { return Face.Base + Face.S * S + Face.R * R - Face.N * Depth; };
			if (Profile == EProfile::Flat)
			{
				FLay Flat = Lay;
				// A wall's end too, though it is no wider than a board: the corner would show its boards lying down.
				if (!Finish.bPlain && Finish.Skin.Profile == EProfile::Boards && FMath::Abs(Face.N.Z) < 0.3)
				{
					Flat = UprightBoards(Lay, Face, 0, 0.0);
				}
				TArray<double> Cuts = { Face.S0, Face.S1 };
				Cuts.Append(Face.Breaks);
				if (Face.Feather[0] > 0.0)
				{
					Cuts.Add(Face.S0 + Face.Feather[0]);
				}
				if (Face.Feather[1] > 0.0)
				{
					Cuts.Add(Face.S1 - Face.Feather[1]);
				}
				const bool bInside = Detail != EDetail::Flat && Face.bRoom;
				if (Detail == EDetail::Full || (Detail != EDetail::Flat && !bInside))
				{
					const double Length = Face.S1 - Face.S0;
					const int32 Metres = FMath::Clamp(FMath::RoundToInt(Length / 200.0), 1, 12);
					for (int32 Cut = 1; Cut < Metres; ++Cut)
					{
						Cuts.Add(Face.S0 + Length * Cut / Metres);
					}
				}
				if (bInside)
				{
					DrawInside(Into, Self, Face, Flat, Tone, Cuts, Detail == EDetail::Full);
					return;
				}
				Cuts.Sort();
				int32 Before[2] = { INDEX_NONE, INDEX_NONE };
				double Last = 0.0;
				for (const double S : Cuts)
				{
					if (Before[0] != INDEX_NONE && S - Last < 0.05)
					{
						continue;
					}
					const FVector Low = Place(S, Face.Low(S), 0.0);
					const FVector High = Place(S, Face.High(S), 0.0);
					const float Run = Face.RunAt(S);
					const int32 Here[2] = { Point(Into, Self, Low, Low, Face.N, Face.N, Flat, Tone, 1.f, false, Run), Point(Into, Self, High, High, Face.N, Face.N, Flat, Tone, 1.f, false, Run) };
					if (Before[0] != INDEX_NONE)
					{
						Into.AddQuad(Finish.Section, Before[0], Here[0], Here[1], Before[1], FVector3f(Face.N));
					}
					Before[0] = Here[0];
					Before[1] = Here[1];
					Last = S;
				}
				return;
			}
			const double Shift = FVector::DotProduct(Face.Base - Lay.Ref, Lay.DU) + Lay.U0;
			const bool bLevel = Profile == EProfile::Slats;
			const double Deepest = FMath::Min(2.5, Thickness(Self, Face.N) * 0.3);
			const TArray<FStation> Stations = StationsOf(Face, Profile, bLevel ? 0.0 : Shift, Deepest, Detail);
			for (int32 Index = 0; Index + 1 < Stations.Num(); ++Index)
			{
				const FStation& A = Stations[Index];
				const FStation& B = Stations[Index + 1];
				const double Run = B.S - A.S;
				const double Fall = B.Depth - A.Depth;
				if (Run < 0.01 && FMath::Abs(Fall) < 0.01)
				{
					continue;
				}
				const FVector Normal = (Face.N * Run + Face.S * Fall).GetSafeNormal();
				// A rolled sheet turns softly at its bends: the flats lean a little to either edge.
				const double Lean = Profile == EProfile::Boards ? 0.12 : 0.22;
				const bool bFlat = FMath::Abs(Fall) < 0.3;
				const FVector NormalA = bFlat ? (Normal - Face.S * Lean * (A.Depth > 0.6 ? -1.0 : 1.0)).GetSafeNormal() : Normal;
				const FVector NormalB = bFlat ? (Normal + Face.S * Lean * (B.Depth > 0.6 ? -1.0 : 1.0)).GetSafeNormal() : Normal;
				const FLay Here = Profile == EProfile::Boards ? UprightBoards(Lay, Face, B.Board, Shift) : Lay;
				const float BoardTone = Profile == EProfile::Boards ? 0.72f + 0.28f * Chance(B.Board, 11) : Tone;
				const double LowA = Face.Low(A.S);
				const double LowB = Face.Low(B.S);
				const double HighA = Face.High(A.S);
				const double HighB = Face.High(B.S);
				if (HighA - LowA < 0.05 && HighB - LowB < 0.05)
				{
					continue;
				}
				auto Corner = [&](const FStation& Station, double R, const FVector& Bent)
				{
					FLay Round = Here;
					Round.U0 += Station.Slip;
					// The ribs stand close enough together to shade a room's upright corners from their own lines.
					const double Away = FMath::Min(Face.bMeets[0] ? Station.S - Face.S0 : CornerReach, Face.bMeets[1] ? Face.S1 - Station.S : CornerReach);
					const float Open = Station.Open * static_cast<float>(FMath::Lerp(0.55, 1.0, FMath::Clamp(Away / CornerReach, 0.0, 1.0)));
					return Point(Into, Self, Place(Station.S, R, Station.Depth), Place(Station.S, R, 0.0), Face.N, Bent, Round, BoardTone, Open, false, Face.RunAt(Station.S));
				};
				Into.AddQuad(Finish.Section, Corner(A, LowA, NormalA), Corner(B, LowB, NormalB), Corner(B, HighB, NormalB), Corner(A, HighA, NormalA), FVector3f(Normal));
				if (Detail != EDetail::Full || (A.Depth < 0.6 && B.Depth < 0.6))
				{
					continue;
				}
				// The sheet's cut ends, unless it runs on into the part over or under it.
				for (const bool bTop : { false, true })
				{
					const double EndA = bTop ? HighA : LowA;
					const double EndB = bTop ? HighB : LowB;
					const FVector Facing = Face.R * (bTop ? -1.0 : 1.0);
					const FVector Beyond = Place((A.S + B.S) * 0.5, (EndA + EndB) * 0.5, 0.5) - Facing * 3.0;
					const int32 Next = PartAt(Beyond, Self, 0.0);
					if (Next != INDEX_NONE && Finishes[Next].Section == Finish.Section)
					{
						continue;
					}
					auto Lip = [&](double S, double R, double Depth) { return Point(Into, Self, Place(S, R, Depth), Place(S, R, 0.0), Face.N, Facing, Here, BoardTone, 0.5f, false); };
					Into.AddQuad(Finish.Section, Lip(A.S, EndA, 0.0), Lip(B.S, EndB, 0.0), Lip(B.S, EndB, B.Depth), Lip(A.S, EndA, A.Depth), FVector3f(Facing));
				}
			}
		}

		/**
		 * A room's wall, floor or ceiling: cut near the edges it meets another at, and darker toward them, as the corners of
		 * a room see less of its windows. Nothing on the phone draws that; flat to its edges a room read as a paper box.
		 */
		void DrawInside(FIronveilMeshBuilder& Into, int32 Self, const FFace& Face, const FLay& Lay, float Tone, TArray<double> Cuts, bool bClose) const
		{
			// From across the street one step of shade does for a corner; the second costs as many triangles again.
			constexpr double Near = 14.0;
			constexpr double Reach = CornerReach;
			const double Low = Face.Low(0.0);
			const double High = Face.High(0.0);
			auto Shaded = [bClose](TArray<double>& Lines, double From, double To, bool bFrom, bool bTo)
			{
				for (const double In : { Near, Reach })
				{
					if (In == Near && !bClose)
					{
						continue;
					}
					if (bFrom && From + In < To - 4.0)
					{
						Lines.Add(From + In);
					}
					if (bTo && To - In > From + 4.0)
					{
						Lines.Add(To - In);
					}
				}
				Lines.Sort();
				// A face's two edges always stay: a curtain's rod and a window's lining are narrower than this.
				for (int32 Line = Lines.Num() - 1; Line > 0 && Lines.Num() > 2; --Line)
				{
					if (Lines[Line] - Lines[Line - 1] < 4.0)
					{
						// The face's own edges stay; what falls beside them goes.
						Lines.RemoveAt(Line == Lines.Num() - 1 ? Line - 1 : Line);
					}
				}
			};
			TArray<double> Rows = { Low, High };
			Shaded(Cuts, Face.S0, Face.S1, Face.bMeets[0], Face.bMeets[1]);
			Shaded(Rows, Low, High, Face.bMeets[2], Face.bMeets[3]);
			if (Cuts.Num() < 2 || Rows.Num() < 2)
			{
				return;
			}
			Cuts[0] = Face.S0;
			Rows[0] = Low;
			// Lines often enough for the light to fall off from the windows to the far corner (DayAt).
			auto Spread = [bClose](TArray<double>& Lines)
			{
				const double Most = bClose ? 230.0 : 520.0;
				for (int32 Line = Lines.Num() - 2; Line >= 0; --Line)
				{
					const double Gap = Lines[Line + 1] - Lines[Line];
					const double Start = Lines[Line];
					for (int32 Part = FMath::CeilToInt(Gap / Most) - 1; Part > 0; --Part)
					{
						Lines.Insert(Start + Gap * Part / FMath::CeilToInt(Gap / Most), Line + 1);
					}
				}
			};
			if (Openings.Num() > 0)
			{
				Spread(Cuts);
				Spread(Rows);
			}
			auto Light = [bClose](double Away)
			{
				if (!bClose)
				{
					return FMath::Lerp(0.56, 1.0, FMath::Min(Away / Reach, 1.0));
				}
				return Away < Near ? FMath::Lerp(0.42, 0.66, Away / Near) : FMath::Lerp(0.66, 1.0, FMath::Min((Away - Near) / (Reach - Near), 1.0));
			};
			TArray<int32> Points;
			for (const double S : Cuts)
			{
				for (const double R : Rows)
				{
					double Open = 1.0;
					const double Away[4] = { S - Face.S0, Face.S1 - S, R - Low, High - R };
					for (int32 Edge = 0; Edge < 4; ++Edge)
					{
						Open *= Face.bMeets[Edge] ? Light(FMath::Max(Away[Edge], 0.0)) : 1.0;
					}
					const FVector At = Face.Base + Face.S * S + Face.R * R;
					Points.Add(Point(Into, Self, At, At, Face.N, Face.N, Lay, Tone, static_cast<float>(FMath::Max(Open, 0.3)), false));
				}
			}
			const int32 Across = Rows.Num();
			for (int32 Column = 0; Column + 1 < Cuts.Num(); ++Column)
			{
				for (int32 Row = 0; Row + 1 < Across; ++Row)
				{
					const int32 From = Column * Across + Row;
					Into.AddQuad(Finishes[Self].Section, Points[From], Points[From + Across], Points[From + Across + 1], Points[From + 1], FVector3f(Face.N));
				}
			}
		}

		/** Boarding stands upright: the grain runs up the wall, each board from a plank and a place of its own. */
		static FLay UprightBoards(const FLay& Lay, const FFace& Face, int32 Board, double Shift)
		{
			FLay Up = Lay;
			Up.Ref = Face.Base;
			Up.DU = -Lay.DV;
			Up.DV = Lay.DU;
			const int32 Row = FMath::FloorToInt(Chance(Board, 21) * IronveilMapWallArt::PlankRows);
			Up.U0 = FMath::FloorToDouble(Chance(Board, 22) * 900.f);
			Up.V0 = Shift + (Row - Board) * IronveilMapWallArt::PlankRow;
			return Up;
		}

		double Thickness(int32 Self, const FVector& Normal) const
		{
			const FTransform& Transform = Scene.Pieces[Self].Transform;
			const FVector Size = Transform.GetScale3D().GetAbs() * 100.0;
			const FVector Local = Transform.GetRotation().UnrotateVector(Normal).GetAbs();
			return Local.X > 0.7 ? Size.X : (Local.Y > 0.7 ? Size.Y : Size.Z);
		}

		/** Whether a face in a sheeted, boarded or slatted look is an upright one wide enough to show it. */
		bool Profiled(int32 Self, const FFace& Face) const
		{
			const FFinish& Finish = Finishes[Self];
			return !Finish.bPlain && !Finish.bSmall && Finish.Skin.Profile != EProfile::Flat && FMath::Abs(Face.N.Z) < 0.3 && Face.S1 - Face.S0 > 8.0
				&& Thickness(Self, Face.N) > 2.5 && Face.S1 - Face.S0 > Thickness(Self, Face.N) * 0.5;
		}

		/** Too small to be missed from as far as a LOD is seen. */
		bool Drops(int32 Self, int32 LOD) const
		{
			const FVector Size = Scene.Pieces[Self].Transform.GetScale3D().GetAbs() * 100.0;
			TArray<double, TInlineAllocator<3>> Sides = { Size.X, Size.Y, Size.Z };
			Sides.Sort();
			if (LOD > 1 && Sides[2] > 150.0 && Sides[1] >= 4.0)
			{
				// A long brace stays to the end: a lattice tower is its braces, and against the sky they are seen from anywhere.
				const int32 Long = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : (Size.Y >= Size.Z ? 1 : 2);
				FVector Axis = FVector::ZeroVector;
				Axis[Long] = 1.0;
				const double Rise = FMath::Abs(Scene.Pieces[Self].Transform.GetRotation().RotateVector(Axis).Z);
				if (Rise > 0.1 && Rise < 0.98)
				{
					return false;
				}
			}
			return LOD > 0 && Sides[1] < (LOD == 1 ? 3.5 : 9.0);
		}

		void DrawBox(int32 Self)
		{
			const FPiece& Piece = Scene.Pieces[Self];
			const FVector Half = Piece.Transform.GetScale3D().GetAbs() * 50.0;
			const FVector Center = Piece.Transform.GetLocation();
			const FQuat Rotation = Piece.Transform.GetRotation();
			FVector Axes[3];
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				FVector Unit = FVector::ZeroVector;
				Unit[Axis] = 1.0;
				Axes[Axis] = Rotation.RotateVector(Unit);
			}
			// Bevels only on the edges that stand free: where another part carries either face on past the edge (a wall's next
			// length, the gable on an end wall, a sill let into the jamb), one would cut a groove along the joint.
			const double Thinnest = 2.0 * Half.GetMin();
			const double Bevel = Thinnest < 2.5 ? 0.0 : (Thinnest < 5.0 ? 0.5 : (Thinnest < 12.0 ? 1.0 : 1.8));
			bool Free[3][2][2] = {};
			for (int32 Run = 0; Run < 3 && Bevel > 0.0; ++Run)
			{
				const int32 Low = Run == 0 ? 1 : 0;
				const int32 High = Run == 2 ? 1 : 2;
				for (int32 LowSide = 0; LowSide < 2; ++LowSide)
				{
					for (int32 HighSide = 0; HighSide < 2; ++HighSide)
					{
						const FVector OutLow = Axes[Low] * (LowSide ? 1.0 : -1.0);
						const FVector OutHigh = Axes[High] * (HighSide ? 1.0 : -1.0);
						const double InLow = FMath::Min(2.0, Half[Low] * 0.5);
						const double InHigh = FMath::Min(2.0, Half[High] * 0.5);
						bool bJoined = false;
						for (const double Share : { -0.6, 0.0, 0.6 })
						{
							const FVector Edge = Center + Axes[Run] * (Share * Half[Run]) + OutLow * Half[Low] + OutHigh * Half[High];
							bJoined |= PartAt(Edge + OutLow * 2.0 - OutHigh * InHigh, Self, 1.0) != INDEX_NONE || PartAt(Edge + OutHigh * 2.0 - OutLow * InLow, Self, 1.0) != INDEX_NONE;
						}
						Free[Run][LowSide][HighSide] = !bJoined;
					}
				}
			}
			auto IsFree = [&Free](int32 A, int32 SideA, int32 B, int32 SideB)
			{
				const int32 Run = 3 - A - B;
				return A < B ? Free[Run][SideA][SideB] : Free[Run][SideB][SideA];
			};
			// Something flush on top lets the rain's height follow its slope (a gable's): a cut every metre.
			const bool bTopped = PartAt(Center + FVector(0.0, 0.0, FMath::Abs(Axes[2].Z) * Half.Z + 3.0), Self, 1.0) != INDEX_NONE;
			for (int32 LOD = 0; LOD < LODCount; ++LOD)
			{
				if (Drops(Self, LOD))
				{
					continue;
				}
				const double Cut = LOD == 0 ? Bevel : 0.0;
				FIronveilMeshBuilder& Into = Out.LODs[LOD];
				bool Hidden[3][2] = {};
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					int32 Rise = Axis == 0 ? 1 : 0;
					int32 Across = Axis == 2 ? 1 : 2;
					if (FMath::Abs(Axes[Across].Z) > FMath::Abs(Axes[Rise].Z))
					{
						Swap(Rise, Across);
					}
					for (int32 Side = 0; Side < 2; ++Side)
					{
						FFace Face;
						Face.N = Axes[Axis] * (Side ? 1.0 : -1.0);
						Face.R = Axes[Rise] * (Axes[Rise].Z < -0.001 ? -1.0 : 1.0);
						Face.S = FVector::CrossProduct(Face.R, Face.N);
						Face.Base = Center + Face.N * Half[Axis];
						const int32 RiseUp = FVector::DotProduct(Face.R, Axes[Rise]) > 0.0 ? 1 : 0;
						const int32 AcrossUp = FVector::DotProduct(Face.S, Axes[Across]) > 0.0 ? 1 : 0;
						Face.S0 = -Half[Across] + (IsFree(Axis, Side, Across, 1 - AcrossUp) ? Cut : 0.0);
						Face.S1 = Half[Across] - (IsFree(Axis, Side, Across, AcrossUp) ? Cut : 0.0);
						const double Low = -Half[Rise] + (IsFree(Axis, Side, Rise, 1 - RiseUp) ? Cut : 0.0);
						const double High = Half[Rise] - (IsFree(Axis, Side, Rise, RiseUp) ? Cut : 0.0);
						Face.Low = [Low](double) { return Low; };
						Face.High = [High](double) { return High; };
						Hidden[Axis][Side] = Covered(Self, Face);
						if (Hidden[Axis][Side])
						{
							continue;
						}
						const bool bProfiled = Profiled(Self, Face);
						FeatherEnds(Self, Face);
						FindCorners(Self, Face);
						if (bTopped && FMath::Abs(Face.N.Z) < 0.3 && LOD < 2)
						{
							for (double At = Face.S0 + 100.0; At < Face.S1 - 50.0; At += 100.0)
							{
								Face.Breaks.Add(At);
							}
						}
						if (bProfiled && Finishes[Self].Skin.Profile == EProfile::Slats && LOD < 2)
						{
							// Slats lie level: the relief turns up the face instead of along it.
							FFace Turned = Face;
							Turned.S = Face.R;
							Turned.R = FVector::CrossProduct(Face.N, Face.R);
							Turned.S0 = Low;
							Turned.S1 = High;
							const bool bSame = FVector::DotProduct(Turned.R, Face.S) > 0.0;
							const double Left = bSame ? Face.S0 : -Face.S1;
							const double Right = bSame ? Face.S1 : -Face.S0;
							Turned.Low = [Left](double) { return Left; };
							Turned.High = [Right](double) { return Right; };
							DrawSlats(LOD, Self, Turned, Face);
							continue;
						}
						DrawFace(LOD, Self, Face, bProfiled);
					}
				}
				if (Cut <= 0.0)
				{
					continue;
				}
				// The cut edges, turning from one face to the other, and the corners where they meet.
				auto CornerOn = [&](int32 Axis, const int32 (&Sides)[3])
				{
					FVector At = Center;
					for (int32 Other = 0; Other < 3; ++Other)
					{
						const double In = Other != Axis && IsFree(Axis, Sides[Axis], Other, Sides[Other]) ? Cut : 0.0;
						At += Axes[Other] * ((Sides[Other] ? 1.0 : -1.0) * (Half[Other] - In));
					}
					return At;
				};
				for (int32 Run = 0; Run < 3; ++Run)
				{
					const int32 A = Run == 0 ? 1 : 0;
					const int32 B = Run == 2 ? 1 : 2;
					for (int32 SideA = 0; SideA < 2; ++SideA)
					{
						for (int32 SideB = 0; SideB < 2; ++SideB)
						{
							if (!Free[Run][SideA][SideB] || (Hidden[A][SideA] && Hidden[B][SideB]))
							{
								continue;
							}
							const FVector NormalA = Axes[A] * (SideA ? 1.0 : -1.0);
							const FVector NormalB = Axes[B] * (SideB ? 1.0 : -1.0);
							int32 Sides[3];
							Sides[A] = SideA;
							Sides[B] = SideB;
							int32 Corners[4];
							for (int32 End = 0; End < 2; ++End)
							{
								Sides[Run] = End;
								const FVector OnA = CornerOn(A, Sides);
								const FVector OnB = CornerOn(B, Sides);
								const FVector Facing = FMath::Abs(NormalA.Z) < FMath::Abs(NormalB.Z) ? NormalA : NormalB;
								const FVector S = Axes[Run];
								const FLay Lay = LayOn(Self, Facing, FMath::Abs(S.Z) > 0.7 ? FVector::CrossProduct(FVector::UpVector, Facing).GetSafeNormal() : S * (FVector::DotProduct(FVector::CrossProduct(FVector::UpVector, Facing), S) < 0.0 ? -1.0 : 1.0),
									FMath::Abs(Facing.Z) > 0.7 ? FVector::CrossProduct(Facing, S) : FVector::UpVector);
								const float Tone = Finishes[Self].Skin.Grain == EGrain::Along ? 0.86f + 0.14f * Chance(Self, 3) : 0.95f;
								Corners[End * 2] = Point(Into, Self, OnA, OnA, NormalA, NormalA, Lay, Tone, 1.f, true);
								Corners[End * 2 + 1] = Point(Into, Self, OnB, OnB, NormalB, NormalB, Lay, Tone, 1.f, true);
							}
							Into.AddQuad(Finishes[Self].Section, Corners[0], Corners[1], Corners[3], Corners[2], FVector3f((NormalA + NormalB).GetSafeNormal()));
						}
					}
				}
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					const int32 Sides[3] = { Corner & 1, (Corner >> 1) & 1, (Corner >> 2) & 1 };
					if (!IsFree(0, Sides[0], 1, Sides[1]) || !IsFree(1, Sides[1], 2, Sides[2]) || !IsFree(0, Sides[0], 2, Sides[2]))
					{
						continue;
					}
					int32 Points[3];
					FVector Facing = FVector::ZeroVector;
					for (int32 Axis = 0; Axis < 3; ++Axis)
					{
						const FVector Normal = Axes[Axis] * (Sides[Axis] ? 1.0 : -1.0);
						const FVector At = CornerOn(Axis, Sides);
						Facing += Normal;
						FLay Lay;
						Lay.Ref = Out.Origin;
						Points[Axis] = Point(Into, Self, At, At, Normal, Normal, Lay, 0.95f, 1.f, true);
					}
					Into.AddTriangle(Finishes[Self].Section, Points[0], Points[1], Points[2], FVector3f(Facing.GetSafeNormal()));
				}
			}
		}

		/** A roller door's face: the slats' relief up it, the pattern as on any wall. */
		void DrawSlats(int32 LOD, int32 Self, const FFace& Turned, const FFace& Upright)
		{
			FIronveilMeshBuilder& Into = Out.LODs[LOD];
			const FLay Lay = LayOn(Self, Upright.N, Upright.S, Upright.R);
			const double Deepest = FMath::Min(2.0, Thickness(Self, Upright.N) * 0.3);
			const TArray<FStation> Stations = StationsOf(Turned, EProfile::Slats, 0.0, Deepest, static_cast<EDetail>(LOD));
			for (int32 Index = 0; Index + 1 < Stations.Num(); ++Index)
			{
				const FStation& A = Stations[Index];
				const FStation& B = Stations[Index + 1];
				const FVector Normal = (Turned.N * (B.S - A.S) + Turned.S * (B.Depth - A.Depth)).GetSafeNormal();
				if (Normal.IsNearlyZero())
				{
					continue;
				}
				const double Tone = 0.88 + 0.07 * Chance(FMath::FloorToInt((A.S + B.S) / 16.0), 41);
				auto Corner = [&](const FStation& Station, double R)
				{
					const FVector Flat = Turned.Base + Turned.S * Station.S + Turned.R * R;
					return Point(Into, Self, Flat - Turned.N * Station.Depth, Flat, Turned.N, Normal, Lay, static_cast<float>(Tone), Station.Open, false);
				};
				Into.AddQuad(Finishes[Self].Section, Corner(A, Turned.Low(A.S)), Corner(B, Turned.Low(B.S)), Corner(B, Turned.High(B.S)), Corner(A, Turned.High(A.S)), FVector3f(Normal));
			}
		}

		void DrawPrism(int32 Self)
		{
			const FTransform& Transform = Scene.Pieces[Self].Transform;
			const FVector Size = Transform.GetScale3D().GetAbs() * 100.0;
			const FVector X = Transform.GetRotation().RotateVector(FVector::ForwardVector);
			const FVector Y = Transform.GetRotation().RotateVector(FVector::RightVector);
			const FVector Z = Transform.GetRotation().RotateVector(FVector::UpVector);
			const FVector Foot = Transform.GetLocation();
			TArray<FFace, TInlineAllocator<5>> Faces;
			const double SlopeLength = FMath::Sqrt(FMath::Square(Size.Y * 0.5) + FMath::Square(Size.Z));
			for (const double Side : { -1.0, 1.0 })
			{
				FFace Slope;
				Slope.N = (Y * Side * Size.Z + Z * Size.Y * 0.5).GetSafeNormal();
				Slope.R = (Z * Size.Z - Y * Side * Size.Y * 0.5).GetSafeNormal();
				Slope.S = FVector::CrossProduct(Slope.R, Slope.N);
				Slope.Base = Foot + Y * Side * Size.Y * 0.5;
				Slope.S0 = -Size.X * 0.5;
				Slope.S1 = Size.X * 0.5;
				Slope.Low = [](double) { return 0.0; };
				Slope.High = [SlopeLength](double) { return SlopeLength; };
				Faces.Add(Slope);
				FFace End;
				End.N = X * Side;
				End.R = Z;
				End.S = FVector::CrossProduct(End.R, End.N);
				End.Base = Foot + X * Side * Size.X * 0.5;
				End.S0 = -Size.Y * 0.5;
				End.S1 = Size.Y * 0.5;
				End.Low = [](double) { return 0.0; };
				End.High = [Rise = Size.Z, Reach = Size.Y * 0.5](double S) { return FMath::Max(Rise * (1.0 - FMath::Abs(S) / Reach), 0.0); };
				End.Breaks = { 0.0 };
				Faces.Add(End);
			}
			FFace Under;
			Under.N = -Z;
			Under.R = Y;
			Under.S = FVector::CrossProduct(Under.R, Under.N);
			Under.Base = Foot;
			Under.S0 = -Size.X * 0.5;
			Under.S1 = Size.X * 0.5;
			Under.Low = [Reach = Size.Y * 0.5](double) { return -Reach; };
			Under.High = [Reach = Size.Y * 0.5](double) { return Reach; };
			Faces.Add(Under);
			for (const FFace& Face : Faces)
			{
				if (Covered(Self, Face))
				{
					continue;
				}
				const bool bProfiled = Profiled(Self, Face) && Finishes[Self].Skin.Profile != EProfile::Slats;
				for (int32 LOD = 0; LOD < LODCount; ++LOD)
				{
					if (!Drops(Self, LOD))
					{
						DrawFace(LOD, Self, Face, bProfiled);
					}
				}
			}
		}

		void DrawCylinder(int32 Self)
		{
			const FTransform& Transform = Scene.Pieces[Self].Transform;
			const FVector Scale = Transform.GetScale3D().GetAbs().ComponentMax(FVector(0.001));
			const FVector Axis = Transform.GetRotation().RotateVector(FVector::UpVector);
			const double Radius = 50.0 * FMath::Max(Scale.X, Scale.Y);
			const bool bAlong = Finishes[Self].Skin.Grain == EGrain::Along;
			const double Start = FMath::FloorToDouble(Chance(Self, 1) * 900.f);
			for (int32 LOD = 0; LOD < LODCount; ++LOD)
			{
				if (Drops(Self, LOD))
				{
					continue;
				}
				FIronveilMeshBuilder& Into = Out.LODs[LOD];
				const int32 Sides = LOD == 0 ? (Radius < 2.0 ? 6 : (Radius < 8.0 ? (bAlong && Radius > 4.0 ? 20 : 8) : (Radius < 25.0 ? (bAlong ? 22 : 18) : 24))) : (LOD == 1 ? (Radius < 25.0 ? 8 : 12) : 5);
				int32 Before[2] = { INDEX_NONE, INDEX_NONE };
				FVector Last = FVector::ZeroVector;
				for (int32 Side = 0; Side <= Sides; ++Side)
				{
					const double Angle = UE_TWO_PI * Side / Sides;
					const FVector Unit(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
					const FVector Normal = Transform.GetRotation().RotateVector(Unit / Scale).GetSafeNormal();
					FLay Lay;
					Lay.Ref = Transform.TransformPosition(FVector(Unit.X * 50.0, Unit.Y * 50.0, 0.0));
					const FVector Round = FVector::CrossProduct(Axis, Normal);
					Lay.DU = bAlong ? Axis : Round;
					Lay.DV = bAlong ? Round : -Axis;
					Lay.U0 = Start + (bAlong ? 0.0 : Angle * Radius);
					Lay.V0 = Start + (bAlong ? Angle * Radius : 0.0);
					int32 Here[2];
					for (int32 End = 0; End < 2; ++End)
					{
						const FVector At = Transform.TransformPosition(FVector(Unit.X * 50.0, Unit.Y * 50.0, End ? 50.0 : -50.0));
						Here[End] = Point(Into, Self, At, At, Normal, Normal, Lay, 0.95f, 1.f, false);
					}
					if (Before[0] != INDEX_NONE)
					{
						Into.AddQuad(Finishes[Self].Section, Before[0], Here[0], Here[1], Before[1], FVector3f((Normal + Last).GetSafeNormal()));
					}
					Before[0] = Here[0];
					Before[1] = Here[1];
					Last = Normal;
				}
				for (const double End : { -1.0, 1.0 })
				{
					const FVector Normal = Axis * End;
					const FVector Middle = Transform.TransformPosition(FVector(0.0, 0.0, 50.0 * End));
					const int32 Lid = PartAt(Middle + Normal * 0.3, Self, 0.0);
					if (Radius < 1.0 || LOD == 2 || (Lid != INDEX_NONE && Thickness(Lid, Normal) > 1.0 && PartAt(Middle + Normal * 0.3 + Transform.GetRotation().RotateVector(FVector(Radius * 0.95, 0.0, 0.0)), Self, 0.0) == Lid
						&& PartAt(Middle + Normal * 0.3 - Transform.GetRotation().RotateVector(FVector(Radius * 0.95, 0.0, 0.0)), Self, 0.0) == Lid))
					{
						continue;
					}
					if (bAlong && Radius > 3.0)
					{
						// A sawn log's end: the grain laid round it, so the planks' lines close into rings.
						for (int32 Side = 0; Side < Sides; ++Side)
						{
							FVector Rims[2];
							for (int32 Edge = 0; Edge < 2; ++Edge)
							{
								const double Angle = UE_TWO_PI * (Side + Edge) / Sides;
								Rims[Edge] = Transform.TransformPosition(FVector(FMath::Cos(Angle) * 50.0, FMath::Sin(Angle) * 50.0, 50.0 * End));
							}
							FLay Ring;
							Ring.Ref = Middle;
							Ring.DV = ((Rims[0] + Rims[1]) * 0.5 - Middle).GetSafeNormal();
							Ring.DU = FVector::CrossProduct(Normal, Ring.DV);
							Ring.U0 = Start + Side * 3.0;
							Ring.V0 = FMath::FloorToDouble(Chance(Self, 2) * IronveilMapWallArt::PlankRows) * IronveilMapWallArt::PlankRow;
							const int32 Heart = Point(Into, Self, Middle, Middle, Normal, Normal, Ring, 0.86f, 1.f, false);
							const int32 From = Point(Into, Self, Rims[0], Rims[0], Normal, Normal, Ring, 1.f, 1.f, false);
							const int32 To = Point(Into, Self, Rims[1], Rims[1], Normal, Normal, Ring, 1.f, 1.f, false);
							Into.AddTriangle(Finishes[Self].Section, Heart, From, To, FVector3f(Normal));
						}
						continue;
					}
					FLay Lay;
					Lay.Ref = Middle;
					Lay.DU = Transform.GetRotation().RotateVector(FVector::ForwardVector);
					Lay.DV = FVector::CrossProduct(Lay.DU, Normal);
					Lay.U0 = Start;
					Lay.V0 = Start;
					const int32 Hub = Point(Into, Self, Middle, Middle, Normal, Normal, Lay, 0.95f, 1.f, false);
					int32 Rim = INDEX_NONE;
					for (int32 Side = 0; Side <= Sides; ++Side)
					{
						const double Angle = UE_TWO_PI * Side / Sides;
						const FVector At = Transform.TransformPosition(FVector(FMath::Cos(Angle) * 50.0, FMath::Sin(Angle) * 50.0, 50.0 * End));
						const int32 Next = Point(Into, Self, At, At, Normal, Normal, Lay, 0.95f, 1.f, false);
						if (Rim != INDEX_NONE)
						{
							Into.AddTriangle(Finishes[Self].Section, Hub, Rim, Next, FVector3f(Normal));
						}
						Rim = Next;
					}
				}
			}
		}

		const FParts& Scene;
		FDrawn& Out;
		TArray<FFinish> Finishes;
		/** Every part's box, then the others'. */
		TArray<FBox> Bounds;
		/** Which of the bounds are wide enough to shelter what lies under them. */
		TArray<bool> Covers;
		TMap<FIntVector, TArray<int32>> Grid;
		TMap<FIntPoint, TArray<int32>> Plan;
		/** The faces asked for so far, by part and the way they look (Indoors). */
		mutable TMap<TPair<int32, FIntVector>, bool> Inside;
		TArray<FOpening> Openings;
		/** DayAt's answers so far: the levels of detail and neighbouring faces ask at the same points. */
		mutable TMap<TPair<FIntVector, FIntVector>, float> Days;
		/** The way the building lies: its largest part's length. */
		FVector Along = FVector::ForwardVector;
	};
}

void IronveilMapMerge::Draw(const FParts& Scene, FDrawn& Out, bool bAtOrigin)
{
	IronveilMapMergeDetail::FDrawing(Scene, Out, bAtOrigin).Run();
}

UStaticMesh* IronveilMapMerge::Save(const FString& PackageName, const FDrawn& Drawn, EIronveilMeshCollision Collision, const FIronveilMeshCollisionShapes& Shapes)
{
	TArray<const FIronveilMeshBuilder*> LODs;
	for (const FIronveilMeshBuilder& LOD : Drawn.LODs)
	{
		LODs.Add(&LOD);
	}
	// By distance, whatever the size of the whole: what a level leaves out is under two pixels wide where it takes over, at
	// 30 m and at 80.
	const float Radius = Drawn.LODs[0].GetBounds().GetExtent().Size();
	auto ScreenAt = [Radius](float Distance) { return FMath::Min(1.78f * Radius / Distance, 0.95f); };
	return IronveilMeshAssets::SaveStaticMesh(PackageName, LODs, { 1.f, ScreenAt(3000.f), FMath::Min(ScreenAt(8000.f), ScreenAt(3000.f) * 0.6f) }, Drawn.Materials, Collision, Shapes, -1, /*bFullPrecisionUVs*/ true);
}
