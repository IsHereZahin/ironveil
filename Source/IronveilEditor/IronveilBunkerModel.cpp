#include "IronveilBunkerModel.h"

#include "Animation/Skeleton.h"
#include "BoneWeights.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "IronveilBunkerLook.h"
#include "IronveilEditorAssets.h"
#include "IronveilMeshBuilder.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Serialization/MemoryReader.h"
#include "SkeletalMeshAttributes.h"
#include "StaticToSkeletalMeshConverter.h"
#include "UObject/Package.h"

namespace IronveilBunkerModelDetail
{
	using namespace IronveilBunkerModel;
	using namespace IronveilBunkerLook;

	constexpr int32 LevelCount = 3;
	/** Where the second and the third level take over (m), and how high a ball of 1 m radius stands on the screen 1 m off (the engine's measure, at the game's view). */
	constexpr float LevelsFrom[] = { 0.f, 100.f, 250.f };
	constexpr float BallAtOneMetre = 1.77f;

	constexpr int32 FileVersion = 1;

	/** What is drawn at once; the first six are SM_Bunker's sections, in this order. */
	enum EPiece
	{
		Shell,
		Works,
		Wire,
		Mound,
		Rocks,
		Paving,
		Sections,
		Gate = Sections,
		Glow,
		Barrier,
	};
	static_assert(Mound == HillSlot && Paving == PavingSlot);

	/** Tools/BuildBunker.py's BONES in its order, and where each stands shut (m): a leaf in its plane at its middle, a small door on its hinge. */
	struct FBone
	{
		const TCHAR* Name;
		FVector3d Place;
	};
	const FBone Bones[] = {
		{ TEXT("LeafRightInner"), { -2.6, 4.375, 0.0 } }, { TEXT("LeafRightOuter"), { -3.1, 13.125, 0.0 } },
		{ TEXT("LeafLeftInner"), { -2.6, -4.375, 0.0 } }, { TEXT("LeafLeftOuter"), { -3.1, -13.125, 0.0 } },
		{ TEXT("WicketRight"), { -3.15, 13.7, 0.0 } }, { TEXT("WicketLeft"), { -3.15, -13.7, 0.0 } } };

	/** A corner as the tool writes it (BuildBunker.py's head says what each number is). */
	struct FCorner
	{
		FVector3f Position;
		FVector3f Normal;
		FVector3f Tangent;
		FVector2f UV;
		/** How far below the ledge the rain falls from, and how high over the ground (cm). */
		FVector2f Weather;
		/** On the mound dry, earth, stony and moss; on rocks the second is how far over the soil (m), the fourth the rock's own number. */
		float Tone;
		float Openness;
		float RunOff;
		float OffEdge;
		float Paint;
		float Lamp;
		float Bone;
	};
	static_assert(sizeof(FCorner) == 20 * sizeof(float));

	struct FLevel
	{
		TArray<FCorner> Corners;
		TArray<int32> Triangles;
	};

	FString SourceFolder() { return FPaths::ProjectDir() / TEXT("Local/Sources/Made/Bunker"); }

	template <typename T>
	void ReadValues(FArchive& File, TArray<T>& Out, int32 Count)
	{
		Out.SetNumUninitialized(Count);
		File.Serialize(Out.GetData(), static_cast<int64>(Count) * sizeof(T));
	}

