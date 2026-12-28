#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;
class UTexture2D;

/**
 * The Bengal Delta's land and water, as functions and a heightfield: a roughly round island in the sea, one landform
 * low in the west and along the shores and rising over the middle to a ridge along its east coast, a deep river cutting
 * a small island off in the west, the land rolling everywhere on it.
 *
 * Positions are in metres: x east from the map's west edge, y north from its south edge, (0, 0) the south-west corner
 * of the 1.5 km square. In the world, north is +X and east +Y, the map is centred on the origin, and the water lies at
 * Z = 0 (heights are in cm).
 */
class FIronveilMapGeography
{
public:
	static constexpr double MapSize = 1500.0;
	/** The heightfield reaches this far past every edge, for the hills and sea seen beyond the playable square. */
	static constexpr double Margin = 500.0;
	static constexpr double GridSpacing = 3.125;
	static constexpr float WaterLevel = 0.f;
	/** How high (cm) the river's sand beaches rise over their width, from the water to the foot of the bank. */
	static constexpr double RiverBeachTop = 50.0;

	struct FRoad
	{
		/**
		 * What sort of road it is, as the delta builds them: one marked highway through each part of the map at most,
		 * the rest narrow unmarked local roads, town streets and earth tracks.
		 */
		enum class EKind : uint8
		{
			/** The trunk road over the Big Bridge: wide, edge lines and a centre line. */
			Highway,
			/** A narrow tarred road between places, unmarked and worn. */
			Local,
			/** A town street: as narrow, houses fronting it. */
			Street,
			/** An earth track to a farm, a ghat or a yard. */
			Track,
		};
		/** How one end of a road finishes, so none stops short in a field or lies on another road's markings. */
		enum class EEnd : uint8
		{
			/** Nothing there: a rounded end (a track petering out in a yard). */
			Cap,
			/** Ends on a road it gives way to: flares into its edge, drawn under it, at its height. */
			Join,
			/** Runs on into a narrower road or a track (tarmac ending where a lane begins): a square end. */
			Continue,
			/** Meets a bridge's ramp: widens to the deck between its parapets. */
			Bridge,
			/** Ends on a paved apron, forecourt or yard laid by the place it serves: a square end at its edge. */
			Pad,
		};
		struct FEnd
		{
			EEnd Kind = EEnd::Cap;
			/** Join: the road it ends on, its half-width, and the sine of the angle the two meet at (0.5 to 1). */
			int32 JoinRoad = INDEX_NONE;
			double JoinHalfWidth = 0.0;
			double JoinSine = 1.0;
			/** Bridge: the deck's width between its parapets (metres). */
			double BridgeWidth = 0.0;
		};

		TArray<FVector2D> Points;
		double Width = 8.0;
		EKind Kind = EKind::Highway;
		/** Tarred (every kind but a track). */
		bool bPaved = true;
		/** Height of the road surface along Points (cm), smoothed from the land under it. */
		TArray<float> Heights;
		FEnd Start;
		FEnd End;
		/** Right of way: 0 for the widest paved road, rising to the narrowest track; the lower rank gives way. */
		int32 Rank = 0;
	};

	/**
	 * A footpath (2026-12-18): a narrow way of trodden earth, 1.8 to 3 m wide, where people really walk (to a landing, a
	 * ghat, a forecourt, between a village's paras), never one to each house. Kept apart from the roads, so nothing that
	 * ranks, lines, walks or keeps clear of a road sees a path (RoadDistance, the groves, the poles, the road walks) and
	 * laying one moves nothing placed by the roads. It has its own lookup (PathDistance) and its own ribbon, laid on the
	 * ground it levels (IronveilMapTerrain::BuildPathMeshes).
	 */
	struct FPath
	{
		/** Its middle line, a point every 2.5 m (MakePath). */
		TArray<FVector2D> Points;
		double Width = 2.0;
		/** Height of the trodden ground along Points (cm), smoothed from the land and met to the roads beside it. */
		TArray<float> Heights;
		/** Cap (petering out in the grass), Join (on a road: under its verge, at its ground) or Pad (a place's yard). */
		FRoad::FEnd Start;
		FRoad::FEnd End;

