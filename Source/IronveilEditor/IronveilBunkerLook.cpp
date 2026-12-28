#include "IronveilBunkerLook.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMapWallArt.h"
#include "Materials/Material.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "World/IronveilAircraftBunker.h"

namespace IronveilBunkerLookDetail
{
	using FPin = FIronveilMaterialPin;

	/**
	 * The light that keeps the lowest metres of the leaves and of the hall's walls clear of a dark figure before them:
	 * painted lamp light, warm, fading out over the players' heads. ONE number, set by pictures; the hall's walls, lighter than
	 * steel, take half of it.
	 */
	constexpr float LowLight = 1.1f;
	/** The painted light was set by pictures whose sun was 2.42 bright; the game's is its intensity of 6 through pi. */
	constexpr float LightScale = 0.79f;
	/** How much of the day comes round the shut gate and through its small doors. */
	constexpr float ShutDay = 0.12f;
	/** The hall takes the sun once its gate stands open this far: the game's shadows let a part of it through, and a shut hall's floor lay as in the open. */
	constexpr float SunComesIn = 0.25f;
	/** How soft the damp slabs show the portal. */
	constexpr float MirrorBlur = 0.9f;
	/** Everything of wire is cut out where its sheet's alpha falls under this. */
	constexpr float WireClip = 0.32f;

	// -- The sheets.

	enum class ESheetUse : uint8
	{
		Color,
		Normal,
		/** Colour with holes in it: they keep their size down the mips. */
		Cut,
	};