	/** A file's bytes behind its four letters and its version; Null when it is not such a file. */
	TUniquePtr<FMemoryReader> Open(const FString& Name, const char* Letters, TArray<uint8>& Bytes)
	{
		const bool bRead = FFileHelper::LoadFileToArray(Bytes, *(SourceFolder() / Name)) && Bytes.Num() >= 16 && FMemory::Memcmp(Bytes.GetData(), Letters, 4) == 0;
		TUniquePtr<FMemoryReader> File = bRead ? MakeUnique<FMemoryReader>(Bytes) : nullptr;
		int32 Version = 0;
		if (File)
		{
			File->Seek(4);
			*File << Version;
		}
		if (Version != FileVersion)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: %s cannot be read; run Tools/BuildBunker.py first."), *Name);
			return nullptr;
		}
		return File;
	}

	bool ReadLevel(const TCHAR* Piece, int32 Level, FLevel& Out)
	{
		const FString Name = FString::Printf(TEXT("%s_%d.piece"), Piece, Level);
		TArray<uint8> Bytes;
		const TUniquePtr<FMemoryReader> File = Open(Name, "IVBP", Bytes);
		if (!File)
		{
			return false;
		}
		int32 Corners = 0;
		int32 Triangles = 0;
		*File << Corners << Triangles;
		const bool bCounts = Corners >= 0 && Corners < int32(MAX_uint16) && Triangles >= 0 && Triangles < int32(MAX_uint16);
		if (!bCounts || File->Tell() + Corners * int64(sizeof(FCorner)) + Triangles * int64(3 * sizeof(int32)) != File->TotalSize())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: %s is not whole."), *Name);
			return false;
		}
		ReadValues(*File, Out.Corners, Corners);
		ReadValues(*File, Out.Triangles, Triangles * 3);
		return !Out.Triangles.ContainsByPredicate([Corners](int32 Corner) { return !FMath::IsWithin(Corner, 0, Corners); });
	}

	bool ReadLevels(const TCHAR* Piece, TArray<FLevel>& Out)
	{
		Out.SetNum(LevelCount);
		for (int32 Level = 0; Level < LevelCount; ++Level)
		{
			if (!ReadLevel(Piece, Level, Out[Level]))
			{
				return false;
			}
		}
		return true;
	}

	/** What stops everything, what stops only players, and the ways past both (Tools/BunkerSolids.py, write_solids). */
	struct FSolids
	{
		TArray<TArray<FVector3f>> Bodies;
		TArray<TArray<FVector3f>> Rails;
		TArray<FWay> Ways;
	};

	bool ReadSolids(FSolids& Out)
	{
		constexpr int32 MostBodies = 4096;
		constexpr int32 MostCorners = 256;
		constexpr int32 MostWays = 64;
		constexpr int32 MostLetters = 128;
		TArray<uint8> Bytes;
		const TUniquePtr<FMemoryReader> File = Open(TEXT("Bunker.solid"), "IVBS", Bytes);
		if (!File)
		{
			return false;
		}
		// Counts and all: nothing is read past the end.
		auto ReadCount = [&File](int32 Least, int32 Most, int64 Each)
		{
			int32 Count = 0;
			*File << Count;
			return !File->IsError() && FMath::IsWithinInclusive(Count, Least, Most) && File->Tell() + Count * Each <= File->TotalSize() ? Count : INDEX_NONE;
		};
		const int32 Whole = ReadCount(1, MostBodies, 4);
		const int32 Rails = ReadCount(0, MostBodies, 4);
		const int32 Ways = ReadCount(0, MostWays, 8);
		bool bWhole = Whole != INDEX_NONE && Rails != INDEX_NONE && Ways != INDEX_NONE;
		for (int32 Index = 0; bWhole && Index < Whole + Rails; ++Index)
		{
			const int32 Corners = ReadCount(4, MostCorners, sizeof(FVector3f));
			bWhole = Corners != INDEX_NONE;
			if (bWhole)
			{
				ReadValues(*File, (Index < Whole ? Out.Bodies : Out.Rails).AddDefaulted_GetRef(), Corners);
			}
		}
		for (int32 Index = 0; bWhole && Index < Ways; ++Index)
		{
			FWay& Way = Out.Ways.AddDefaulted_GetRef();
			TArray<ANSICHAR> Letters;
			TArray<FVector3f> Places;
			const int32 Length = ReadCount(1, MostLetters, 1);
			bWhole = Length != INDEX_NONE;
			if (bWhole)
			{
				ReadValues(*File, Letters, Length);
				const int32 Count = ReadCount(2, MostBodies, sizeof(FVector3f));
				bWhole = Count != INDEX_NONE;
				ReadValues(*File, Places, bWhole ? Count : 0);
			}
			Way.Name = FString::ConstructFromPtrSize(Letters.GetData(), Letters.Num());
			for (const FVector3f& Place : Places)
			{
				Way.Places.Add(FVector(Place));
			}
		}
		if (!bWhole || File->Tell() != File->TotalSize())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: Bunker.solid is not whole."));
			return false;
		}
		return true;
	}

	// -- What a corner tells the materials (IronveilBunkerLook.h).

	/** Four numbers from 0 to 1 as a material reads them: colours are kept as sRGB bytes, and read as they stand there. */
	FLinearColor AsRead(float R, float G, float B, float A)
	{
		auto Byte = [](float Value) { return static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Value, 0.f, 1.f) * 255.f)); };
		return FLinearColor(FColor(Byte(R), Byte(G), Byte(B), Byte(A)));
	}

	struct FLaid
	{
		FVector2f UV = FVector2f::ZeroVector;
		FVector2f Weather = FVector2f::ZeroVector;
		FVector2f Paint = FVector2f::ZeroVector;
		FLinearColor Color = FLinearColor::White;
	};

	/** From here on (cm) nothing falls from a ledge: indoors, and under what juts out. */
	constexpr float Indoors = 10000.f;
	/** The hall begins behind the gate's front (cm). */
	constexpr float HallFrom = -225.f;
	/** Out of the sun's reach at its first number, in it from the second on (cm, past the gate's plane in the hall). */
	constexpr float SunReaches[] = { -2000.f, -1400.f };
	/** The passage's last leg (cm): out of doors at its door, the hall's at its other end, or day and lamps met there in one straight line. */
	constexpr float PassageDoor = -4850.f;
	constexpr float PassageDeep = -4150.f;

	/** The third pair: the paint's number, up to a half on it for how much of the place is the hall's, and the light. */
	FVector2f PaintAndLight(float Paint, float Hall, float Light) { return FVector2f(Paint + 0.25f + 0.5f * Hall, Light); }

	float HallShare(const FCorner& Corner)
	{
		const bool bIndoors = Corner.Weather.X >= Indoors && Corner.Position.X < HallFrom && Corner.Paint < CastWall;
		return bIndoors ? FMath::Clamp((Corner.Position.X - PassageDoor) / (PassageDeep - PassageDoor), 0.f, 1.f) : 0.f;
	}

	FLaid LayConcrete(const FCorner& Corner)
	{
		const float Hall = HallShare(Corner);
		// Nothing runs off in there: the third number is how far the sun can reach in instead.
		const bool bSun = Corner.Paint == Bare && Corner.Weather.X >= Indoors && Corner.Position.X < HallFrom;
		const float Third = bSun ? (Corner.Position.X - SunReaches[0]) / (SunReaches[1] - SunReaches[0]) : Corner.RunOff;
		return { Corner.UV, Corner.Weather, PaintAndLight(Corner.Paint, Hall, Corner.Lamp), AsRead(Corner.Tone, Corner.Openness, Third, Corner.OffEdge) };
	}

	/** Steel's own shade: its tone, darker where little of the sky is seen. */
	float SteelTone(const FCorner& Corner) { return Corner.Tone * FMath::Lerp(0.3f, 1.f, Corner.Openness); }

	/** A lamp's glass is lit through and through; the red ones that turn only glimmer till they do (their glow is SM_Bunker_Lamps'). */
	float SteelLight(const FCorner& Corner)
	{
		constexpr float Glimmer = 0.3f;
		constexpr float WarningLampsOver = 500.f;
		if (Corner.Paint == Warm || Corner.Paint == Red)
		{
			return Corner.Paint == Red && Corner.Position.Z > WarningLampsOver && Corner.Position.X > 0.f ? Glimmer : 1.f;
		}
		return Corner.Lamp;
	}

	FLaid LayWorks(const FCorner& Corner)
	{
		// The flag's way out of the wind, which tells its two sides apart; on it the last two shades are metres from the pole and down.
		const FVector3f Blown(0.9439f, 0.3304f, 0.f);
		if (Corner.Paint == Cloth || Corner.Paint == ClothMark)
		{
			return { Corner.UV, FVector2f(Corner.RunOff, Corner.OffEdge) * 100.f, PaintAndLight(Corner.Paint, 0.f, Corner.Lamp),
				AsRead(SteelTone(Corner), 0.f, FVector3f::DotProduct(Corner.Normal, Blown) > 0.f ? 1.f : 0.f, 1.f) };
		}
		// A rod tells its radius (cm) in the bone's place; nothing of the works hangs on a bone.
		return { Corner.UV, Corner.Weather, PaintAndLight(Corner.Paint, HallShare(Corner), SteelLight(Corner)), AsRead(SteelTone(Corner), Corner.Bone / ThickestRod, 0.f, Corner.OffEdge) };
	}

	/**
	 * The gate has no colours: its shade goes into the fourth pair (Describe). The tool says which of its faces look into the hall, the sides of its
	 * rear ribs and the ends behind the shell among them: in full daylight those stood there as white lines.
	 */
	FLaid LayGate(const FCorner& Corner)
	{
		return { Corner.UV, Corner.Weather, PaintAndLight(Corner.Paint, Corner.Weather.X >= Indoors ? 1.f : 0.f, SteelLight(Corner)) };
	}

	/** The crates stand in the hall and at the hill's foot, and it is where one stands that tells it; the lattice and the fence are out of doors. */
	bool IsHallsCrate(const FVector3f& At) { return At.X < HallFrom && At.X > -3640.f && FMath::Abs(At.Y) < 1820.f && At.Z < 600.f; }

	FLaid LayMound(const FCorner& Corner)
	{
		// As the land's own corners: worn to the earth, stones in it, litter, the grass standing; the engine keeps them as the land's too.
		return { Corner.UV, FVector2f(Corner.Tone, 0.f), FVector2f::ZeroVector, FLinearColor(Corner.Openness, Corner.RunOff * Corner.Openness, 0.f, 0.f) };
	}

	FLaid Lay(EPiece Piece, const FCorner& Corner)
	{
		switch (Piece)
		{
		case Works:
			return LayWorks(Corner);
		case Wire:
			return { Corner.UV, FVector2f::ZeroVector, PaintAndLight(0.f, IsHallsCrate(Corner.Position) ? 1.f : 0.f, Corner.Lamp), AsRead(Corner.Tone, 1.f, 1.f, 1.f) };
		case Mound:
			return LayMound(Corner);
		case Rocks:
			return { Corner.UV, FVector2f(0.f, Corner.Openness * 100.f), FVector2f(Bare + 0.25f, Corner.Lamp), AsRead(Corner.Tone, 1.f, 1.f, Corner.OffEdge) };
		case Paving:
			return { Corner.UV, FVector2f(Corner.Lamp, 0.f) };
		case Gate:
			return LayGate(Corner);
		default:
			return LayConcrete(Corner);
		}
	}

	/** Which way the texture's V runs from normal and tangent: down on anything that stands. */
	float BinormalSign(const FCorner& Corner)
	{
		return FVector3f::CrossProduct(Corner.Normal.GetSafeNormal(), Corner.Tangent.GetSafeNormal()).Z > 0.001f ? -1.f : 1.f;
	}

	// -- What stands still.

	void AddTriangles(FIronveilMeshBuilder& Mesh, int32 Section, const FLevel& Level, int32 First)
	{
		for (int32 Index = 0; Index < Level.Triangles.Num(); Index += 3)
		{
			const int32* const Corners = &Level.Triangles[Index];
			const FVector3f Facing = Level.Corners[Corners[0]].Normal + Level.Corners[Corners[1]].Normal + Level.Corners[Corners[2]].Normal;
			Mesh.AddTriangle(Section, First + Corners[0], First + Corners[1], First + Corners[2], Facing);
		}
	}

	void AddPiece(FIronveilMeshBuilder& Mesh, int32 Section, EPiece Piece, const FLevel& Level)
	{
		const int32 First = Mesh.NumVertices();
		const FVector3f Gentle = Piece == Mound ? FVector3f(TurfGentle, TurfGentle, 1.f) : FVector3f::OneVector;
		for (const FCorner& Corner : Level.Corners)
		{
			const FLaid Laid = Lay(Piece, Corner);
			const int32 Vertex = Mesh.AddVertex(Corner.Position, Corner.Normal * Gentle, Laid.Color, Laid.UV);
			Mesh.SetTangent(Vertex, Corner.Tangent, BinormalSign(Corner));
			Mesh.SetData(Vertex, Laid.Weather);
			Mesh.SetChannel(2, Vertex, Laid.Paint);
		}
		AddTriangles(Mesh, Section, Level, First);
	}

	/** The levels' shares of the screen for a mesh that reaches so far round its middle (cm). */
	TArray<float> ScreenSizes(float Reach)
	{
		TArray<float> Sizes;
		for (int32 Level = 1; Level < LevelCount; ++Level)
		{
			Sizes.Add(BallAtOneMetre * Reach / 100.f / LevelsFrom[Level]);
		}
		Sizes.Insert(2.f * Sizes[0], 0);
		return Sizes;
	}

	TArray<const FIronveilMeshBuilder*> PointersTo(const TArray<FIronveilMeshBuilder>& Levels)
	{
		TArray<const FIronveilMeshBuilder*> Pointers;
		for (const FIronveilMeshBuilder& Level : Levels)
		{
			Pointers.Add(&Level);
		}
		return Pointers;
	}

	void LogLevels(const TCHAR* Name, const TArray<FIronveilMeshBuilder>& Levels)
	{
		UE_LOG(LogIronveilContent, Display, TEXT("Bunker: %s, %d, %d and %d triangles."), Name, Levels[0].NumTriangles(), Levels[1].NumTriangles(), Levels[2].NumTriangles());
	}

	/** Lets the levels change where they should, by the size the engine finds the mesh to have, and saves it with that and all that was set since. */
	bool SetLevels(UStaticMesh& Mesh)
	{
		Mesh.CalculateExtendedBounds();
		const TArray<float> Sizes = ScreenSizes(static_cast<float>(Mesh.GetBounds().SphereRadius));
		for (int32 Level = 0; Level < LevelCount; ++Level)
		{
			Mesh.GetSourceModel(Level).ScreenSize.Default = Sizes[Level];
		}
		Mesh.PostEditChange();
		return IronveilEditorAssets::SaveAsset(&Mesh);
	}

	bool SaveBody(const FLooks& Looks, const FSolids& Solids)
	{
		const TCHAR* const Names[] = { TEXT("Shell"), TEXT("Works"), TEXT("Wire"), TEXT("Mound"), TEXT("Rocks"), TEXT("Paving") };
		static_assert(UE_ARRAY_COUNT(Names) == Sections);
		TArray<FIronveilMeshBuilder> Levels;
		for (int32 Level = 0; Level < LevelCount; ++Level)
		{
			Levels.Emplace(Sections);
		}
		for (int32 Section = 0; Section < Sections; ++Section)
		{
			TArray<FLevel> Read;
			if (!ReadLevels(Names[Section], Read))
			{
				return false;
			}
			for (int32 Level = 0; Level < LevelCount; ++Level)
			{
				AddPiece(Levels[Level], Section, static_cast<EPiece>(Section), Read[Level]);
			}
		}
		LogLevels(TEXT("body"), Levels);

		FIronveilMeshCollisionShapes Shapes;
		Shapes.Hulls = Solids.Bodies;
		UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(FString(Root) / TEXT("SM_Bunker"), PointersTo(Levels), {},
			{ Looks.Concrete, Looks.Works, Looks.Wire, nullptr, Looks.Rock, Looks.Paving }, EIronveilMeshCollision::Simple, Shapes, -1, /*bFullPrecisionUVs*/ true);
		if (!Mesh)
		{
			return false;
		}
		// The paving lies on the ground and throws no shadow; the wire's is lost to sight from the second level on. Nor does the hill's turf: it
		// lay over its whole far side, 45 by 30 m, as dark as a pit. What it keeps the sun out of has a cloak of its own (BuildBunker.py's cloak).
		for (int32 Level = 0; Level < LevelCount; ++Level)
		{
			for (const int32 Section : { int32(Mound), int32(Paving), int32(Wire) })
			{
				FMeshSectionInfo Info = Mesh->GetSectionInfoMap().Get(Level, Section);
				Info.bCastShadow = Section == Wire && Level == 0;
				Mesh->GetSectionInfoMap().Set(Level, Section, Info);
			}
		}
		return SetLevels(*Mesh);
	}

	/** Nobody sees it: two triangles from end to end stand for what is not drawn, or it would have no size. */
	bool SaveRails(const FSolids& Solids)
	{
		FBox3f Bounds(ForceInit);
		for (const TArray<FVector3f>& Body : Solids.Rails)
		{
			Bounds += FBox3f(Body);
		}
		FIronveilMeshBuilder Mesh(1);
		const FVector3f& Min = Bounds.Min;
		const FVector3f& Max = Bounds.Max;
		const int32 Low = Mesh.AddVertex(Min, FVector3f::UpVector);
		const int32 Right = Mesh.AddVertex(FVector3f(Min.X, Max.Y, Min.Z), FVector3f::UpVector);
		const int32 High = Mesh.AddVertex(Max, FVector3f::UpVector);
		const int32 Left = Mesh.AddVertex(FVector3f(Max.X, Min.Y, Max.Z), FVector3f::UpVector);
		Mesh.AddQuad(0, Low, Right, High, Left, FVector3f::UpVector);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Hulls = Solids.Rails;
		return IronveilMeshAssets::SaveStaticMesh(FString(Root) / TEXT("SM_Bunker_Rails"), { &Mesh }, { 1.f }, { nullptr }, EIronveilMeshCollision::Simple, Shapes, -1, false, /*ShadowLODs*/ 0) != nullptr;
	}

	bool SaveBarrier(const FLooks& Looks)
	{
		TArray<FLevel> Read;
		if (!ReadLevels(TEXT("Barrier"), Read))
		{
			return false;
		}
		TArray<FIronveilMeshBuilder> Levels;
		for (const FLevel& Level : Read)
		{
			AddPiece(Levels.Emplace_GetRef(1), 0, Barrier, Level);
		}
		LogLevels(TEXT("barrier"), Levels);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(Levels[0].GetBounds());
		UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(FString(Root) / TEXT("SM_Bunker_Barrier"), PointersTo(Levels), {}, { Looks.Concrete }, EIronveilMeshCollision::Simple, Shapes, -1,
			/*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 1);
		return Mesh && SetLevels(*Mesh);
	}

	// -- The lamps' glow.

	/** What a card of the glow shines like: its colour, and what switches it. The order is Tools/BuildBunker.py's GLOW_KIND. */
	struct FGlow
	{
		FColor Color;
		ESwitch Switch;
	};
	const FGlow Glows[] = {
		// Under the lintel, in the hall, a red lamp, the edge of the slabs, along the opening's rim, the aircraft's side of a beam.
		{ FColor(255, 189, 107), Steady }, { FColor(255, 189, 107), Hall }, { FColor(255, 26, 15), Steady }, { FColor(255, 217, 153), Steady }, { FColor(255, 214, 140), Steady }, { FColor(255, 189, 107), Steady },
		// What they leave in the damp slabs, the warning lamps, and the hall's low lamps, whose light lies on their walls.
		{ FColor(255, 209, 148), Streak }, { FColor(255, 26, 15), Streak }, { FColor(255, 26, 15), Warning }, { FColor(255, 189, 107), Hall } };

	bool SaveLamps(const FLooks& Looks)
	{
		TArray<FLevel> Read;
		if (!ReadLevels(TEXT("Glow"), Read))
		{
			return false;
		}
		TArray<FIronveilMeshBuilder> Levels;
		for (const FLevel& Level : Read)
		{
			FIronveilMeshBuilder& Mesh = Levels.Emplace_GetRef(1);
			for (const FCorner& Corner : Level.Corners)
			{
				const int32 Kind = FMath::RoundToInt(Corner.Bone);
				if (!FMath::IsWithin(Kind, 0, static_cast<int32>(UE_ARRAY_COUNT(Glows))))
				{
					UE_LOG(LogIronveilContent, Error, TEXT("Bunker: a lamp of a kind that is not known, %d."), Kind);
					return false;
				}
				const FGlow& Shines = Glows[Kind];
				// A pool of light: half its width, its strength, how far it stands before its lamp (0: it lies on the wall). A streak: how wide a metre off, and its lamp's height.
				const float Half = Shines.Switch == Streak ? Corner.Tone : Corner.Tone * 100.f;
				const int32 Vertex = Mesh.AddVertex(Corner.Position, Corner.Normal, FLinearColor(Shines.Color), Corner.UV * 2.f - FVector2f(1.f, 1.f));
				Mesh.SetData(Vertex, FVector2f(Half, Corner.RunOff * 100.f));
				Mesh.SetChannel(2, Vertex, FVector2f(static_cast<float>(Shines.Switch), Corner.Openness));
			}
			AddTriangles(Mesh, 0, Level, 0);
		}
		LogLevels(TEXT("lamps"), Levels);
		// The streaks lie between their lamps and the eye, farther out than any lamp stands.
		const FVector3f Past(6000.f, 3000.f, 100.f);
		const FVector3f Before(0.f, 3000.f, 100.f);
		UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(FString(Root) / TEXT("SM_Bunker_Lamps"), PointersTo(Levels), {}, { Looks.Lamps }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 0);
		if (!Mesh)
		{
			return false;
		}
		Mesh->SetPositiveBoundsExtension(FVector(Past));
		Mesh->SetNegativeBoundsExtension(FVector(Before));
		return SetLevels(*Mesh);
	}

	// -- The gate.

	void Describe(const FLevel& Level, FName Slot, FMeshDescription& Out)
	{
		FSkeletalMeshAttributes Attributes(Out);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		UVs.SetNumChannels(4);

		TArray<FVertexInstanceID> Corners;
		Corners.Reserve(Level.Corners.Num());
		for (const FCorner& Corner : Level.Corners)
		{
			const FLaid Laid = LayGate(Corner);
			const FVertexID Vertex = Out.CreateVertex();
			Positions[Vertex] = Corner.Position;
			// Steel does not bend: one bone carries a part whole. The root is the first of them.
			const UE::AnimationCore::FBoneWeight Whole(static_cast<FBoneIndexType>(1 + FMath::RoundToInt(Corner.Bone)), 1.f);
			Weights.Set(Vertex, UE::AnimationCore::FBoneWeights::Create(MakeArrayView(&Whole, 1)));
			const FVertexInstanceID Instance = Out.CreateVertexInstance(Vertex);
			const FVector3f Normal = Corner.Normal.GetSafeNormal();
			Normals[Instance] = Normal;
			Tangents[Instance] = (Corner.Tangent - Normal * FVector3f::DotProduct(Corner.Tangent, Normal)).GetSafeNormal();
			Signs[Instance] = BinormalSign(Corner);
			UVs.Set(Instance, 0, Laid.UV);
			UVs.Set(Instance, 1, Laid.Weather);
			UVs.Set(Instance, 2, Laid.Paint);
			UVs.Set(Instance, 3, FVector2f(SteelTone(Corner), Corner.OffEdge));
			Corners.Add(Instance);
		}
		const FPolygonGroupID Group = Out.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
		for (int32 Index = 0; Index < Level.Triangles.Num(); Index += 3)
		{
			// The pieces count a triangle's corners against the clock, the engine with it: in the pieces' order one looked through the
			// leaves' fronts at the backs of their rear skins. FIronveilMeshBuilder turns those of everything that stands still.
			const FVertexInstanceID Triangle[] = { Corners[Level.Triangles[Index]], Corners[Level.Triangles[Index + 2]], Corners[Level.Triangles[Index + 1]] };
			Out.CreateTriangle(Group, Triangle);
		}
	}

	bool SaveGate(const FLooks& Looks)
	{
		TArray<FLevel> Read;
		if (!ReadLevels(TEXT("Gate"), Read))
		{
			return false;
		}
		const int32 BoneCount = UE_ARRAY_COUNT(Bones);
		for (const FLevel& Level : Read)
		{
			if (Level.Corners.ContainsByPredicate([BoneCount](const FCorner& Corner) { return !FMath::IsWithin(FMath::RoundToInt(Corner.Bone), 0, BoneCount); }))
			{
				UE_LOG(LogIronveilContent, Error, TEXT("Bunker: a part of the gate hangs on a bone that is not there."));
				return false;
			}
		}
		const FString MeshName = TEXT("SK_Bunker_Gate");
		const FString SkeletonName = TEXT("SK_Bunker_Gate_Skeleton");
		UPackage* const SkeletonPackage = IronveilEditorAssets::MakeFreshPackage(FString(Root) / SkeletonName, FPackageName::GetAssetPackageExtension());
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(FString(Root) / MeshName, FPackageName::GetAssetPackageExtension());
		if (!SkeletonPackage || !Package)
		{
			return false;
		}
		FReferenceSkeleton Skeletal;
		{
			FReferenceSkeletonModifier Modifier(Skeletal, nullptr);
			Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			for (const FBone& Bone : Bones)
			{
				Modifier.Add(FMeshBoneInfo(Bone.Name, Bone.Name, 0), FTransform(Bone.Place * 100.0));
			}
		}
		const FName Slot(TEXT("Gate"));
		TArray<FMeshDescription> Levels;
		Levels.SetNum(LevelCount);
		TArray<const FMeshDescription*> Pointers;
		for (int32 Level = 0; Level < LevelCount; ++Level)
		{
			Describe(Read[Level], Slot, Levels[Level]);
			Pointers.Add(&Levels[Level]);
		}

		USkeleton* const Skeleton = NewObject<USkeleton>(SkeletonPackage, *SkeletonName, RF_Public | RF_Standalone);
		USkeletalMesh* const Mesh = NewObject<USkeletalMesh>(Package, *MeshName, RF_Public | RF_Standalone);
		Mesh->SetSkeleton(Skeleton);
		FStaticToSkeletalMeshConverter::FInitializationParams Params;
		const TArray<FSkeletalMaterial> Materials = { FSkeletalMaterial(Looks.Gate, Slot, Slot) };
		Params.Materials = Materials;
		Params.bRecomputeNormals = false;
		Params.bRecomputeTangents = false;
		if (!FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromMeshDescriptions(Mesh, Pointers, Skeletal, Params) || !Skeleton->MergeAllBonesToBoneTree(Mesh, /*bShowProgress*/ false))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: the engine did not take the gate."));
			return false;
		}
		FBox3f Shut(ForceInit);
		for (const FCorner& Corner : Read[0].Corners)
		{
			Shut += Corner.Position;
		}
		const TArray<float> Sizes = ScreenSizes(Shut.GetExtent().Size());
		for (int32 Level = 0; Level < Mesh->GetLODNum(); ++Level)
		{
			FSkeletalMeshLODInfo& Info = *Mesh->GetLODInfo(Level);
			Info.ScreenSize = Sizes[FMath::Min(Level, Sizes.Num() - 1)];
			// The places on a surface are its cm: a half float keeps those of a leaf to the nearest centimetre only.
			Info.BuildSettings.bUseFullPrecisionUVs = true;
		}
		Skeleton->SetPreviewMesh(Mesh);
		Mesh->PostEditChange();
		const FSkeletalMeshRenderData* const Data = Mesh->GetResourceForRendering();
		if (!Data || Data->LODRenderData.Num() != LevelCount)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: the gate has lost a level."));
			return false;
		}
		for (int32 Level = 0; Level < LevelCount; ++Level)
		{
			const FSkeletalMeshLODRenderData& Built = Data->LODRenderData[Level];
			UE_LOG(LogIronveilContent, Display, TEXT("Bunker: gate, level %d: %d triangles of %d, %d sections, UVs %s."), Level, Built.GetTotalFaces(), Read[Level].Triangles.Num() / 3, Built.RenderSections.Num(),
				Built.StaticVertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs() ? TEXT("in full") : TEXT("in half: its lines will jump by a centimetre"));
		}
		return IronveilEditorAssets::SaveAsset(Skeleton) && IronveilEditorAssets::SaveAsset(Mesh);
	}

	/** A mesh of the asset from an earlier run, or null, which the log says. */
	template <typename MeshType>
	MeshType* LoadSavedPart(const TCHAR* Name)
	{
		MeshType* const Mesh = LoadObject<MeshType>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), Root, Name, Name));
		if (!Mesh)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: %s is missing; run -run=IronveilItems -Sheet=Bunker first."), Name);
		}
		return Mesh;
	}
}