		/** Half its trodden width Along metres from its start (Length its whole length): a trace where it peters out. */
		double HalfWidthAt(double Along, double Length) const;
	};
	/** A path through Corners (map metres), its bends rounded and a point every 2.5 m. */
	static FPath MakePath(const TArray<FVector2D>& Corners, double Width);
	/**
	 * A road of Kind through Corners (map metres), as a small map or the showcase lays one: each inner corner rounded over
	 * Bend metres either side of it, then a point every 3 m along the way; tarred unless it is a track.
	 */
	static FRoad MakeRoad(FRoad::EKind Kind, double Width, const TArray<FVector2D>& Corners, double Bend = 0.0);

	/**
	 * What is laid over a small map's land with a mesh of its own and stood on in the land's place: an aircraft bunker's hill, its apron
	 * and its strip (IronveilMapBunker).
	 */
	struct FOverlay
	{
		/** Its surface there, and what the terrain's own mesh keeps under (cm). */
		double Top = 0.0;
		double Under = 0.0;
		/** Nothing grows through it. */
		bool bBare = false;
	};

	/** A rectangle levelled for building, in map metres. */
	struct FLevelledArea
	{
		FVector2D Center;
		FVector2D HalfSize;
		float Height;
		double Feather = 25.0;
		/** Bare trodden earth over the middle of it (a farmyard, a ghat's landing), 0 for none. */
		float Worn = 0.f;
		/** A gentle slope across it, cm of rise per metre east and north, so even a town's ground is not dead level. */
		FVector2D Tilt = FVector2D::ZeroVector;
		/** Where (metres from Center) a NaturalLevel area takes the land's height: a quarry cut level with its foot. */
		FVector2D LevelFrom = FVector2D::ZeroVector;
		/** How far under that height (cm) a NaturalLevel area is cut: a quarry's pit, its banks the feather. */
		float Sink = 0.f;
	};

	/**
	 * A road bridge over a river. Its deck runs along the map's x (east) or, with bAlongY, its y (north) at Cross, from
	 * the start of one ramp to the end of the other (map metres along that axis, west or south first).
	 */
	struct FBridge
	{
		/** How it is built: a modern steel arch carrying a concrete deck, or an old timber trestle. */
		enum class EStyle : uint8
		{
			Arch,
			Timber,
		};
		const TCHAR* Name = TEXT("");
		EStyle Style = EStyle::Arch;
		bool bAlongY = false;
		double Cross = 0.0;
		double RampStart = 0.0;
		double DeckStart = 0.0;
		double DeckEnd = 0.0;
		double RampEnd = 0.0;
		float DeckHeight = 600.f;
		/** The width of the deck (cm): the highway's bridge wide and marked, the local roads' narrow. */
		float Width = 1400.f;
		/** Traffic stalled on the deck, with loot among it (the Big Bridge, the evacuation's road). */
		bool bTraffic = false;

		FVector2D At(double Along) const { return bAlongY ? FVector2D(Cross, Along) : FVector2D(Along, Cross); }
		FVector2D Middle() const { return At((RampStart + RampEnd) * 0.5); }
	};

	FIronveilMapGeography();