	UTexture2D* SaveSheet(const FString& File, const FString& PackageName, ESheetUse Use)
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*File, Image) || Image.SizeX <= 0)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: %s cannot be read; run Tools/BuildBunker.py first."), *File);
			return nullptr;
		}
		// The bytes as they stand: a colour's are sRGB already, a relief's plain numbers.
		Image.GammaSpace = Use == ESheetUse::Normal ? EGammaSpace::Linear : EGammaSpace::sRGB;
		FImage Bytes;
		Image.CopyTo(Bytes, ERawImageFormat::BGRA8, Image.GammaSpace);
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, *FPackageName::GetShortName(PackageName), RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Bytes.SizeX, Bytes.SizeY, 1, 1, TSF_BGRA8, Bytes.RawData.GetData());
		Texture->SRGB = Use != ESheetUse::Normal;
		Texture->CompressionSettings = Use == ESheetUse::Normal ? TC_Normalmap : TC_Default;
		Texture->LODGroup = Use == ESheetUse::Normal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		if (Use == ESheetUse::Cut)
		{
			Texture->AddressX = TA_Clamp;
			Texture->AddressY = TA_Clamp;
			Texture->bDoScaleMipsForAlphaCoverage = true;
			Texture->AlphaCoverageThresholds = FVector4(0.0, 0.0, 0.0, WireClip);
		}
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/** One of the project's own textures, by its path under the small map's art. */
	UTexture2D* LoadArt(const TCHAR* Path)
	{
		const FString Name = FString(IronveilMapArt::SliceArtRoot) / Path;
		UTexture2D* const Found = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.%s"), *Name, *FPackageName::GetShortName(Name)));
		if (!Found)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bunker: %s is missing; make the Brackenford map first."), *Name);
		}
		return Found;
	}

	struct FSheets
	{
		UTexture2D* Cast = nullptr;
		UTexture2D* CastRelief = nullptr;
		UTexture2D* Wire = nullptr;
		/** Concrete with its stones showing, plain concrete, sun-faded paint, rust: each with its relief. */
		UTexture2D* Stone = nullptr;
		UTexture2D* StoneRelief = nullptr;
		UTexture2D* Plain = nullptr;
		UTexture2D* Paint = nullptr;
		UTexture2D* PaintRelief = nullptr;
		UTexture2D* Rust = nullptr;
		UTexture2D* RustRelief = nullptr;
		UTexture2D* Rock = nullptr;
		UTexture2D* RockRelief = nullptr;
		UTexture2D* Wear = nullptr;
		UTexture2D* Grit = nullptr;
		UTexture2D* Scuff = nullptr;
		UTexture2D* Macro = nullptr;

		bool IsComplete() const
		{
			return Cast && CastRelief && Wire && Stone && StoneRelief && Plain && Paint && PaintRelief && Rust && RustRelief && Rock && RockRelief && Wear && Grit && Scuff && Macro;
		}
	};

	FSheets LoadSheets(const FString& Folder, const FString& Root)
	{
		FSheets Out;
		Out.Cast = SaveSheet(Folder / TEXT("Bunker_cast_c.png"), Root / TEXT("T_Bunker_Cast"), ESheetUse::Color);
		Out.CastRelief = SaveSheet(Folder / TEXT("Bunker_cast_n.png"), Root / TEXT("T_Bunker_CastNormal"), ESheetUse::Normal);
		Out.Wire = SaveSheet(Folder / TEXT("Bunker_wire.png"), Root / TEXT("T_Bunker_Wire"), ESheetUse::Cut);
		Out.Stone = LoadArt(TEXT("Photo/T_BD_Wall_Aggregate"));
		Out.StoneRelief = LoadArt(TEXT("Photo/T_BD_Wall_AggregateNormal"));
		Out.Plain = LoadArt(TEXT("Photo/T_BD_Wall_Concrete"));
		Out.Paint = LoadArt(TEXT("Photo/T_BD_Wall_Paint"));
		Out.PaintRelief = LoadArt(TEXT("Photo/T_BD_Wall_PaintNormal"));
		Out.Rust = LoadArt(TEXT("Photo/T_BD_Wall_Rust"));
		Out.RustRelief = LoadArt(TEXT("Photo/T_BD_Wall_RustNormal"));
		Out.Rock = LoadArt(TEXT("Photo/T_BD_CC0_RockFace"));
		Out.RockRelief = LoadArt(TEXT("Photo/T_BD_CC0_RockFaceNormal"));
		Out.Wear = LoadArt(TEXT("Photo/T_BD_WallWear"));
		Out.Grit = LoadArt(TEXT("Photo/T_BD_WallFine_Grit"));
		Out.Scuff = LoadArt(TEXT("Photo/T_BD_WallFine_Scuff"));
		Out.Macro = LoadArt(TEXT("T_BD_Macro"));
		return Out;
	}

	// -- The recipes. Tools/BuildBunker.py draws and shades for exactly these; the pictures the bunker was judged by read them from here.

	/** A coat of paint by its number (BunkerCraft.PAINTS); from 14 to 16 the frame's own concrete, bare or under what is left of old stripes. */
	const TCHAR* const CoatCode = TEXT(R"(
	if (K == 1) return float3(0.60, 0.375, 0.035);
	if (K == 2) return float3(0.022, 0.021, 0.02);
	if (K == 3) return float3(0.56, 0.55, 0.51);
	if (K == 4) return float3(0.42, 0.045, 0.03);
	if (K == 5) return float3(0.052, 0.066, 0.030);
	if (K == 6) return float3(0.095, 0.060, 0.034);
	if (K == 7) return float3(0.088, 0.099, 0.094);
	if (K == 8) return float3(0.31, 0.66, 0.55);
	if (K == 17) return float3(0.074, 0.092, 0.111);
	if (K == 18) return float3(0.31, 0.66, 0.55);
	if (K >= 14) return float3(0.226, 0.200, 0.171);
	if (K == 13) return float3(0.026, 0.025, 0.024);
	return float3(0.05, 0.062, 0.075);
)");

	/**
	 * The frame's concrete by its place on the sheet (m), how far under the rain's ledge (on the raking tops: down from where the beam lands; 200 where no
	 * rain comes) and how high over the ground it is (m): slow soft changes, what ran down it, damp and dirt that rise from the ground and fade, small chips
	 * along its edges; on the old stripes what is left of their paint.
	 */
	const TCHAR* const CastCode = TEXT(R"(
	bool bPaint = K == 15 || K == 16, bUpright = bPaint || Shade.z > 0.5;
	float Broad = Macro.Sample(Wrap, At / 21.0 + float2(0.13, 0.55)).r - 0.48, Mid = Macro.Sample(Wrap, At / 8.3 + float2(0.41, 0.07)).r - 0.48, Warm = Macro.Sample(Wrap, At / 13.0 + float2(0.77, 0.31)).r - 0.48, Small = Macro.Sample(Wrap, At / 2.3 + float2(0.21, 0.63)).r - 0.48;
	// On what the rain washes the clouds are fainter: there the streaks tell more.
	C *= max(1.0 + (bUpright ? 0.55 : 0.34) * Broad + (bUpright ? 0.40 : 0.12) * Mid + (bUpright ? 0.16 : 0.08) * Small, 0.5) * (1.0 + float3(0.12, 0.0, -0.16) * Warm);
	if (bPaint)
	{
		// Painted by hand long ago: gone along its edges and where weather and hands went (there or gone, for a half worn patch looks like a sticker), the
		// concrete's grain and joints in it.
		float Across = min(Shade.z, 1.0 - Shade.z) * 0.86, Along = min(Shade.w, 1.0 - Shade.w) * 2.0;
		float Rub = 0.5 * Chips.y + 0.5 * Chips.x;
		float Cover = smoothstep(0.0, 0.012, Across - 0.02 * Rub) * smoothstep(0.0, 0.025, Along - 0.13 * Rub) * (1.0 - 0.9 * smoothstep(0.655, 0.735, Rub + 0.4 * Small)) * saturate(1.0 - 3.0 * (1.0 - Finish.g));
		float3 Paint = (K == 15 ? float3(0.45, 0.255, 0.035) : float3(0.050, 0.047, 0.043)) * Finish.rgb * Shade.x;
		C = lerp(C, Paint * (1.0 + 0.5 * Mid), 0.88 * Cover);
	}
	if (bUpright)
	{
		C *= Finish.a;
		float Runs = Macro.Sample(Wrap, float2(At.x / 4.7, At.y / 40.0 + 0.3)).r, Down = saturate(1.0 - Data.x / (0.7 + 1.9 * smoothstep(0.40, 0.75, Runs)));
		C *= 1.0 - 0.24 * Down * sqrt(Down) * smoothstep(0.34, 0.74, Runs);
		// Damp and splashed earth.
		float High = max(Data.y, 0.0), Rise = 0.35 + 1.4 * smoothstep(0.32, 0.68, Macro.Sample(Wrap, float2(At.x / 7.0, 0.6)).r);
		float Damp = saturate(1.0 - High / Rise); Damp = Damp * sqrt(Damp) * (0.85 + 1.6 * Small);
		C *= lerp(float3(1, 1, 1), float3(0.75, 0.71, 0.64), saturate(Damp));
		C = lerp(C, float3(0.150, 0.120, 0.082) * Shade.x, 0.26 * exp(-High / 0.10) * saturate(0.75 + 1.6 * Small));
		C = lerp(C, float3(0.055, 0.066, 0.028), 0.4 * exp(-High / 0.10) * smoothstep(0.0, 0.10, Mid + Small));
		C *= 1.0 - 0.22 * exp(-High / 0.025);
	}
	else
	{
		// What lies open to the rain: its grain washed out, streaks a hand or two wide that begin where the beam lands and run down the slope, thinner the
		// further down, and a few spots of lichen. None of it on undersides, which carry a distance of 200 m.
		C *= (1.0 + 0.35 * (Finish.g - 1.0)) * lerp(1.0, Finish.a, 0.6);
		float Trail = Macro.Sample(Wrap, float2(At.x / 1.5 + 0.3, At.y / 60.0)).r, Thread = Macro.Sample(Wrap, float2(At.x / 0.62 + 0.7, At.y / 34.0 + 0.4)).r;
		C *= 1.0 - (0.17 * smoothstep(0.44, 0.62, Trail) + 0.09 * smoothstep(0.48, 0.64, Thread)) * (0.35 + 0.65 * saturate(1.0 - Data.x / 13.0)) * (1.0 - Edge) * step(Data.x, 100.0);
		C = lerp(C, float3(0.150, 0.146, 0.100) * Shade.x, 0.5 * smoothstep(0.82, 0.85, Chips.y) * smoothstep(0.00, 0.08, Mid) * step(Data.x, 100.0));
	}
	if (Edge > 0.5) C *= 1.0 + 0.10 * smoothstep(0.62, 0.70, Chips.y) - 0.28 * smoothstep(0.80, 0.84, Chips.y);
	return C;
)");

	/** The words every wall's code begins with: M_BD_Wall's steps, the coats, the cast concrete, and how a corner's numbers are read. */
	FString WallWords()
	{
		const IronveilMapWallArt::FSteps Steps = IronveilMapWallArt::Steps();
		FString Out = TEXT("struct FWall\n{\n");
		auto Add = [&Out](const TCHAR* Head, const TCHAR* Body) { Out += FString(Head) + TEXT("\n{") + Body + TEXT("}\n"); };
		Add(TEXT("float4 WearAt(float2 D, float2 UV, float4 Far, float4 Near, float4 Over, float Edge, float Sheet, float Rusting, float Own, float Patches, float Chips, float Cracks, float4 Fine, float Depth, float Room, out float2 Rusted, out float2 Slope)"), Steps.Wear);
		Add(TEXT("float2 FootAt(float2 D, float4 Far, float4 Near, float Outside)"), Steps.Foot);
		Add(TEXT("float3 ColorAt(float3 Finish, float3 Tint, float Tone, float Open, float3 Beneath, float3 UnderTint, float3 Halo, float3 RunTint, float Grime, float4 Wear, float2 Rusted, float4 Sheet, float2 Foot, float2 D, float Leak, float FarChips, float4 Fine, float FineTone, float4 Close, float CloseTone, float Scratched, float Ribbed)"), Steps.Color);
		Add(TEXT("float3 NormalAt(float2 UV, float3 Bumps, float Bump, float3 UnderBumps, float4 Wear, float4 Sheet, float2 Slope, float4 Fine, float4 Close, float CloseBump, float FineBump, float RoomBump)"), Steps.Normal);
		Add(TEXT("float3 Coat(int K)"), CoatCode);
		Add(TEXT("float3 CastAt(float3 C, float4 Finish, float2 At, float2 Data, float2 Chips, float4 Shade, int K, float Edge, Texture2D Macro, SamplerState Wrap)"), CastCode);
		// The lowest metres' light (see LowLight), by the height over the floor in cm: up the hall's walls it fades slowly, or it ended there in a line.
		Add(TEXT("float LowLit(float High, float Much, float Hall)"), TEXT("\n\treturn Much * (1.0 - smoothstep(lerp(200.0, 150.0, Hall), lerp(420.0, 700.0, Hall), High));\n"));
		Out += TEXT("};\nFWall W;\n");
		// How much of the place is the hall's: there the lamps are switched and the day comes in by the gate.
		Out += TEXT("int K = int(Kind.x);\nfloat Hall = saturate((frac(Kind.x) - 0.25) * 2.0), Lamps = lerp(1.0, HallLamps, Hall), Day = lerp(1.0, lerp(ShutDay, 1.0, GateOpen), Hall), Sunned = lerp(1.0, saturate(GateOpen / SunComesIn), Hall);\n");
		Out += TEXT("const float3 LampTint = float3(1.0, 0.76, 0.46), SkyTint = float3(0.336, 0.493, 0.784), GroundTint = float3(0.10, 0.075, 0.04);\nconst float4 NoSheet = float4(0.0, 0.0, 0.0, 1.0), Nothing = float4(0.0, 0.0, 0.0, 0.0);\nconst float3 Same = float3(1.0, 1.0, 1.0);\n");
		return Out;
	}

	/** Portal, hall, tower and boxes, and the strip's barrier. Reads: 11 on the frame's own concrete, 10 elsewhere, never both. */
	const TCHAR* const ConcreteCode = TEXT(R"(
Relief = float3(0.0, 0.0, 1.0);
Open = 1.0;
Shine = 0.25 * (1.0 - Hall);
if (K == 12)
{
	Glow = (0.006 + 0.02 * Kind.y) * Scale;
	return float3(0.0, 0.0, 0.0);
}
bool bCast = K >= 14, bCoat = K > 0;
float Edge = 1.0 - Shade.w;
float2 Place = float2(D.x, max(D.y, 0.0));
float2 Data = float2(D.x > 10000.0 ? D.x : lerp(max(D.x, 320.0), D.x, 1.0 - pow(1.0 - saturate(Shade.z), 2.5)), Place.y);
float4 Finish = Sheet.Sample(SheetSampler, UV / 500.0);
Finish.rgb /= ScanMean;
float3 Bumps = UnpackNormalMap(Bump.Sample(BumpSampler, UV / 500.0)).xyz;
float4 Far = Wear.Sample(WearSampler, UV / 640.0), Near = Wear.Sample(WearSampler, UV / 170.0 + 0.37), Fine = Grit.Sample(GritSampler, UV / 26.0);
float4 Worn = float4(0.0, 0.0, 0.0, D.x < 10000.0 ? 1.0 : 0.0);
float2 Rusted = float2(0.0, 0.0), Slope = float2(0.0, 0.0);
float3 C;
if (bCast)
{
	C = W.ColorAt(Finish.rgb, W.Coat(K), Shade.x, Shade.y, Same, Same, Same, Same, 0.0, Worn, Rusted, NoSheet, float2(0.0, 0.0), Data, 0.0, 0.0, Fine, 0.15, Nothing, 0.0, 0.0, 0.0);
	C = W.CastAt(C, Finish, UV / 100.0, Place / 100.0, float2(Far.b, Near.b), Shade, K, Edge, Macro, MacroSampler);
	Relief = W.NormalAt(UV, Bumps, 0.75, Bumps, Worn, NoSheet, Slope, Fine, Nothing, 0.0, 0.12, 1.0);
}
else
{
	float4 Over = Wear.Sample(WearSampler, float2(UV.y, -UV.x) / 970.0 + 0.31);
	float Leak = Wear.Sample(WearSampler, float2(UV.x / 290.0, min(Data.x / (165.0 + 95.0 * sin(UV.x / 21.0 + 2.0 * sin(UV.x / 57.0))), 0.93))).a;
	float3 Beneath = Stone.Sample(StoneSampler, UV / 110.0).rgb / ScanMean;
	float Blot = Macro.Sample(MacroSampler, UV / 1900.0 + 0.2).r;
	Worn = W.WearAt(Data, UV, Far, Near, Over, Edge, 0.0, 0.0, bCoat ? -1.0 : 0.6, bCoat ? 1.1 : 0.16, bCoat ? 1.0 : 0.4, bCoat ? 0.0 : 0.6, Fine, bCoat ? 0.1 : 0.5, 1.0, Rusted, Slope);
	// Thin where wheels, hands and weather went: a coat lets through what is under it.
	if (bCoat) Worn.x = max(Worn.x, 0.85 * smoothstep(0.60, 0.92, Far.b * 0.45 + Near.b * 0.45 + (Fine.b - 0.5) * 0.3));
	const float3 Bare = float3(0.214, 0.190, 0.161);
	float2 Foot = W.FootAt(Data, Far, Near, Worn.w);
	C = W.ColorAt(bCoat ? lerp(Same, Finish.rgb, 0.45) : Finish.rgb, bCoat ? W.Coat(K) : Bare, Shade.x, Shade.y, bCoat ? Finish.rgb * Bare : Beneath * float3(0.2, 0.19, 0.17), Same,
		bCoat ? float3(0.95, 0.93, 0.9) : float3(0.88, 0.87, 0.85), float3(0.45, 0.42, 0.38), 0.6, Worn, Rusted, NoSheet, Foot, Data, Leak, Far.b, Fine, 0.45, Nothing, 0.0, 0.0, 0.0);
	// The slow blotches of a wall cast by the day; joints and ties are on the sheet.
	if (!bCoat) C *= Finish.a * (0.90 + 0.2 * smoothstep(0.32, 0.68, Blot));
	Relief = W.NormalAt(UV, Bumps, 1.1, Bumps, Worn, NoSheet, Slope, Fine, Nothing, 0.0, 0.35, 1.0);
}
float Inside = 1.0 - Worn.w;
Open = lerp(1.0, saturate(Shade.x * 1.15), Inside * 0.9) * Day;
// Deeper in than the sun ever comes the hall takes none, for the shadows end some way from the eye, and none at all behind the shut gate; the sky's
// share is painted there. Out of doors the sunlit ground throws some of its warmth back at the foot of what stands on it.
float Reach = (K == 0 ? lerp(1.0, Shade.z, Hall) : 1.0) * Sunned;
float Low = bCast || D.x < 10000.0 ? 0.0 : 0.5 * LowLight * Hall;
Glow = C * (LampTint * ((Kind.y * 1.15 + W.LowLit(Place.y, Low, Hall)) * Lamps) + SkyTint * (Open * (1.0 - Reach)) + GroundTint * (Open * (1.0 - Hall) * exp(-Place.y / 500.0))) * Scale;
return C * Reach;
)");

	/** The flag's cloth (corners flat and still, by the metres from its pole and down): two waves and a little run out along it, 0.2 to 0.25 m from crest to trough. */
	const TCHAR* const WindWords = TEXT(R"(
struct FWind
{
	// How far it is blown out there and how steeply that changes along the cloth; a little later at its foot than at its head, and even between them, as
	// the cloth's own parts are, so that the mark on it never dips in.
	float2 WaveAt(float U, float Late, float Now)
	{
		float A = 5.2 * U - 6.0 * Now + Late, B = 8.9 * U - 8.6 * Now - Late;
		return float2(0.105 * sin(A) + 0.02 * sin(B), 0.546 * cos(A) + 0.178 * cos(B)) * saturate(U / 0.6);
	}
	float2 Waved(float2 At, float Now) { return lerp(WaveAt(At.x, 0.0, Now), WaveAt(At.x, 0.8, Now), At.y / 1.7); }
	// Its edges ride up and down toward the free end: seen flat on, as from the apron, the waves alone left its outline a board's.
	float Lifted(float U, float Now) { return 0.055 * U * sin(4.1 * U - 4.6 * Now); }
};
FWind Wind;
)");

	/**
	 * Rails, posts and poles are thinner than a pixel from some 40 m on and broke into dots that came and went with every step. As with the
	 * map's own thin steel (M_BD_ThinSteel) none is drawn narrower than a pixel; it pales toward what is behind it by as much as it is wider
	 * than the real one: the sky, or from above the land. Radii in cm; 0.7, for a rod of three sides is seen narrower from some.
	 */
	const TCHAR* const ThinWords = TEXT(R"(
struct FThin
{
	float Drawn(float Real, float3 Ray)
	{
		return max(Real, 0.7 * max(dot(Ray, ResolvedView.ViewForward), 1.0) * 2.0 / (ResolvedView.ViewToClip[0][0] * ResolvedView.ViewSizeAndInvSize.x));
	}
	float Kept(float Real, float3 Ray) { return pow(saturate(Real / Drawn(Real, Ray)), 0.6); }
	float3 Behind(float3 Ray) { return lerp(float3(0.27, 0.36, 0.46), float3(0.17, 0.16, 0.10), smoothstep(0.0, 0.07, -normalize(Ray).z)); }
};
FThin Thin;
)");

	/**
	 * Lattice, crates and grass are cut out of the sheet; the fence's wire and forks are drawn here, out of a sheet's holes they stood as black
	 * ribbons near by and broke into dots far off, which came and went with every step. The cells and heights are BunkerSheets.py's (FENCE_V,
	 * WIRE_U, POST_U, WIRE_HIGH, POST_CARD). As the map's own wires each strand is never narrower than two whole pixels and pales toward what lies
	 * behind it by as much as it is wider than the real one; before the strands run together every other one is gone, and then all of them, each
	 * first paled to nothing. All of it goes by the size of a pixel there, so a sight brings back what the eye no longer has. One read.
	 */
	const TCHAR* const WireCode = TEXT(R"(
const float3 LampTint = float3(1.0, 0.76, 0.46), SkyTint = float3(0.336, 0.493, 0.784);
float Hall = saturate((frac(Kind.x) - 0.25) * 2.0), Keep = 1.0, Day = lerp(ShutDay, 1.0, GateOpen);
float3 C = Sheet.rgb * 0.8;
Glow = float3(0.0, 0.0, 0.0);
Cover = Sheet.a;
Shine = 0.0;
// Metres up the fence, along a stretch of it and across its fork, and how much of each a step right and a step down on the screen makes.
float High = (0.5 - UV.y) / 0.097, Along = UV.x / 0.78, Across = abs(UV.x - 0.89) * 4.444;
float2 PerHigh = float2(ddx(High), ddy(High)), PerAlong = float2(ddx(Along), ddy(Along)), PerAcross = float2(ddx(Across), ddy(Across));
if (UV.y > 0.2575 && UV.y < 0.5)
{
	Cover = 0.0;
	if (GetShadowReplaceState()) return C;
	if (UV.x < 0.79)
	{
		const float Strands[6] = { 0.4, 0.8, 1.2, 1.6, 1.93, 2.36 };
		float Hung = High + 0.05 * sin(3.1416 * Along), Pixel = max(length(PerHigh + 0.157 * cos(3.1416 * Along) * PerAlong), 1e-5);
		float Wide = max(0.007, Pixel), Barbs = 1.0 - smoothstep(0.006, 0.012, Pixel), Lit = 1.0;
		for (int J = 0; J < 6; ++J)
		{
			float Off = Hung - Strands[J], Stays = J % 2 ? 1.0 - smoothstep(0.10, 0.16, Pixel) : 1.0 - smoothstep(0.045, 0.075, Pixel);
			float Drawn = (Wide - abs(Off)) / Pixel;
			if (Barbs > 0.0)
			{
				// Two short ends crossed, wound on at every sixth of a metre.
				float2 At = float2((frac(Along * 18.0 + 0.37 * J) - 0.5) * 0.167, Off);
				float Ends = min(max(0.0022, 0.6 * Pixel) - abs(abs(At.x) * 0.88 - abs(At.y) * 0.47), 0.019 * Barbs - abs(At.y));
				Drawn = max(Drawn, max(Ends, min(0.009 - abs(At.x), 0.011 * Barbs - abs(At.y))) / Pixel);
			}
			if (Stays > 0.0 && Drawn > -0.5 && Drawn + 0.5 > Cover)
			{
				Cover = saturate(Drawn + 0.5);
				Keep = pow(saturate(0.007 / Wide), 0.6) * Stays;
				Lit = 1.0 + 0.3 * clamp(Off / Wide, -1.0, 1.0);
			}
		}
		C = float3(0.165, 0.168, 0.170) * Lit;
	}
	else
	{
		// The post's two arms and the bar between them that bears the topmost strand.
		float Share = saturate((Across * 0.3 + (High - 1.86) * 0.56) / 0.4036);
		float2 To = float2(Across, High - 1.86) - Share * float2(0.3, 0.56);
		float Arm = length(To), Bar = max(abs(High - 2.34), Across - 0.26);
		float Pixel = max(max(length(PerHigh), length(PerAcross)), 1e-5), Wide = max(0.032, 0.8 * Pixel);
		float Drawn = max(Wide - Arm, max(0.012, 0.8 * Pixel) - Bar) / Pixel;
		Cover = saturate(Drawn + 0.5);
		Keep = pow(saturate(0.032 / Wide), 0.6);
		C = float3(0.125, 0.128, 0.131) * (0.7 + 0.45 * sqrt(saturate(1.0 - Arm * Arm / (Wide * Wide))));
	}
}
// Behind it the sky, low over the horizon the woods in their haze, and from above the land.
float Below = -normalize(Ray).z;
float3 Behind = lerp(lerp(float3(0.13, 0.17, 0.21), float3(0.27, 0.36, 0.46), smoothstep(0.05, 0.10, -Below)), float3(0.17, 0.16, 0.10), smoothstep(0.0, 0.07, Below));
Shine = 0.4 * Keep * (1.0 - Hall);
C *= Keep;
Glow = (C * (LampTint * (Kind.y * lerp(1.0, HallLamps, Hall)) + SkyTint * (Shade * Day * Hall)) + Behind * (1.0 - Keep)) * Scale;
return C * (1.0 - Hall);
)");

	/** What moves in the works: the flag out of the wind, and the sides of a rod too far off for its own width. */
	const TCHAR* const WorksMove = TEXT(R"(
if (Kind.x > 17.0) return Blown * (100.0 * Wind.Waved(D / 100.0, Now).x) + float3(0.0, 0.0, 100.0 * Wind.Lifted(D.x / 100.0, Now));
return Radius > 0.05 ? N * (Thin.Drawn(Radius, Ray) - Radius) : float3(0.0, 0.0, 0.0);
)");

	/** Mast, poles, rails, lamps, flag and the gate's leaves. Nine reads. */
	const TCHAR* const SteelCode = TEXT(R"(
Relief = float3(0.0, 0.0, 1.0);
Open = 1.0;
Rough = 0.9;
Shine = 0.5 * (1.0 - Hall);
if (K == 10 || K == 11)
{
	// A lamp's lit glass; UV2 says how bright.
	float Face = saturate(dot(N, -normalize(Ray)) * 1.5);
	Glow = (K == 10 ? float3(2.6, 2.08, 1.35) : float3(2.2, 0.11, 0.066)) * (lerp(0.6, 1.0, Face) * Kind.y * Lamps * Scale);
	return float3(0.0, 0.0, 0.0);
}
bool bCloth = K >= 17, bCoat = K > 0;
float2 Place = bCloth ? float2(400.0, 900.0) : float2(D.x, max(D.y, 0.0));
float Edge = 1.0 - Shade.y;
float4 Finish = Sheet.Sample(SheetSampler, UV / 150.0);
Finish.rgb /= ScanMean;
float3 Bumps = UnpackNormalMap(Bump.Sample(BumpSampler, UV / 150.0)).xyz, UnderBumps = UnpackNormalMap(RustBump.Sample(RustBumpSampler, UV / 90.0)).xyz;
float3 Beneath = Rust.Sample(RustSampler, UV / 90.0).rgb;
float4 Far = Wear.Sample(WearSampler, UV / 640.0), Near = Wear.Sample(WearSampler, UV / 170.0 + 0.37), Over = Wear.Sample(WearSampler, (UV - float2(0.0, 17.0)) / 640.0), Fine = Grit.Sample(GritSampler, UV / 40.0);
float Leak = Wear.Sample(WearSampler, float2(UV.x / 290.0, min(Place.x / (165.0 + 95.0 * sin(UV.x / 21.0 + 2.0 * sin(UV.x / 57.0))), 0.93))).a;
float2 Rusted, Slope;
float4 Worn = W.WearAt(Place, UV, Far, Near, Over, Edge, 0.0, 1.0, -1.0, bCoat ? 0.11 : 0.10, 0.7, 0.0, Fine, 0.12, 1.0, Rusted, Slope);
if (K == 13 || bCloth) { Worn.xyz = 0.0; Rusted = 0.0; }
else if (bCoat) Worn.x = max(Worn.x, 0.45 * smoothstep(0.60, 0.92, Far.b * 0.45 + Near.b * 0.45 + (Fine.b - 0.5) * 0.3));
float2 Foot = W.FootAt(Place, Far, Near, Worn.w);
float3 C = W.ColorAt(bCoat ? lerp(Same, Finish.rgb, 0.45) : Finish.rgb, bCoat ? W.Coat(K) : float3(0.205, 0.21, 0.215), Shade.x, 1.0, Beneath, float3(0.46, 0.68, 1.0), float3(0.78, 0.6, 0.47),
	float3(0.55, 0.36, 0.24), 0.8, Worn, Rusted, NoSheet, Foot, Place, Leak, Far.b, Fine, 0.4, Nothing, 0.0, 0.0, 0.0);
Relief = W.NormalAt(UV, Bumps, 0.7, UnderBumps, Worn, NoSheet, Slope, Fine, Nothing, 0.0, 0.22, 1.0);
// Cloth has no sheen: as smooth as paint it took the sky's colour and hung there pale.
Rough = bCloth ? 0.98 : lerp(0.52, 0.9, Worn.x);
Open = lerp(1.0, saturate(Shade.x * 1.15), (1.0 - Worn.w) * 0.9) * Day;
// In the hall no sun is left to the shadows, which let it through a leaf's thickness: the sky's share is painted there, as on the walls.
Glow = C * (LampTint * ((Kind.y * 1.15 + W.LowLit(Place.y, LowLight, Hall)) * Lamps) + SkyTint * (Open * Hall)) * Scale;
)");

	/** The apron, the hall's floor and the strip. Seven reads. */
	const TCHAR* const PavingWords = TEXT(R"(
struct FPave
{
	float Line(float D, float Half, float W) { return saturate((min(D + W, Half) - max(D - W, -Half)) / (2.0 * W)); }
	float Box(float2 P, float2 Middle, float2 Half) { float2 D = abs(P - Middle) - Half; return max(D.x, D.y); }
	// Where the smaller noises are read: turned against the strip, or their tiles come round along its edge as an even row of steps.
	float2 Spun(float2 P) { return float2(P.x * 0.851 - P.y * 0.526, P.x * 0.526 + P.y * 0.851); }
	// Half the apron's width by X, as its white line runs.
	float HalfWide(float X)
	{
		float Y = lerp(24.3, 23.4, saturate((X - 14.0) / 16.0));
		Y += -2.8 * saturate((X - 30.0) / 13.0) - 2.8 * saturate((X - 43.0) / 10.0);
		return Y - 4.4 * saturate((X - 53.0) / 13.0) - 1.4 * saturate((X - 66.0) / 9.0);
	}
	// What a damp slab shows of the portal, worked out from its own few measures: the hall's dark mouth or the shut gate, concrete round it, the hill, the sky.
	float3 Mirrored(float3 W, float3 D, float Blur, float GateOpen, float HallLamps, float3 LampTint)
	{
		float3 C = lerp(float3(0.40, 0.46, 0.55), float3(0.14, 0.24, 0.44), pow(saturate(D.z * 1.6), 0.6));
		const float3 Within = float3(0.05, 0.042, 0.034);
		if (W.x < -0.6)
		{
			// From the hall's floor the day is seen through the opening alone, and only past the leaves; all else is its own dark walls.
			if (D.x < 0.02) return Within;
			float3 Out = W - D * (W.x / D.x);
			float Walls = max(Out.z - 10.5, abs(Out.y) - lerp(17.5, 14.5, saturate((Out.z - 7.7) / 2.8)));
			return lerp(Within, C, (1.0 - smoothstep(-0.8, 0.8, Walls)) * GateOpen);
		}
		if (W.x < 0.6) return Within;
		// Looked at from the side the portal runs out of the slab little by little: cut off there, it ended in upright edges.
		float Ahead = smoothstep(0.02, 0.6, -D.x), T = (0.6 - W.x) / min(D.x, -0.02);
		if (Ahead <= 0.0) return C;
		float3 P = W + D * T; float Soft = Blur * (4.0 + T * 0.12) + 0.05;
		float Hill = (1.0 - smoothstep(-Soft, Soft * 2.0, P.z - lerp(17.5, 2.0, saturate((abs(P.y) - 24.0) / 26.0)) - 2.0)) * (1.0 - smoothstep(35.0, 75.0, abs(P.y)));
		C = lerp(C, float3(0.165, 0.160, 0.115), Hill * Ahead);
		float Beam = max(P.z - 12.5, (abs(P.y) - lerp(22.5, 15.5, saturate((P.z - 7.7) / 4.8))) * 0.8);
		C = lerp(C, float3(0.21, 0.20, 0.185), (1.0 - smoothstep(-Soft, Soft, Beam)) * Ahead);
		float Mouth = max(P.z - 10.5, abs(P.y) - lerp(17.5, 14.5, saturate((P.z - 7.7) / 2.8)));
		float Gap = lerp(1.0, 1.0 - smoothstep(-0.4, 0.4, abs(P.y) - 17.5 * GateOpen), step(GateOpen, 0.995)) * step(0.01, GateOpen);
		float3 Hall = float3(0.055, 0.042, 0.03) + HallLamps * LampTint * 0.10 * exp(-abs(P.z - 9.0) / 4.0);
		return lerp(C, lerp(float3(0.115, 0.125, 0.12), Hall, Gap), (1.0 - smoothstep(-Soft, Soft, Mouth)) * Ahead);
	}
};
FPave L;
)");

	const TCHAR* const PavingCode = TEXT(R"(
const float3 LampTint = float3(1.0, 0.76, 0.46), SkyTint = float3(0.336, 0.493, 0.784);
float2 At = UV / 100.0;
float Range = length(Ray) / 100.0;
float3 V = float3(-dot(Ray, AX), -dot(Ray, AY), -Ray.z) / max(length(Ray), 1.0);
float WX = max(0.5 * (abs(ddx(At.x)) + abs(ddy(At.x))), 0.003), WY = max(0.5 * (abs(ddx(At.y)) + abs(ddy(At.y))), 0.003), WM = max(WX, WY);
float M64 = Macro.Sample(MacroSampler, At / 64.0 + 0.37).r, M18 = Macro.Sample(MacroSampler, At / 18.0 + 0.11).r, M4 = Macro.Sample(MacroSampler, L.Spun(At) / 4.2 + 0.71).r, M1 = Macro.Sample(MacroSampler, L.Spun(At) / 1.1 + float2(0.21, 0.43)).r;
bool bHall = At.x < -0.4;
float2 Slab = floor(At / 5.0 + float2(0.0, 0.5));
float2 Q = At - (Slab - float2(0.0, 0.5)) * 5.0;
float4 Own = frac(sin(float4(dot(Slab, float2(12.7, 31.1)) + 1.0, dot(Slab, float2(27.3, 7.9)) + 3.0, dot(Slab, float2(5.3, 19.7)) + 5.0, dot(Slab, float2(41.9, 11.3)) + 7.0)) * 437.585);
bool bNew = Own.w > 0.93, bBroken = Own.z > 0.78 && !bNew;
// Each slab brushed one way or the other, and cut from its own place on the scans.
float2 Turned = Own.x > 0.5 ? float2(1.0, 0.0) : float2(0.0, 1.0);
float2x2 Brushed = float2x2(Turned.x, -Turned.y, Turned.y, Turned.x);
float2 P = mul(Brushed, At);
float Grain = dot(Stone.Sample(StoneSampler, P / 1.35 + Own.xy * float2(7.0, 5.0)).rgb, 0.3333) / ScanMean;
float Blots = dot(Plain.Sample(PlainSampler, P / 5.3 + Own.yz * float2(3.0, 9.0)).rgb, 0.3333) / ScanMean;
float2 Bumps = mul(UnpackNormalMap(Bump.Sample(BumpSampler, P / 1.35 + Own.xy * float2(7.0, 5.0))).xy, Brushed);
float Waiting = At.y > L.HalfWide(At.x) + 0.1 && At.x > 15.0 && At.x < 46.0 ? 1.0 : 0.0;
float3 C = float3(0.202, 0.184, 0.155) * lerp(float3(1.0, 1.0, 1.0), float3(1.045, 1.0, 0.925), Own.z) * (1.0 + 0.18 * Waiting);
C *= (1.0 + (Grain - 1.0) * 0.75) * (1.0 + (Blots - 1.0) * 0.9) * (bNew ? 1.13 : 1.0 + (Own.x - 0.5) * 0.2 + (Own.y - 0.5) * 0.08) * (0.84 + 0.32 * M64);
// Joints, chips and moss in them, cracks right across or a corner off.
float2 ToEdge = min(Q, 5.0 - Q);
float Close = min(ToEdge.x, ToEdge.y), Ragged = (M1 - 0.48) * 0.05;
float Joint = max(L.Line(ToEdge.x, 0.013, WX), L.Line(ToEdge.y, 0.013, WY));
float Chipped = M4 > 0.5 ? L.Line(Close, 0.012 + 0.22 * max(M1 - 0.6, 0.0), WM) : 0.0;
float Moss = smoothstep(0.5, 0.62, M4) * smoothstep(0.42, 0.6, M1) * (bHall ? 0.0 : 1.0);
C *= 1.0 - 0.26 * exp(-max(Close + Ragged, 0.0) / 0.13) * (0.5 + 0.8 * M4);
C *= 1.0 - 0.4 * Chipped;
C = lerp(C, float3(0.055, 0.075, 0.022) * (0.6 + 0.9 * M1), saturate(1.3 * exp(-max(Close + Ragged, 0.0) / 0.035) * Moss));
C *= 1.0 - 0.75 * Joint * (1.0 - 0.5 * Moss);
if (bBroken)
{
	float2 Lean = Own.x > 0.5 ? float2(1.0, 0.16 * (Own.y - 0.5)) : float2(0.16 * (Own.y - 0.5), 1.0);
	float2 Corner = float2(Own.y > 0.5 ? Q.x : 5.0 - Q.x, Own.z > 0.9 && Own.x > 0.3 ? Q.y : 5.0 - Q.y);
	float Crack = (Own.z > 0.9 ? dot(Corner, 0.707) - 1.0 - Own.x : dot(Q - 2.5, Lean) + (Own.y - 0.5) * 1.6) + (M4 - 0.48) * 1.1 + (M1 - 0.48) * 0.22;
	C *= 1.0 - 0.75 * max(L.Line(Crack, 0.007 + 0.012 * smoothstep(0.45, 0.6, M1), WM), Own.y > 0.62 ? L.Line(Crack, 0.045, WM) : 0.0);
	C *= 1.0 - 0.1 * exp(-abs(Crack) / 0.1);
}
)") // In two pieces: the compiler takes no longer text in one.
		TEXT(R"(
// Where the aircraft goes: its wheels' tracks, black drops under its four engines where it stands in the hall and before the players.
float Tracks = 0.22 * exp(-pow((abs(At.y) - 1.75) / 0.42, 2.0)) + 0.12 * exp(-pow(At.y / 0.25, 2.0));
C *= 1.0 - Tracks * (At.x < 80.0 ? 1.0 : 0.5) * (0.35 + 1.1 * M4);
float Spread = (M1 - 0.48) * 1.5 + (M4 - 0.48) * 1.2;
bool bOut = At.x > 15.0;
float2 Drip = float2(At.x - (bOut ? 43.6 : -13.4), abs(At.y) - (bOut ? 3.9 : 7.3));
float Oil = 1.0 - smoothstep(0.35, 1.25, length(Drip) / 0.9 + Spread);
float Spot = length(Q - 1.0 - 3.0 * Own.yx) / (0.12 + 0.38 * Own.z) + (M1 - 0.48) * 1.6;
Oil = max(Oil, Own.w < 0.33 ? 0.55 * (1.0 - smoothstep(0.4, 1.1, Spot)) : 0.0);
// Paint, worn thin: yellow down the middle and round to the waiting side; white at the rim and across before the threshold; the waiting box.
float Holds = smoothstep(0.16, 0.46, 0.5 * (M1 + M4) + (Grain - 1.0) * 0.25) * (1.0 - 0.6 * Joint);
// The yellow one is fresher, and never drawn thinner than a pixel and a half.
float Yellow = L.Line(abs(At.y) - max(0.21, 1.0 * WY), max(0.10, 0.75 * WY), WY) * step(-34.0, At.x) * step(At.x, 338.0);
Yellow = max(Yellow, L.Line(At.x - 47.6, 0.11, WX) * step(abs(At.y), 1.6));
float Edge = L.HalfWide(At.x) - abs(At.y);
bool bPad = At.x > 16.0 && At.x < 45.0 && At.y > 0.0;
float White = At.x > 14.6 && At.x < 75.0 && !bPad ? L.Line(Edge - 1.1, 0.16, WY) : 0.0;
White = max(White, At.x > 75.0 ? L.Line(abs(At.y) - 11.0, 0.14, WY) : 0.0);
// Where the strip ends: a bar right across it, and before that bars that lie the way one rolls.
if (At.x > 335.0)
{
	float Bars = L.Line(abs(frac((abs(At.y) - 1.0) / 2.4) - 0.25) * 2.4, 0.6, WY) * step(1.0, abs(At.y)) * step(abs(At.x - 347.0), 6.0);
	White = max(White, max(Bars, L.Line(At.x - 357.0, 0.6, WX)) * step(abs(At.y), 10.6));
}
White = max(White, L.Line(At.x - 15.0, 0.12, WX) * step(abs(At.y), 23.0));
float2 Rim = float2(min(At.x - 16.8, 44.2 - At.x), 51.2 - At.y);
White = max(White, bPad && At.y > L.HalfWide(At.x) - 1.2 ? max(L.Line(Rim.x, 0.1, WX) * step(0.0, Rim.y), L.Line(Rim.y, 0.1, WY) * step(0.0, Rim.x)) : 0.0);
// The box the players wait in: dashes toward the aircraft, corners elsewhere.
float Ring = L.Box(At, float2(35.0, 38.0), float2(7.5, 10.5));
float Dash = step(frac((abs(abs(At.x - 35.0) - 7.5) < 0.3 ? At.y : At.x) / 1.6), 0.62);
White = max(White, L.Line(Ring, 0.07, WM) * Dash);
C = lerp(C, 0.05, 0.4 * L.Line(At.y, 0.36, WY) * step(-34.0, At.x) * (1.0 - Yellow));
C = lerp(C, float3(0.62, 0.39, 0.045), 0.95 * Yellow * lerp(0.70, 1.0, Holds));
C = lerp(C, float3(0.58, 0.565, 0.51), 0.88 * White * Holds);
C *= 1.0 - 0.66 * Oil;
// Dust and grit that the wind leaves at the foot of the wing walls and before their ends.
float2 Off = float2(At.x - 12.0, 19.4 - abs(At.y));
float Foot = max(Off.x < 0.0 ? lerp(17.55, 19.4, saturate((At.x - 0.6) / 11.4)) - abs(At.y) : (Off.y < 0.0 ? Off.x : length(Off)), 0.0);
float Grit = At.x > -2.0 ? saturate(1.0 - Foot / (0.55 + 0.85 * smoothstep(0.30, 0.65, M4))) : 0.0;
Grit = saturate(2.2 * Grit * sqrt(Grit) * (0.35 + 1.2 * M1));
C = lerp(C, float3(0.100, 0.075, 0.045) * Grain * Grain, 0.85 * Grit);
// Damp: in slow patches, along the joints, more toward the portal, where the hill's water comes down; dry in the hall but for the gate's rain.
float Damp = 0.45 + 0.55 * smoothstep(0.26, 0.62, M18 * 0.70 + M4 * 0.16 + 0.08 * exp(-Close / 0.4) + 0.12 * smoothstep(60.0, 5.0, At.x));
Damp *= bHall ? smoothstep(-9.0, -1.0, At.x) : (At.x > 75.0 ? 0.55 : 1.0);
Damp = max(Damp, Oil * 0.8) * (1.0 - 0.8 * Grit);
C *= lerp(1.0, 0.76, Damp);
// Along its rim the land's earth has washed over it, a stride wide at the most, and moss has taken hold in that: as pale as the land's own, whose
// fringe lies over the edge itself (IronveilMapBunker.cpp's LayFringe). No turf is painted there: it never had the colour of the land it met.
float Fray = bHall || At.x < 14.2 ? 9.0 : (bPad ? min(min(At.x - 15.55, 45.45 - At.x), 52.45 - At.y) : (At.x > 75.0 ? 12.45 - abs(At.y) : Edge + 0.45));
if (bPad) Fray = max(Fray, Edge + 0.45);
if (At.x > 355.0) Fray = min(Fray, 0.35 * (368.0 - At.x));
float Soil = saturate(1.0 - Fray / (0.75 + 1.1 * smoothstep(0.34, 0.66, 0.6 * M4 + 0.4 * M18)));
Soil = saturate(5.0 * Soil) * smoothstep(0.22, 0.72, Soil + (M1 - 0.48) * 0.8 + (Grain - 1.0) * 1.1);
C = lerp(C, lerp(float3(0.128, 0.101, 0.053), float3(0.092, 0.094, 0.038), smoothstep(0.42, 0.62, M4)) * (0.6 + 0.8 * M1) * Grain, 0.9 * Soil);
Damp *= 1.0 - Soil;
float Fine = saturate((60.0 - Range) / 45.0);
Relief = normalize(float3(Bumps * lerp(0.75, 0.16, Damp) * Fine, 1.0));
Rough = lerp(0.9, 0.55, Damp);
// The hall begins under the leaves: a light line of day lay along their feet while it began before them.
float Hall = saturate((-2.2 - At.x) / 0.5), Lamps = lerp(1.0, HallLamps, Hall);
Open = (bHall ? lerp(0.10, 0.75, smoothstep(-26.0, 0.0, At.x)) : lerp(0.62, 1.0, smoothstep(-2.0, 11.0, At.x))) * lerp(1.0, lerp(ShutDay, 1.0, GateOpen), Hall);
// The sheen, painted: what little the damp gives back.
float3 Way = reflect(-V, normalize(float3(Bumps * 0.05 * Fine + (float2(M4, M18) - 0.48) * 0.012, 1.0)));
float Give = (0.03 + 0.97 * pow(1.0 - saturate(V.z), 5.0)) * Damp * 0.72;
// As on the hall's walls: no sun deeper in than it can come, nor behind the shut gate.
float Reach = smoothstep(-22.0, -16.0, At.x) * lerp(1.0, saturate(GateOpen / SunComesIn), Hall);
// The sky is painted in the damp already: with the renderer's own, which knows no occlusion, the slabs turned lilac beside the walls, and blue in the hall.
Shine = 0.12 * (1.0 - Hall);
C *= 1.0 - Give;
// Level slabs get the lamps' light from everywhere, off walls and ceiling too: paler than on the walls, or the whole hall lay in one brown.
Glow = (C * (lerp(LampTint, float3(1.0, 1.0, 1.0), 0.45) * (Lamp.x * Lamps) + SkyTint * (Open * (1.0 - Reach))) + L.Mirrored(float3(At, 0.0), Way, MirrorBlur, GateOpen, HallLamps, LampTint) * Give) * Scale;
return C * Reach;
)");

	/** The hill's granite, drawn out along its length: the beds it broke from. Six reads. */
	const TCHAR* const RockCode = TEXT(R"(
float2 Bed = UV / float2(560.0, 300.0), Near = UV.yx / float2(115.0, 170.0) + 0.3;
float Grain = dot(Rock.Sample(RockSampler, Near).rgb * Mean, 0.3333) / 0.075;
float3 C = Rock.Sample(RockSampler, Bed).rgb * Mean * (0.75 + 0.35 * Grain);
float3 M = UnpackNormalMap(Bump.Sample(BumpSampler, Bed)).xyz, S = UnpackNormalMap(Bump.Sample(BumpSampler, Near)).xyz;
Relief = normalize(float3(M.xy * 1.15 + S.xy * 0.35, M.z));
float Slow = Macro.Sample(MacroSampler, UV / 310.0).r;
C = lerp(C, dot(C, 0.3333) * float3(1.13, 0.98, 0.93), 0.75) * 1.08 * lerp(0.86, 1.14, Own) * lerp(0.80, 1.18, smoothstep(0.35, 0.65, Slow));
// Lichen on what lies open, earth where it goes into the ground.
float Fleck = Macro.Sample(MacroSampler, UV / 130.0 + 0.4).r;
float Lichen = smoothstep(0.35, 0.9, N.z) * smoothstep(0.44, 0.78, Fleck + (Grain - 1.0) * 0.12);
C = lerp(C, float3(0.23, 0.235, 0.15), 0.42 * Lichen);
// The turf climbs it in tongues, dark at their roots, with a damp hem of earth over them: from the apron its foot was a line drawn with a ruler.
float Climbs = 10.0 + (Fleck - 0.5) * 190.0 + (Slow - 0.5) * 70.0;
C *= lerp(float3(0.52, 0.45, 0.37), float3(1.0, 1.0, 1.0), smoothstep(-8.0, 48.0, D.y - max(Climbs, 0.0) + (Slow - 0.5) * 30.0));
float Grass = smoothstep(-16.0, 9.0, Climbs - D.y + (Grain - 1.0) * 22.0);
C = lerp(C, lerp(float3(0.052, 0.054, 0.022), float3(0.106, 0.113, 0.041), saturate(0.55 + (Grain - 1.0) * 0.9)), Grass);
Relief = normalize(lerp(Relief, float3(0.0, 0.0, 1.0), 0.6 * Grass));
Glow = C * float3(1.0, 0.76, 0.46) * (Kind.y * 0.3 * Scale);
return C;
)");

	// -- The lamps' glow.

	/**
	 * Where a card's corner goes, from the eye. A lamp's pool of light turns to the eye about the lamp, a little nearer to it than the lamp; one that
	 * stands no nearer lies on its wall as the mesh has it, for turned to the eye the wall cut it in two. A streak is laid over the slabs from where the lamp is mirrored toward the eye, as long as the eye sees it: so no slab has to work
	 * out any lamp. In metres but for what comes in and goes out.
	 */
	const TCHAR* const CardCode = TEXT(R"(
const float WingEnd = 12.0, WingInner = 19.4, Mouth = 17.6;
float3 Lamp = (Ray - Rest) / 100.0;
float2 Eye = -float2(dot(Lamp, AX), dot(Lamp, AY));
float2 Corner = At;
Shows = Switch.y;
Lies = float4(0.0, 0.0, 0.0, 0.0);
float3 Card = Lamp;
if (Switch.x < 2.5)
{
	float3 To = -Lamp / max(length(Lamp), 0.01);
	// A turning lamp is seen as a flash each time it looks this way.
	float Turn = 6.2831853 * WarningTurn;
	float Flash = saturate(dot(Eye / max(length(Eye), 0.01), float2(cos(Turn), sin(Turn))));
	Shows *= Switch.x < 0.5 ? 1.0 : (Switch.x < 1.5 ? HallLamps : WarningLamps * (0.2 + 0.8 * pow(Flash, 6.0)));
	if (Size.y > 0.0) Card += To * (Size.y / 100.0) + (ResolvedView.ViewRight * At.x + ResolvedView.ViewUp * At.y) * (Size.x / 100.0 * (Shows > 0.004 ? 1.0 : 0.0));
	else Card = Shows > 0.004 ? Ray / 100.0 : float3(0.0, 0.0, 0.0);
}
else
{
	float High = Size.y / 100.0, Up = max(0.03 - Lamp.z, 0.0);
	float L = max(length(Lamp.xy), 0.1);
	float2 Way = Lamp.xy / L, Foot = Local.xy / 100.0 - 0.5 * At, Stands = Foot + Eye;
	float Middle = L * Up / max(Up + High, 0.01), Rise = 0.1 * High / max(High + Up, 0.01) + 0.004;
	float Near = 1.0 / (1.0 / max(Middle, 0.01) + 0.115 / max(Up, 0.01)), Far = min(1.0 / max(1.0 / max(Middle, 0.01) - Rise / max(Up, 0.01), 1e-3), L * 1.02);
	float Along = At.y > 0.0 ? Near : Far, Wide = Size.x * 2.0, Off = At.x * Wide * min(Along, 35.0);
	// None from a lamp on the ground before the threshold that the wing wall's end hides, nor, for one in the hall, from a lamp beside the gate's opening.
	float2 Line = Stands - Foot;
	float AtEnd = Foot.y + Line.y * (WingEnd - Foot.x) / max(Line.x, 1e-3), AtMouth = Foot.y + Line.y * Foot.x / max(-Line.x, 1e-3);
	bool bHidden = High < 1.0 && Foot.x < WingEnd && Stands.x > WingEnd && abs(AtEnd) > WingInner;
	bHidden = bHidden || (Stands.x < 0.0 && Foot.x > 0.0 && abs(AtMouth) > Mouth);
	Shows *= bHidden || Up <= 0.05 ? 0.0 : 1.0;
	Corner = float2(Along, Off);
	Lies = float4(1.0 / max(Middle, 0.01), Up, Rise, Wide);
	Card.xy = Shows > 0.0 ? Way * Along + float2(-Way.y, Way.x) * Off : Lamp.xy;
}
Spot = Local.xy / 100.0 + float2(dot(Card - Ray / 100.0, AX), dot(Card - Ray / 100.0, AY));
Moved = Card * 100.0 - Ray;
return Corner;
)");

	/** What a pixel of a card shows; the light was matched where the wall behind is of a middle grey (0.3 on the screen). */
	const TCHAR* const GlowCode = TEXT(R"(
float A;
if (Shown.y < 0.5)
{
	float R = saturate(1.0 - length(At));
	A = R * R * (0.7 + 0.3 * R * R);
}
else
{
	// At is how far along the way from the eye to the lamp and how far beside it (m).
	float Down = Lies.y * (1.0 / max(length(At), 0.1) - Lies.x);
	float Q = At.y / (Shape.y * min(max(At.x, 0.1), 35.0));
	A = Down > 0.0 ? exp(-Down / 0.045) * saturate(1.0 - Down / 0.115) : pow(saturate(1.0 + Down / Shape.x), 2.0);
	float M4 = Macro.Sample(MacroSampler, L.Spun(Spot) / 4.2 + 0.71).r, M1 = Macro.Sample(MacroSampler, L.Spun(Spot) / 1.1 + float2(0.21, 0.43)).r;
	A *= saturate(exp(-6.0 * Q * Q) - 0.01) * saturate(3.0 - 3.0 * abs(Q)) * (0.25 + 1.1 * smoothstep(0.38, 0.62, 0.5 * M4 + 0.5 * M1));
	// Only the slabs are damp: the earth on their rim does not shine.
	A *= Spot.x < 14.0 || abs(Spot.y) < L.HalfWide(Spot.x) || (Spot.x > 16.0 && Spot.x < 45.0 && Spot.y > 0.0 && Spot.y < 52.0) ? 1.0 : 0.0;
}
return (pow(0.3 + Tint * (A * Shown.x), 2.2) - 0.0707) * Scale;
)");

	/** What the actor tells the bunker's parts (IronveilBunkerData), as the codes name it. */
	FPin HallLamps(FIronveilMaterialGraph& Graph) { return Graph.CustomData(TEXT("HallLamps"), IronveilBunkerData::HallLamps); }
	FPin GateOpen(FIronveilMaterialGraph& Graph) { return Graph.CustomData(TEXT("GateOpen"), IronveilBunkerData::GateOpen); }

	/** A vertex colour with its alpha. */
	FPin WholeColor(FIronveilMaterialGraph& Graph)
	{
		const FPin Color = Graph.VertexColor();
		return Graph.Append(Color, FPin{ Color.Expression, 4 });
	}

	UMaterialInterface* MakeConcrete(const FString& Root, const FSheets& Sheets)
	{
		UMaterial* const Material = IronveilMapMaterials::New(Root, TEXT("M_Bunker_Concrete"));
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin Color = Graph.Custom(*(WallWords() + ConcreteCode),
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("D"), Graph.TexCoord(1) }, { TEXT("Kind"), Graph.TexCoord(2) }, { TEXT("Shade"), WholeColor(Graph) },
				{ TEXT("HallLamps"), HallLamps(Graph) }, { TEXT("GateOpen"), GateOpen(Graph) }, { TEXT("ShutDay"), Graph.Scalar(ShutDay) }, { TEXT("SunComesIn"), Graph.Scalar(SunComesIn) },
				{ TEXT("LowLight"), Graph.ScalarParameter(TEXT("LowLight"), LowLight) }, { TEXT("Scale"), Graph.ScalarParameter(TEXT("LightScale"), LightScale) },
				{ TEXT("ScanMean"), Graph.Scalar(IronveilMapWallArt::ScanMean) }, { TEXT("Sheet"), Graph.TextureObject(Sheets.Cast) },
				{ TEXT("Bump"), Graph.TextureObject(Sheets.CastRelief) }, { TEXT("Stone"), Graph.TextureObject(Sheets.Stone) }, { TEXT("Wear"), Graph.TextureObject(Sheets.Wear) },
				{ TEXT("Grit"), Graph.TextureObject(Sheets.Grit) }, { TEXT("Macro"), Graph.TextureObject(Sheets.Macro) } },
			3, { { TEXT("Relief"), 3 }, { TEXT("Glow"), 3 }, { TEXT("Open"), 1 }, { TEXT("Shine"), 1 } });
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(FPin{ Color.Expression, 1 }, MP_Normal);
		Graph.Output(FPin{ Color.Expression, 2 }, MP_EmissiveColor);
		Graph.Output(FPin{ Color.Expression, 3 }, MP_AmbientOcclusion);
		Graph.Output(Graph.Scalar(0.9f), MP_Roughness);
		// Dry cast concrete shines less than the engine's default.
		Graph.Output(FPin{ Color.Expression, 4 }, MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** Steel under paint and rust: on the gate's bones, whose lowest three metres are lit, or on what stands still, with the flag's cloth. */
	UMaterialInterface* MakeSteel(const FString& Root, const FSheets& Sheets, bool bGate)
	{
		UMaterial* const Material = IronveilMapMaterials::New(Root, bGate ? TEXT("M_Bunker_Gate") : TEXT("M_Bunker_Works"));
		if (!Material)
		{
			return nullptr;
		}
		if (bGate)
		{
			Material->SetMaterialUsage(MATUSAGE_SkeletalMesh);
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin D = Graph.TexCoord(1);
		const FPin Kind = Graph.TexCoord(2);
		const FPin Vertex = Graph.VertexColor();
		const FPin Shade = bGate ? Graph.TexCoord(3) : Graph.Append(FPin{ Vertex.Expression, 1 }, FPin{ Vertex.Expression, 4 });
		const FPin Now = Graph.Time();
		const FPin Radius = Graph.Mul(FPin{ Vertex.Expression, 2 }, Graph.Scalar(IronveilBunkerLook::ThickestRod));
		// In the hall nothing bright lies behind a rod, so there it keeps its colour.
		const TCHAR* const Works = TEXT("if (bCloth)\n{\n\t// A fold's hollow lies in its own shade.\n\tfloat2 Wave = Wind.Waved(D / 100.0, Now) * (Side * 2.0 - 1.0);\n"
			"\tRelief = normalize(float3(Relief.xy - float2(Wave.y, 0.0), 1.0));\n\tC *= 1.0 + 5.5 * Wave.x;\n}\n"
			"if (Radius > 0.05 && Hall < 0.5)\n{\n\tfloat Kept = Thin.Kept(Radius, Ray);\n\tC *= Kept;\n\tGlow = Glow * Kept + Thin.Behind(Ray) * (Scale * (1.0 - Kept));\n}\n");
		const FString Code = WallWords() + (bGate ? FString() : FString(WindWords) + ThinWords) + SteelCode + (bGate ? TEXT("") : Works) + TEXT("return C * (1.0 - Hall);\n");
		const FPin Color = Graph.Custom(*Code,
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("D"), D }, { TEXT("Kind"), Kind }, { TEXT("Shade"), Shade }, { TEXT("Side"), bGate ? Graph.Scalar(1.f) : FPin{ Vertex.Expression, 3 } }, { TEXT("Radius"), bGate ? Graph.Scalar(0.f) : Radius },
				{ TEXT("Now"), Now }, { TEXT("N"), Graph.VertexNormal() }, { TEXT("Ray"), Graph.CameraRelativePosition() },
				{ TEXT("HallLamps"), HallLamps(Graph) }, { TEXT("GateOpen"), GateOpen(Graph) }, { TEXT("ShutDay"), Graph.Scalar(ShutDay) }, { TEXT("SunComesIn"), Graph.Scalar(SunComesIn) },
				{ TEXT("LowLight"), Graph.ScalarParameter(TEXT("LowLight"), bGate ? LowLight : 0.f) }, { TEXT("Scale"), Graph.ScalarParameter(TEXT("LightScale"), LightScale) },
				{ TEXT("ScanMean"), Graph.Scalar(IronveilMapWallArt::ScanMean) }, { TEXT("Sheet"), Graph.TextureObject(Sheets.Paint) },
				{ TEXT("Bump"), Graph.TextureObject(Sheets.PaintRelief) }, { TEXT("Rust"), Graph.TextureObject(Sheets.Rust) }, { TEXT("RustBump"), Graph.TextureObject(Sheets.RustRelief) },
				{ TEXT("Wear"), Graph.TextureObject(Sheets.Wear) }, { TEXT("Grit"), Graph.TextureObject(Sheets.Scuff) } },
			3, { { TEXT("Relief"), 3 }, { TEXT("Glow"), 3 }, { TEXT("Open"), 1 }, { TEXT("Rough"), 1 }, { TEXT("Shine"), 1 } });
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(FPin{ Color.Expression, 1 }, MP_Normal);
		Graph.Output(FPin{ Color.Expression, 2 }, MP_EmissiveColor);
		Graph.Output(FPin{ Color.Expression, 3 }, MP_AmbientOcclusion);
		Graph.Output(FPin{ Color.Expression, 4 }, MP_Roughness);
		Graph.Output(FPin{ Color.Expression, 5 }, MP_Specular);
		if (!bGate)
		{
			const FPin Blown = Graph.LocalToWorldVector(Graph.Color(FLinearColor(0.9439f, 0.3304f, 0.f)));
			Graph.Output(Graph.Custom(*(FString(WindWords) + ThinWords + WorksMove),
				{ { TEXT("D"), D }, { TEXT("Kind"), Kind }, { TEXT("Now"), Now }, { TEXT("Blown"), Blown }, { TEXT("Radius"), Radius }, { TEXT("N"), Graph.VertexNormal() },
					{ TEXT("Ray"), Graph.CameraRelativePosition() } }, 3), MP_WorldPositionOffset);
		}
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** Lattice, fence, crates and the grass at the frame's edges: cards seen from both sides, cut out of one sheet. */
	UMaterialInterface* MakeWire(const FString& Root, const FSheets& Sheets)
	{
		UMaterial* const Material = IronveilMapMaterials::New(Root, TEXT("M_Bunker_Wire"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Masked;
		Material->OpacityMaskClipValue = WireClip;
		Material->TwoSided = true;
		FIronveilMaterialGraph Graph(*Material);
		const FPin Sheet = Graph.Texture(Sheets.Wire, Graph.TexCoord(0));
		const FPin Shade{ Graph.VertexColor().Expression, 1 };
		const FPin Color = Graph.Custom(WireCode,
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Kind"), Graph.TexCoord(2) }, { TEXT("Shade"), Shade }, { TEXT("Ray"), Graph.CameraRelativePosition() },
				{ TEXT("Sheet"), Graph.Append(Sheet, FPin{ Sheet.Expression, 4 }) }, { TEXT("HallLamps"), HallLamps(Graph) }, { TEXT("GateOpen"), GateOpen(Graph) },
				{ TEXT("ShutDay"), Graph.Scalar(ShutDay) }, { TEXT("Scale"), Graph.ScalarParameter(TEXT("LightScale"), LightScale) } },
			3, { { TEXT("Glow"), 3 }, { TEXT("Cover"), 1 }, { TEXT("Shine"), 1 } });
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(FPin{ Color.Expression, 1 }, MP_EmissiveColor);
		Graph.Output(FPin{ Color.Expression, 2 }, MP_OpacityMask);
		Graph.Output(FPin{ Color.Expression, 3 }, MP_Specular);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output(Shade, MP_AmbientOcclusion);
		Graph.Output(Graph.Scalar(0.65f), MP_Roughness);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeRock(const FString& Root, const FSheets& Sheets)
	{
		// The scan's own average colour, which the recipe was made for; the saved one was matched to another picture's.
		const FLinearColor Scanned(0.0828f, 0.0772f, 0.0644f);
		const FLinearColor Saved = IronveilMapPhotos::MeanColor(Sheets.Rock).Get(Scanned);
		UMaterial* const Material = IronveilMapMaterials::New(Root, TEXT("M_Bunker_Rock"));
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin Vertex = Graph.VertexColor();
		const FLinearColor Back(Scanned.R / FMath::Max(Saved.R, 0.01f), Scanned.G / FMath::Max(Saved.G, 0.01f), Scanned.B / FMath::Max(Saved.B, 0.01f));
		const FPin Color = Graph.Custom(RockCode,
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("D"), Graph.TexCoord(1) }, { TEXT("Kind"), Graph.TexCoord(2) }, { TEXT("Own"), FPin{ Vertex.Expression, 4 } },
				{ TEXT("N"), Graph.VertexNormal() }, { TEXT("Mean"), Graph.Color(Back) }, { TEXT("Scale"), Graph.ScalarParameter(TEXT("LightScale"), LightScale) },
				{ TEXT("Rock"), Graph.TextureObject(Sheets.Rock) }, { TEXT("Bump"), Graph.TextureObject(Sheets.RockRelief) }, { TEXT("Macro"), Graph.TextureObject(Sheets.Macro) } },
			3, { { TEXT("Relief"), 3 }, { TEXT("Glow"), 3 } });
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(FPin{ Color.Expression, 1 }, MP_Normal);
		Graph.Output(FPin{ Color.Expression, 2 }, MP_EmissiveColor);
		Graph.Output(FPin{ Vertex.Expression, 1 }, MP_AmbientOcclusion);
		Graph.Output(Graph.Scalar(0.85f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakePaving(const FString& Root, const FSheets& Sheets)
	{
		UMaterial* const Material = IronveilMapMaterials::New(Root, TEXT("M_Bunker_Paving"));
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin Color = Graph.Custom(*(FString(PavingWords) + PavingCode),
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Lamp"), Graph.TexCoord(1) }, { TEXT("Ray"), Graph.CameraRelativePosition() },
				{ TEXT("AX"), Graph.LocalToWorldVector(Graph.Color(FLinearColor(1.f, 0.f, 0.f))) }, { TEXT("AY"), Graph.LocalToWorldVector(Graph.Color(FLinearColor(0.f, 1.f, 0.f))) },
				{ TEXT("HallLamps"), HallLamps(Graph) }, { TEXT("GateOpen"), GateOpen(Graph) }, { TEXT("ShutDay"), Graph.Scalar(ShutDay) }, { TEXT("SunComesIn"), Graph.Scalar(SunComesIn) }, { TEXT("MirrorBlur"), Graph.Scalar(MirrorBlur) },
				{ TEXT("Scale"), Graph.ScalarParameter(TEXT("LightScale"), LightScale) }, { TEXT("ScanMean"), Graph.Scalar(IronveilMapWallArt::ScanMean) },
				{ TEXT("Stone"), Graph.TextureObject(Sheets.Stone) }, { TEXT("Bump"), Graph.TextureObject(Sheets.StoneRelief) }, { TEXT("Plain"), Graph.TextureObject(Sheets.Plain) },
				{ TEXT("Macro"), Graph.TextureObject(Sheets.Macro) } },
			3, { { TEXT("Relief"), 3 }, { TEXT("Glow"), 3 }, { TEXT("Open"), 1 }, { TEXT("Rough"), 1 }, { TEXT("Shine"), 1 } });
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(FPin{ Color.Expression, 1 }, MP_Normal);
		Graph.Output(FPin{ Color.Expression, 2 }, MP_EmissiveColor);
		Graph.Output(FPin{ Color.Expression, 3 }, MP_AmbientOcclusion);
		Graph.Output(FPin{ Color.Expression, 4 }, MP_Roughness);
		Graph.Output(FPin{ Color.Expression, 5 }, MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** Light laid over whatever is behind it; the haze does not dim it. */
	UMaterialInterface* MakeLamps(const FString& Root, const FSheets& Sheets)
	{
		UMaterial* const Material = IronveilMapMaterials::New(Root, TEXT("M_Bunker_Lamps"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->bUseTranslucencyVertexFog = false;
		// The corner; how bright and whether a streak; where it lies (two); its place on the plan.
		Material->NumCustomizedUVs = 5;
		FIronveilMaterialGraph Graph(*Material);
		const FPin At = Graph.TexCoord(0);
		const FPin Size = Graph.TexCoord(1);
		const FPin Switch = Graph.TexCoord(2);
		const FPin Ray = Graph.CameraRelativePosition();
		// From the lamp to the corner as the mesh has it: upright for a pool of light, flat and a metre wide for a streak.
		const FPin Rest = Graph.LocalToWorldVector(Graph.Custom(TEXT("return Switch.x < 2.5 ? float3(0.0, At * Size.x) : float3(At * 50.0, 0.0);"),
			{ { TEXT("At"), At }, { TEXT("Size"), Size }, { TEXT("Switch"), Switch } }, 3));
		const FPin Corner = Graph.Custom(CardCode,
			{ { TEXT("At"), At }, { TEXT("Size"), Size }, { TEXT("Switch"), Switch }, { TEXT("Ray"), Ray }, { TEXT("Rest"), Rest }, { TEXT("Local"), Graph.MeshPosition() },
				{ TEXT("AX"), Graph.LocalToWorldVector(Graph.Color(FLinearColor(1.f, 0.f, 0.f))) }, { TEXT("AY"), Graph.LocalToWorldVector(Graph.Color(FLinearColor(0.f, 1.f, 0.f))) },
				{ TEXT("HallLamps"), HallLamps(Graph) }, { TEXT("WarningLamps"), Graph.CustomData(TEXT("WarningLamps"), IronveilBunkerData::WarningLamps) },
				{ TEXT("WarningTurn"), Graph.CustomData(TEXT("WarningTurn"), IronveilBunkerData::WarningTurn) } },
			2, { { TEXT("Moved"), 3 }, { TEXT("Shows"), 1 }, { TEXT("Lies"), 4 }, { TEXT("Spot"), 2 } });
		const FPin Lies{ Corner.Expression, 3 };
		Graph.Output(FPin{ Corner.Expression, 1 }, MP_WorldPositionOffset);
		Graph.Output(Corner, MP_CustomizedUVs0);
		Graph.Output(Graph.Append(FPin{ Corner.Expression, 2 }, Graph.Step(Graph.Scalar(2.5f), Graph.Mask(Switch, true, false))), MP_CustomizedUVs1);
		Graph.Output(Graph.Mask(Lies, true, true), MP_CustomizedUVs2);
		Graph.Output(Graph.Mask(Lies, false, false, true, true), MP_CustomizedUVs3);
		Graph.Output(FPin{ Corner.Expression, 4 }, MP_CustomizedUVs4);

		Graph.Output(Graph.Custom(*(FString(PavingWords) + GlowCode),
			{ { TEXT("At"), At }, { TEXT("Shown"), Size }, { TEXT("Lies"), Switch }, { TEXT("Shape"), Graph.TexCoord(3) }, { TEXT("Spot"), Graph.TexCoord(4) },
				{ TEXT("Tint"), Graph.VertexColor() }, { TEXT("Scale"), Graph.ScalarParameter(TEXT("LightScale"), LightScale) }, { TEXT("Macro"), Graph.TextureObject(Sheets.Macro) } }, 3), MP_EmissiveColor);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilBunkerLook::Build(const FString& SourceFolder, const FString& Root, FLooks& Out)
{
	using namespace IronveilBunkerLookDetail;

	const FSheets Sheets = LoadSheets(SourceFolder, Root);
	if (!Sheets.IsComplete())
	{
		return false;
	}
	Out.Concrete = MakeConcrete(Root, Sheets);
	Out.Works = MakeSteel(Root, Sheets, /*bGate*/ false);
	Out.Gate = MakeSteel(Root, Sheets, /*bGate*/ true);
	Out.Wire = MakeWire(Root, Sheets);
	Out.Rock = MakeRock(Root, Sheets);
	Out.Paving = MakePaving(Root, Sheets);
	Out.Lamps = MakeLamps(Root, Sheets);
	return Out.Concrete && Out.Works && Out.Gate && Out.Wire && Out.Rock && Out.Paving && Out.Lamps;
}