bool IronveilBunkerModel::Build()
{
	using namespace IronveilBunkerModelDetail;

	FSolids Solids;
	FLooks Looks;
	if (!ReadSolids(Solids) || !IronveilBunkerLook::Build(SourceFolder(), Root, Looks))
	{
		return false;
	}
	const bool bBody = SaveBody(Looks, Solids);
	const bool bGate = SaveGate(Looks);
	const bool bLamps = SaveLamps(Looks);
	const bool bRails = SaveRails(Solids);
	const bool bBarrier = SaveBarrier(Looks);
	auto Said = [](bool bSaved) { return bSaved ? TEXT("saved") : TEXT("not saved"); };
	UE_LOG(LogIronveilContent, Display, TEXT("Bunker: body %s with %d solid parts, gate %s, lamps %s, rails %s with %d, barrier %s."), Said(bBody), Solids.Bodies.Num(), Said(bGate), Said(bLamps),
		Said(bRails), Solids.Rails.Num(), Said(bBarrier));
	return bBody && bGate && bLamps && bRails && bBarrier;
}

UStaticMesh* IronveilBunkerModel::LoadPart(const TCHAR* Name) { return IronveilBunkerModelDetail::LoadSavedPart<UStaticMesh>(Name); }

USkeletalMesh* IronveilBunkerModel::LoadGate() { return IronveilBunkerModelDetail::LoadSavedPart<USkeletalMesh>(TEXT("SK_Bunker_Gate")); }

bool IronveilBunkerModel::ReadWays(TArray<FWay>& Out)
{
	IronveilBunkerModelDetail::FSolids Solids;
	if (!IronveilBunkerModelDetail::ReadSolids(Solids))
	{
		return false;
	}
	Out = MoveTemp(Solids.Ways);
	return true;
}

bool IronveilBunkerModel::ReadTurf(FTurf& Out)
{
	IronveilBunkerModelDetail::FLevel Level;
	if (!IronveilBunkerModelDetail::ReadLevel(TEXT("Mound"), 0, Level))
	{
		return false;
	}
	for (const IronveilBunkerModelDetail::FCorner& Corner : Level.Corners)
	{
		Out.Corners.Add({ Corner.Position, Corner.Tone, Corner.Openness, Corner.RunOff });
	}
	Out.Triangles = MoveTemp(Level.Triangles);
	return true;
}