	/**
	 * Flat ground at Height (cm) everywhere, with no sea, river or ponds, carrying only the given roads and paths, laid
	 * flat on it: the asset showcase's ground, where every builder stands as it does on the map.
	 *
	 * With a Relief it is instead a small map's own landform (the Brackenford slice, IronveilMapSlice): a heightfield on
	 * the island's grid shaped by Relief, the roads and paths levelled into it and the Levelled pads cut into it as on the
	 * island, its ground worn by slope, roads and yards; still no sea, river or ponds.
	 */
	struct FFlatGround
	{
		float Height = 0.f;
		TArray<FRoad> Roads;
		TArray<FPath> Paths;
		/** The land's height (cm) at a point (map metres); none for dead-level ground. */
		TFunction<double(const FVector2D&)> Relief;
		/** Building pads levelled into the Relief, each at the height its Height gives. */
		TArray<FLevelledArea> Levelled;
		/** The small map's own ground (R dirt, G sand, B mud, A field, 0 to 1) at a point, over the roads' and pads' wear. */
		TFunction<FLinearColor(const FVector2D&)> Weights;
		/** How much standing crop (the ground cover's grain, 0 to 1) grows at a point of the small map's own ground. */
		TFunction<double(const FVector2D&)> Crop;
		/** How much long grass (0 to 1) grows at a point besides the meadows': along walls, fences and field margins. */
		TFunction<double(const FVector2D&)> Tall;
		/** How much of the bare ground (Weights' R) is fallen leaves rather than earth (0 to 1): a wood's floor. */
		TFunction<double(const FVector2D&)> Litter;
		/**
		 * What the terrain carries in its second UV channel for the small map's terrain material (M_BD_TerrainDetail),
		 * each 0 to 1: X how rough the grass grows (0 a mown yard, about 0.35 the common sward, 1 a dry, rank patch), Y
		 * how much of the ground lies under far forest past the playable square (the canopy's colour under its tree cards).
		 */
		TFunction<FVector2D(const FVector2D&)> Data;
		/**
		 * What is dug out of or heaped on the land (cm, up positive) after its roads are levelled into it: ditches, banks,
		 * cut slopes and the unevenness underfoot. Nothing of it reaches the tarmac, a track's tread or a pad.
		 */
		TFunction<double(const FVector2D&)> Carve;
		/** How much of its full height (0 to 1) the kerb along a paved road's edge stands near a point. */
		TFunction<double(const FVector2D&)> Kerb;
		/**
		 * The rest of what the ground is made of (M_SL_Ground), each 0 to 1: R gravel, G how dry its grass is, B how much
		 * of its litter is needles rather than leaves, A how damp it lies. The roads add their own shoulders and ruts.
		 */
		TFunction<FLinearColor(const FVector2D&)> Mix;
		/** How charred the ground lies (0 to 1): burnt black at 1. */
		TFunction<double(const FVector2D&)> Burnt;
		/** How much of the ground (0 to 1) is as Weights has it, whatever its slope, the water and the ways would wear it to. */
		TFunction<double(const FVector2D&)> Settled;
		/** How steep the land there looks to the light, as a share of its true slope (IronveilBunkerModel::TurfGentle); 1 where this is empty. */
		TFunction<double(const FVector2D&)> Gentle;
		/** Whether something is laid over the land at a point, and how. */
		TFunction<bool(const FVector2D&, FOverlay&)> Overlay;
	};
	explicit FIronveilMapGeography(const FFlatGround& Flat);
	bool IsFlat() const { return bFlat; }

	/**
	 * The places are built in the coordinates of the original 2 km design (IronveilMapLayout); while one is built, its
	 * shift is in force and every lookup below that takes map metres takes them in its design and moves them onto the
	 * map. Outside a place the shift is zero, so the lookups take map metres as they are.
	 */
	struct FScopedShift
	{
		explicit FScopedShift(const FVector2D& Shift);
		~FScopedShift();
		FScopedShift(const FScopedShift&) = delete;
		FScopedShift& operator=(const FScopedShift&) = delete;

	private:
		FVector2D Previous;
	};
	/** A point of the design being built, on the map (and back). */
	static FVector2D Shifted(const FVector2D& Design);
	static FVector2D Unshifted(const FVector2D& Map);

	static FVector2D ToWorld2D(const FVector2D& Metres);
	static FVector2D FromWorld2D(const FVector2D& World);
	/** The same without the place's shift. */
	static FVector2D MapToWorld2D(const FVector2D& Map);
	static FVector2D MapFromWorld2D(const FVector2D& World);

	/** The river's centre (map metres east) and half-width where it passes the map's y (map metres north). */
	static double RiverCenter(double Y);
	static double RiverHalf(double Y);

	/** The ground (or river and sea bed) height in cm at a point, from the heightfield. */
	float HeightAt(const FVector2D& Metres) const;
	/** The world location on the ground at a point (on a road's tarmac, its surface), raised by Lift cm. */
	FVector GroundAt(const FVector2D& Metres, float Lift = 0.f) const;
	/** The ground's slope there, 0 flat to 1 vertical-ish (1 - normal.Z). */
	float SlopeAt(const FVector2D& Metres) const;
	bool IsWater(const FVector2D& Metres, float Below = -10.f) const { return HeightAt(Metres) < WaterLevel + Below; }

	/** How far into the Sundarbans' swamp a point is (map metres): 1 inside its ragged oval, 0 Feather metres out. */
	static double SwampWeight(const FVector2D& Map, double Feather);
	/**
	 * How far into the dry hillside a point is (map metres): 1 over the middle of its oval, fading to 0 at the oval's rim;
	 * the terrain and grass materials draw the same edge, broken by their noise (IronveilMapArt::DryHillsideWeight).
	 */
	static double DryHillsideWeight(const FVector2D& Map);
	/** Whether a point (map metres) lies on the Sundarbans' stretch of the south coast, its shore mud and not beach. */
	static bool IsMangroveCoast(const FVector2D& Map);
	/** Distance into the sea from the shoreline in metres (negative on land). */
	double SeaDistance(const FVector2D& Metres) const;
	/** Whether the shore near a point (design metres) is rock falling into the sea (the cliffs under the high ground), not a beach. */
	bool IsRockCoast(const FVector2D& Metres) const;
	/** Distance to the nearest river or channel centreline beyond its half-width (negative inside it), metres. */
	double RiverDistance(const FVector2D& Metres) const;
	/** Distance to the nearest road's edge in metres (negative on it). */
	double RoadDistance(const FVector2D& Metres) const;
	/**
	 * The nearest road at Metres: false if there is none; how far Metres lies outside its tarmac (metres, negative on
	 * it) and the height of its surface there (cm, the mesh's lift included), for paving that meets it flush.
	 */
	bool RoadSurfaceAt(const FVector2D& Metres, double& OutEdge, float& OutSurface) const;
	/** Distance to the nearest path's edge in metres (negative on it). A path is not a road: RoadDistance leaves it out. */
	double PathDistance(const FVector2D& Metres) const;
	/**
	 * How far a road's surface sits over the land levelled under it (cm). Where two meet, the one with the right of
	 * way lies a little higher, so the one giving way runs under its edge rather than fighting it for the same depth.
	 * The land is levelled 9 cm under it and the verges dip 34 cm, so even the highest stays under the land at its edges.
	 */
	static float RoadLift(const FRoad& Road, int32 RoadCount);

	/**
	 * Where a point (map metres) lies by a small map's roads, close up: their edges with the junctions' corners rounded
	 * in, and the wheel tracks. The land, the road meshes and the ground's textures are all drawn from it, so they meet.
	 */
	struct FVerge
	{
		/** Metres outside the nearest tarmac (negative on it), its corners filleted; very large when none is near. */
		double Tarmac = 1.0e6;
		/** The tarmac's level at its edge there and how much its crown rises over that (cm). */
		float Level = 0.f;
		float Crown = 0.f;
		/** How much of its full height the kerb stands there (0 to 1). */
		double Kerb = 0.0;
		/** Metres from the middle of the nearest earth track, the way along it, and its level (cm). */
		double Track = 1.0e6;
		double Along = 0.0;
		float TrackLevel = 0.f;
		/** How plain the track is there: 1 along it, fading out to nothing over its last metres. */
		double Trace = 0.0;
	};
	/** Whether a small map's road or track is near a point, and where the point lies by it. */
	bool VergeAt(const FVector2D& Metres, FVerge& Out) const;
	/** FFlatGround::Mix at a point with the roads' gravel shoulders, mouths and rutted stones over it. */
	FLinearColor FineMix(const FVector2D& Metres) const;
	/** FFlatGround::Settled at a point: how much of the ground there is as the small map has it, worn by nothing. */
	double SettledAt(const FVector2D& Metres) const { return FlatSettled ? FlatSettled(Metres) : 0.0; }
	/** How steep a small map's land looks to the light, as a share of its true slope (FFlatGround::Gentle). */
	double GentleAt(const FVector2D& Metres) const { return FlatGentle ? FlatGentle(Metres) : 1.0; }
	/** Whether something is laid over a small map's land at a point (map metres), and how. */
	bool OverlayAt(const FVector2D& Metres, FOverlay& Out) const { return FlatOverlay && FlatOverlay(Metres, Out); }
	/** Whether the playable land carries finer heights than the grid (a small map with roads and relief of its own). */
	bool HasFineLand() const { return FineLand.Num() > 0; }
	/** The finer grid: its spacing, its first point and its points to the east and to the north (map metres): whole 100 m tiles and a cell round them. */
	static constexpr double FineSpacing = GridSpacing * 0.5;
	static constexpr double FineMinX = 600.0 - GridSpacing;
	static constexpr double FineMinY = 500.0 - GridSpacing;
	static constexpr int32 FinePointsX = 197;
	static constexpr int32 FinePointsY = 261;
	/**
	 * The terrain mesh's height at a fine grid point: the land, but sunk out of the way under the roads' and tracks' own
	 * meshes. LandHeight is the land itself there, for the normals. Points outside the fine grid read the land.
	 */
	float FineMeshHeight(int32 IX, int32 IY) const;
	float FineLandHeight(int32 IX, int32 IY) const;
	/** How far past a tarmac's edge, and from a track's middle, their meshes carry the ground (metres). */
	static constexpr double TarmacReach = 5.2;
	static constexpr double TrackReach = 3.7;

	/** The terrain's blend weights there: R dirt, G sand, B mud, A paddy (grass under them all). */
	FLinearColor GroundWeights(const FVector2D& Metres) const;
	/**
	 * The same weights worked out at the point itself (map metres, no place's shift) rather than read off the grid, so
	 * wear finer than a cell (a wall's foot, a footpath, wheel ruts) keeps its shape: for a small map's ground texture.
	 */
	FLinearColor FineGroundWeights(const FVector2D& Metres) const;
	/** A small map's standing crop at a point (FFlatGround::Crop), 0 where it has none and on the island. */
	double FlatCropAt(const FVector2D& Metres) const { return FlatCrop ? FlatCrop(Metres) : 0.0; }
	/** A small map's long grass at a point besides its meadows' (FFlatGround::Tall), 0 where it has none and on the island. */
	double FlatTallAt(const FVector2D& Metres) const { return FlatTall ? FlatTall(Metres) : 0.0; }
	/** How charred a small map's ground lies (0 to 1). */
	double FlatBurntAt(const FVector2D& Metres) const { return FlatBurnt ? FlatBurnt(Metres) : 0.0; }
	/** A small map's leaf litter at a point (FFlatGround::Litter), 0 where it has none and on the island. */
	double FlatLitterAt(const FVector2D& Metres) const { return FlatLitter ? FlatLitter(Metres) : 0.0; }
	/** Whether a small map's terrain carries FFlatGround::Data, and its value at a point (zero where it has none). */
	bool HasFlatData() const { return static_cast<bool>(FlatData); }
	FVector2D FlatDataAt(const FVector2D& Metres) const { return FlatData ? FlatData(Metres) : FVector2D::ZeroVector; }

	const TArray<FRoad>& GetRoads() const { return Roads; }
	const TArray<FPath>& GetPaths() const { return Paths; }
	/** The bridges between the west island and the mainland: the Arch Bridge, then the Old Timber Bridge. */
	const TArray<FBridge>& GetBridges() const { return Bridges; }
	/** The coast all round the island, closed, sampled about every 10 m, for the offshore barrier. */
	TArray<FVector2D> GetShoreline() const;
	/** River and channel centrelines with half-widths (x, y, half-width in metres). */
	const TArray<TArray<FVector3d>>& GetWaterways() const { return Waterways; }
	/** The village ponds (centre and radius, metres). */
	const TArray<FVector3d>& GetPonds() const { return Ponds; }
	/** Every place's levelled ground (map metres). */
	const TArray<FLevelledArea>& GetLevelledAreas() const { return Levelled; }

	/** The heightfield's size in points along each side and its first point (map metres). */
	int32 GetGridPoints() const { return GridPoints; }
	double GetGridOrigin() const { return -Margin; }
	float GridHeight(int32 IX, int32 IY) const;

	/** Is the point inside one of the paddy fields? */
	static bool IsPaddy(const FVector2D& Metres);
	/** The paddy fields (map metres). */
	static TArray<FBox2D> GetPaddyFields();
	/** The plot of the west field already harvested (map metres): stubble and the straw stack, no standing grain. */
	static FBox2D GetHarvestedPlot();
	/** Where the earth bunds between a field's plots run across one of its axes (From and To are its edges). */
	static TArray<double> PaddyBundLines(double From, double To);
	/** How far a point in a field is from the nearest bund's middle (metres); very large outside the fields. */
	static double PaddyBundGap(const FVector2D& Metres);
	/** How strongly a place's rectangle (with feathered edges) covers a point, 0..1. */
	static double RectangleWeight(const FVector2D& Metres, const FVector2D& Center, const FVector2D& HalfSize, double Feather);

private:
	void BuildWaterways();
	void BuildRoads();
	/** Ranks the roads and decides how each end finishes (EEnd), moving ends that give way onto the other road. */
	void FinishRoads();
	void BuildHeights();
	/** The ground's blend weights (GroundWeights) at a point of the given height (cm), once the heights are built. */
	FLinearColor WeightsAt(const FVector2D& P, float Height) const;
	/** The roads' surface heights, their junctions met flush, and the index of their segments. */
	void BuildRoadProfiles();
	/**
	 * Decides how each path end finishes (on a road, moved to just inside its tarmac; at a pad; or petering out) and logs
	 * the "Paths:" line.
	 */
	void FinishPaths();
	/** The paths' heights (a 5 m bell, pinned beside roads and at pads, at most 35%), their ends logged, and their index. */
	void BuildPathProfiles();
	/**
	 * Fairs every road's height profile in right-of-way order: pinned where it lies on or within a shared shoulder of a
	 * road with right of way over it (that road's height) and at an end on a pad or a bridge's ramp (the land's), the
	 * difference at each pin spread evenly to the next, kinks relaxed out and the grade held to 15% (tracks 20%)
	 * wherever the pins leave room.
	 */
	void MatchJunctionHeights();
	/** Logs every road end (its kind, where it is and which way the road runs from it), for checking each one. */
	void LogRoadEnds() const;
	/**
	 * The surface (cm) under road RoadNumber at P eased toward the road it joins, near its mouth, as the road meshes
	 * ease (IronveilMapPlaces), so the ground meets both roads there. Height is that road's own surface at P.
	 */
	float JunctionSurface(const FVector2D& P, int32 RoadNumber, float Height) const;
	/** HeightAt in map metres, whatever the shift. */
	float MapHeightAt(const FVector2D& Metres) const;
	/** The land before any levelling, roads or water. */
	float RawHeight(const FVector2D& Metres) const;
	/**
	 * How much of the countryside's relief a point gets, 0..1: none on the places' level ground (fading out over
	 * PlaceReach metres past their feathered edges), near the water, in the swamp or on the paddy fields.
	 */
	double ReliefWeight(const FVector2D& Metres, double PlaceReach) const;
	/** The land with building areas levelled. */
	float NaturalHeight(const FVector2D& Metres) const;
	/** A small map's finished land at a point, worked out there: its pads, roads and tracks levelled in, then carved. */
	float SmallMapLand(const FVector2D& Metres) const;
	/** Lays the fine grid over the playable land and sinks the mesh under the roads and whatever is laid over it (FineLand, FineMesh). */
	void BuildFineLand();
	/** The surface at P by a small map's roads: tarmac, kerb, shoulder, ditch and ruts, Outer (the terrain's) past them. */
	float VergeSurface(const FVector2D& P, const FVerge& Verge, float Outer) const;

	TArray<TArray<FVector3d>> Waterways;
	/** How deep each waterway's bed lies (cm below the water) and how wide its banks are (metres). */
	TArray<FVector2D> WaterwayBeds;
	TArray<FVector3d> Ponds;
	TArray<FRoad> Roads;
	TArray<FPath> Paths;
	/** Flat ground (FFlatGround): every height is FlatHeight, unless FlatRelief shapes it into a heightfield. */
	bool bFlat = false;
	float FlatHeight = 0.f;
	TFunction<double(const FVector2D&)> FlatRelief;
	TFunction<FLinearColor(const FVector2D&)> FlatWeights;
	TFunction<double(const FVector2D&)> FlatCrop;
	TFunction<double(const FVector2D&)> FlatTall;
	TFunction<double(const FVector2D&)> FlatLitter;
	TFunction<FVector2D(const FVector2D&)> FlatData;
	TFunction<double(const FVector2D&)> FlatCarve;
	TFunction<double(const FVector2D&)> FlatKerb;
	TFunction<FLinearColor(const FVector2D&)> FlatMix;
	TFunction<double(const FVector2D&)> FlatBurnt;
	TFunction<double(const FVector2D&)> FlatSettled;
	TFunction<double(const FVector2D&)> FlatGentle;
	TFunction<bool(const FVector2D&, FOverlay&)> FlatOverlay;
	TArray<FLevelledArea> Levelled;
	TArray<FBridge> Bridges;

	int32 GridPoints = 0;
	TArray<float> Heights;
	/** Whether an index lies on the fine grid, and where in its arrays. */
	static bool IsOnFineGrid(int32 IX, int32 IY) { return IX >= 0 && IY >= 0 && IX < FinePointsX && IY < FinePointsY; }
	static int32 FineIndex(int32 IX, int32 IY) { return IY * FinePointsX + IX; }
	static FVector2D FinePlace(int32 IX, int32 IY) { return FVector2D(FineMinX + IX * FineSpacing, FineMinY + IY * FineSpacing); }
	/** The fine grid over a small map's playable land: the land, and the terrain mesh (FineMeshHeight). */
	TArray<float> FineLand;
	TArray<float> FineMesh;
};

/** Writes the terrain as static mesh tiles and makes the map picture and water mask. */
namespace IronveilMapTerrain
{
	struct FTile
	{
		UStaticMesh* Mesh = nullptr;
		FVector Location = FVector::ZeroVector;
		bool bPlayable = true;
	};

	/**
	 * The playable square in 100 m tiles (four LODs, exact collision) and the surroundings in 500 m tiles (no collision),
	 * saved under Root. With Playable (map metres), only the tiles whose middles lie in it are played on; the rest of the
	 * square is scenery like the surroundings (a small map's backdrop).
	 */
	bool BuildTiles(const FIronveilMapGeography& Geography, UMaterialInterface* Material, TArray<FTile>& OutTiles,
		const FString& Root = TEXT("/Game/Maps/BengalDelta/Terrain"), const FBox2D* Playable = nullptr);

	/** Each path's trodden earth as a ribbon laid on the ground (no collision), saved as PackagePrefix and its number. */
	bool BuildPathMeshes(const FIronveilMapGeography& Geography, UMaterialInterface* Material, TArray<FTile>& OutMeshes,
		const FString& PackagePrefix = TEXT("/Game/Maps/BengalDelta/Roads/SM_BD_Path_"));

	/** 1 where the water is sea, 0 for rivers, over the playable square (north up), for the water material. */
	UTexture2D* BuildWaterMask(const FIronveilMapGeography& Geography);

	/**
	 * A small map's ground wear (FineGroundWeights: R dirt, G field; B its leaf litter, FlatLitterAt; A how much light
	 * reaches the ground) worked out every texel over Area (map metres, its larger side), U along world X and V along
	 * world Y from Area's world corner, Size texels square, saved as Package: the terrain's grid is too coarse for a wall's
	 * foot or a footpath (M_BD_TerrainDetail reads it instead). UnderTrees, at map metres, gives what the trees make of
	 * the ground: X the light reaching it (1 in the open), Y the leaves fallen there (taken where more than the litter).
	 * A small map with a ground mix (FFlatGround::Mix) gets a second texture beside it, Package with _Mix (FineMix).
	 */
	UTexture2D* BuildGroundDetail(const FIronveilMapGeography& Geography, const FBox2D& Area, int32 Size, const FString& Package,
		TFunction<FVector2D(const FVector2D&)> UnderTrees = nullptr);
}

/** Marks drawn onto the map picture by whatever the map places (buildings, roads, trees). */
struct FIronveilMapMarks
{
	struct FRect
	{
		FVector2D Center;
		FVector2D HalfSize;
		float Yaw = 0.f;
		FLinearColor Color;
	};
	struct FDot
	{
		FVector2D Center;
		float Radius;
		FLinearColor Color;
	};
	TArray<FRect> Rects;
	TArray<FDot> Dots;

	/** Centres in the design of the place being built (FIronveilMapGeography::FScopedShift), kept in map metres. */
	void AddRect(const FVector2D& Center, const FVector2D& HalfSize, float Yaw, const FLinearColor& Color) { Rects.Add({ FIronveilMapGeography::Shifted(Center), HalfSize, Yaw, Color }); }
	void AddDot(const FVector2D& Center, float Radius, const FLinearColor& Color) { Dots.Add({ FIronveilMapGeography::Shifted(Center), Radius, Color }); }
};

namespace IronveilMapPicture
{
	/**
	 * The top-down map: shaded relief, water, roads, then the marks; Size pixels square over the island's view, or over
	 * View (map metres, its larger side) for a small map. Saved as the texture Package, with a PNG copy under Saved.
	 * Photo: a picture of the built map straight from above over the same square (Local/TestTools/map_photo.py takes it),
	 * drawn on in place of the painted land; where the file is missing the saved texture stays.
	 */
	UTexture2D* Build(const FIronveilMapGeography& Geography, const FIronveilMapMarks& Marks, int32 Size, const FBox2D* View = nullptr,
		const FString& Package = TEXT("/Game/Maps/BengalDelta/T_BengalDelta_Map"), const FString& Photo = FString());
}
