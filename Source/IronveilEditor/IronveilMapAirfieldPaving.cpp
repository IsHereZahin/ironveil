#include "IronveilMapAirfieldParts.h"

#include "Algo/Reverse.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

/**
 * The airfield's paving: a runway and a taxiway of old asphalt and an apron of concrete slabs. Each is drawn whole by one
 * material, which works out its lines, joints, stains and tyre marks from the place alone (the vertices carry it in metres),
 * so nothing lies over anything else, no line can fight with the ground, and one finer than a pixel fades instead of
 * flickering. Neither asks more of a phone than the slice's own road.
 */
namespace IronveilMapAirfieldDetail
{
	namespace
	{
		/** The transport's main wheels, so far to each side of its middle (m), and its nose wheel and its ramp's foot along it from there. */
		constexpr double WheelsOut = 1.92;
		constexpr double NoseWheel = 8.12;
		constexpr double RampFoot = -8.1;
		/** The white round painted just past the ground the players wait on (m). */
		constexpr double RingRadius = IronveilDeparture::WaitingRadius / 100.0 + 0.12;

		/** The taxiway's corners are rounded: so wide into the apron, and into the runway (m). */
		constexpr double ApronCorner = 8.0;
		constexpr double RunwayCorner = 10.0;

		/** Its solid ground is boxes this wide (cm), odd in number each way: the middle one carries the whole apron, so nobody walks over a seam. */
		constexpr float SolidSide = 20000.f;
		constexpr int32 SolidNorth = 1;
		constexpr int32 SolidEast = 2;
		constexpr float SolidDepth = 1000.f;

		/** The gravel's places along an edge, never farther apart than this (m). */
		constexpr double VergeStep = 5.5;

		enum EPavingSection : int32
		{
			PavingAsphalt,
			PavingConcrete,
			PavingVerge,
			PavingSectionCount
		};

		/** HLSL that both pavings begin with: how much of a pixel a line, a dash or a box covers. At is the place (m), Eye the way from the camera. */
		const TCHAR* const MarksCode = TEXT(R"(
struct FMarks
{
	float2 DX; float2 DY;
	// Half a pixel's reach over the ground along N (metres).
	float Pixel(float2 N) { return max(0.5 * (abs(dot(DX, N)) + abs(dot(DY, N))), 0.003); }
	// How much of a pixel reaching W to each side of D lies on a line as wide as twice Half: worked out, not sampled, so a line
	// finer than a pixel grows faint and never flickers.
	float Line(float D, float Half, float W) { return saturate((min(D + W, Half) - max(D - W, -Half)) / (2.0 * W)); }
	// The same for dashes of Length every Period.
	float Dashes(float S, float Period, float Length, float W)
	{
		float2 E = float2(S - W, S + W) / Period;
		float2 F = floor(E) * Length + min(frac(E) * Period, Length);
		return saturate((F.y - F.x) / (2.0 * W));
	}
	float Box(float2 P, float2 Middle, float2 Half) { float2 D = abs(P - Middle) - Half; return max(D.x, D.y); }
	// The distance to two strips that run into each other, A and B off them, their corners rounded by R.
	float Joined(float A, float B, float R) { return max(R, min(A, B)) - length(max(float2(R - A, R - B), 0.0)); }
	float Hump(float X) { return exp(-X * X); }
};
FMarks M;
M.DX = ddx(At); M.DY = ddy(At);
float Near = saturate((5000.0 - length(Eye)) / 2000.0);
float M64 = Macro.Sample(MacroSampler, At / 64.0 + 0.37).r;
float M4 = Macro.Sample(MacroSampler, At / 4.2 + 0.71).r;
float WX = M.Pixel(float2(1.0, 0.0));
float WY = M.Pixel(float2(0.0, 1.0));
)");

		/** Asphalt laid in lanes, cracked, repaired and stained, with rubber where the wheels come down and the runway's white and the taxiway's yellow. */
		const TCHAR* const RunwayCode = TEXT(R"(
float M17 = Macro.Sample(MacroSampler, At / 17.0 + float2(0.13, 0.57)).r;
// Across and along the strip this is on, which was laid in lanes, each its own shade and its own place on the tile.
bool bRunway = At.x > 77.0;
float Wide = bRunway ? 5.0 : 6.0;
float2 Q = bRunway ? float2(At.x - RunwayX, At.y) : float2(At.y - TaxiY, At.x);
float2 QX = bRunway ? M.DX : M.DX.yx;
float2 QY = bRunway ? M.DY : M.DY.yx;
float WQ = bRunway ? WX : WY;
float Lane = floor(Q.x / Wide) + (bRunway ? 0.0 : 20.0);
float LaneU = frac(Q.x / Wide);
float3 Own = frac(sin(Lane * float3(12.7, 31.7, 7.9) + float3(3.1, 1.3, 5.7)) * 437.585);
float2 AUV = At / 2.3 + Own.xy;
float3 C = Asphalt.SampleGrad(AsphaltSampler, AUV, M.DX / 2.3, M.DY / 2.3).rgb;
float2 N = 0.0;
[branch] if (Near > 0.0) { N = AsphaltRelief.SampleGrad(AsphaltReliefSampler, AUV, M.DX / 2.3, M.DY / 2.3).rg * 2.0 - 1.0; }

// Cracks, stains and worn paint, from the road's sheet, lane by lane; the seams between the lanes, opened here and there.
float2 Tile = float2(Wide, 13.0);
float4 W = Wear.SampleGrad(WearSampler, float2(Own.x > 0.5 ? LaneU : 1.0 - LaneU, Q.y / 13.0 + Own.x * 7.0), QX / Tile, QY / Tile);
float Age = smoothstep(0.38, 0.62, M64);
float Crack = W.g * smoothstep(0.52, 0.66, M17);
float Seam = M.Line(min(LaneU, 1.0 - LaneU) * Wide, 0.012 + 0.02 * smoothstep(0.4, 0.6, M4), WQ) * smoothstep(0.3, 0.5, M17);

// A lane cut open and closed again now and then, darker or bleached, its joint sealed.
float Cell = floor(Q.y / 37.0);
float3 Roll = frac(sin(float3(Cell * 17.9 + Lane * 7.7 + 2.0, Cell * 5.7 + Lane * 3.1 + 5.0, Cell * 23.3 + Lane * 9.7 + 7.0)) * 437.585);
float2 Lies = float2(0.9 + Roll.y * (Wide - 1.8), (Cell + 0.2 + 0.6 * Roll.y) * 37.0);
float Cut = Roll.x < 0.3 ? M.Box(float2(LaneU * Wide, Q.y), Lies, float2(0.25 + 0.8 * Roll.z, 1.0 + 5.0 * Roll.z * Roll.z)) + (M4 - 0.48) * 0.06 : 9.0;
float WM = max(WX, WY);
float Repaired = saturate(0.5 - Cut / (2.0 * WM));
float Opened = max(max(Crack * (1.0 - 0.7 * Repaired), Seam), M.Line(Cut, 0.015, WM));
C *= 1.0 + (W.r - 0.5) * (0.55 + 0.4 * Age) + Repaired * (Roll.z > 0.6 ? 0.12 : -0.24) + (Own.x - 0.5) * 0.12;
C *= (1.0 - 0.6 * Opened) * (1.0 - 0.22 * W.b * Age) * (0.74 + 0.24 * M64);

// Rubber where the wheels come down, most of it at the end the wind has them land from; the tracks of the turn off the runway.
float Off = abs(At.x - RunwayX);
float V = abs(At.y);
float Touched = (1.0 - smoothstep(262.0, 330.0, V)) * smoothstep(118.0, 190.0, V) * (At.y > 0.0 ? 1.0 : 0.5);
float Rubber = bRunway ? Touched * (0.75 * M.Hump((Off - WheelsOut) / 0.95) + 0.45 * M.Hump((Off - WheelsOut) / 0.28)) : 0.0;
float2 Turn = At - float2(TurnX, TurnY);
float Way = Turn.x < 0.0 ? abs(At.y - TaxiY) : (Turn.y < 0.0 ? abs(length(Turn) - TurnRadius) : (At.y < 230.0 ? Off : 9.0));
float Tracks = 0.16 * M.Hump((Way - WheelsOut) / 0.3);
[branch] if (max(Rubber, Tracks) > 0.01)
{
	float2 Long = float2(2.6, 150.0);
	float Streak = smoothstep(0.3, 0.7, Macro.SampleGrad(MacroSampler, Q / Long + float2(0.0, 0.3), QX / Long, QY / Long).r);
	Rubber = saturate(Rubber * (0.45 + 1.1 * Streak));
	Tracks *= 0.4 + 0.9 * Streak;
}

// White: the sides, but for the taxiway's mouth, the middle, the bars at each end, the marks to aim for, and the runway's figures.
float Paint = 0.0;
[branch] if (bRunway)
{
	float Sides = M.Line(Off - 14.2, 0.225, WX) * (At.x < RunwayX && abs(At.y - TaxiY) < 21.0 ? 0.0 : 1.0) * saturate((444.0 - V) * 4.0);
	float Middle = M.Line(Off, 0.2, WX) * M.Dashes(At.y + 9.0, 30.0, 18.0, WY) * saturate((396.0 - V) * 4.0);
	float Bars = Off > 1.4 && Off < 12.4 ? M.Line(abs(frac((Off - 0.75) / 3.0) - 0.5) * 3.0, 0.75, WX) * M.Line(V - 435.0, 9.0, WY) : 0.0;
	float Aim = M.Line(Off - 5.5, 1.5, WX) * M.Line(V - 248.0, 13.5, WY);
	Paint = max(max(Sides, Middle), max(Bars, Aim));
	[branch] if (V > 403.0 && V < 416.0 && Off < 7.0)
	{
		// Two figures nine metres tall, cut from straight strokes: 27 for whoever lands from the east, 09 from the west.
		float2 P = float2((At.x - RunwayX) * sign(At.y), 414.0 - V);
		bool bLeft = P.x < 0.0;
		P.x += bLeft ? 2.9 : -2.9;
		float Top = M.Box(P, float2(0.0, 8.55), float2(2.0, 0.45));
		float Foot = M.Box(P, float2(0.0, 0.45), float2(2.0, 0.45));
		float Zero = max(M.Box(P, float2(0.0, 4.5), float2(2.0, 4.5)), -M.Box(P, float2(0.0, 4.5), float2(1.1, 3.6)));
		float Two = min(min(Top, M.Box(P, float2(1.55, 7.0), float2(0.45, 2.0))), min(Foot, max(abs(P.x * 0.848 - (P.y - 3.05) * 0.53) - 0.45, M.Box(P, float2(0.0, 3.1), float2(2.0, 2.6)))));
		float Seven = min(Top, max(abs((P.x - 0.25) * 0.943 - (P.y - 4.1) * 0.333) - 0.45, abs(P.y - 4.5) - 4.5));
		float Nine = min(min(max(M.Box(P, float2(0.0, 6.3), float2(2.0, 2.7)), -M.Box(P, float2(0.0, 6.3), float2(1.1, 1.8))), M.Box(P, float2(1.55, 4.5), float2(0.45, 4.5))), Foot);
		float Figure = At.y > 0.0 ? (bLeft ? Two : Seven) : (bLeft ? Zero : Nine);
		Paint = max(Paint, saturate(0.5 - Figure / (2.0 * WM)));
	}
}
float Holds = W.a + (M4 - 0.48) * 0.5;
Paint *= 0.8 * smoothstep(0.3, 0.62, Holds) * (1.0 - 0.7 * Crack) * (1.0 - 0.75 * Repaired);
C = lerp(C, float3(0.52, 0.5, 0.44), Paint);

// Yellow, edged in black: the way off the runway, first beside its middle line, then round and down the taxiway.
float2 Lead = At - float2(TurnX - 0.9, TurnY);
float Yellow = Lead.x < 0.0 ? abs(At.y - TaxiY) : (Lead.y < 0.0 ? abs(length(Lead) - TurnRadius) : (At.y < 58.0 ? abs(Lead.x - TurnRadius) : 9.0));
float WL = M.Pixel(Lead.x < 0.0 ? float2(0.0, 1.0) : (Lead.y < 0.0 ? normalize(Lead + 0.001) : float2(1.0, 0.0)));
C = lerp(C, 0.045, 0.55 * M.Line(Yellow, 0.16, WL));
C = lerp(C, float3(0.5, 0.31, 0.035), 0.85 * M.Line(Yellow, 0.075, WL) * smoothstep(0.2, 0.5, Holds));
C *= (1.0 - 0.62 * Rubber) * (1.0 - Tracks) * (1.0 - 0.7 * M.Line(At.x - ApronX, 0.03, WX));

float Edge = -(At.x > 66.0 ? M.Joined(max(Off - 15.0, V - 450.0), abs(At.y - TaxiY) - 9.0, 10.0) : M.Joined(At.x - ApronX, abs(At.y - TaxiY) - 9.0, 8.0));
float Rough = 0.9 - 0.12 * Paint;
)");

		/** Concrete slabs five metres square with what became of each, oil, the wheels' tracks and the paint of the stand and the waiting round. */
		const TCHAR* const ApronCode = TEXT(R"(
float M1 = Macro.Sample(MacroSampler, At / 1.1 + float2(0.21, 0.43)).r;
// Slabs five metres square, each cast on its own day: its shade, the way it was brushed, and what became of it.
float2 Slab = floor(At / 5.0);
float2 Q = At - Slab * 5.0;
float4 Own = frac(sin(float4(dot(Slab, float2(12.7, 31.1)) + 1.0, dot(Slab, float2(27.3, 7.9)) + 3.0, dot(Slab, float2(5.3, 19.7)) + 5.0, dot(Slab, float2(41.9, 11.3)) + 7.0)) * 437.585);
bool bNew = Own.w > 0.93;
bool bBroken = Own.z > 0.8 && !bNew;
float2 Turned = Own.x > 0.5 ? float2(1.0, 0.0) : float2(0.0, 1.0);
float2x2 Brushed = float2x2(Turned.x, -Turned.y, Turned.y, Turned.x);
float2 P = mul(Brushed, At); float2 PX = mul(Brushed, M.DX); float2 PY = mul(Brushed, M.DY);
float2 PUV = P / 1.35 + Own.xy * float2(7.0, 5.0);
float Grain = dot(Poured.SampleGrad(PouredSampler, PUV, PX / 1.35, PY / 1.35).rgb, float3(0.3, 0.55, 0.15)) / PouredShade;
float Blots = dot(Weathered.SampleGrad(WeatheredSampler, P / 5.3 + Own.yz * float2(3.0, 9.0), PX / 5.3, PY / 5.3).rgb, float3(0.3, 0.55, 0.15)) / WeatheredShade;
float2 N = 0.0;
[branch] if (Near > 0.0) { N = mul(UnpackNormalMap(PouredNormal.SampleGrad(PouredNormalSampler, PUV, PX / 1.35, PY / 1.35)).xy, Brushed) * (bNew ? 0.5 : 1.0); }
float3 C = float3(0.228, 0.216, 0.19) * lerp(float3(1.0, 1.0, 1.0), float3(1.045, 1.0, 0.925), Own.z);
C *= (1.0 + (Grain - 1.0) * (bNew ? 0.45 : 0.8)) * (1.0 + (Blots - 1.0) * (bNew ? 0.45 : 0.95));
C *= (bNew ? 1.17 : 1.0 + (Own.x - 0.5) * 0.2 + (Own.y - 0.5) * 0.08) * (0.84 + 0.32 * M64);

// Joints run full of tar, dirt and here and there moss along them, a slab's edge chipped where it was driven over.
float2 ToEdge = min(Q, 5.0 - Q);
float Ragged = (M1 - 0.48) * 0.05;
float Close = min(ToEdge.x, ToEdge.y);
float Joint = max(M.Line(ToEdge.x, 0.012, WX), M.Line(ToEdge.y, 0.012, WY));
float Chipped = M4 > 0.5 ? M.Line(Close, 0.012 + 0.22 * max(M1 - 0.6, 0.0), max(WX, WY)) : 0.0;
float Moss = smoothstep(0.5, 0.62, M4) * smoothstep(0.42, 0.6, M1);
C *= 1.0 - 0.3 * exp(-max(Close + Ragged, 0.0) / 0.13) * (0.5 + 0.8 * M4);
C *= 1.0 - 0.4 * Chipped;
C = lerp(C, float3(0.055, 0.075, 0.022) * (0.6 + 0.9 * M1), saturate(1.3 * exp(-max(Close + Ragged, 0.0) / 0.035) * Moss));
C *= 1.0 - 0.75 * Joint * (1.0 - 0.5 * Moss);

// Broken right across, or a corner off; some of the cracks filled.
float WM = max(WX, WY);
[branch] if (bBroken)
{
	float2 Lean = Own.x > 0.5 ? float2(1.0, 0.16 * (Own.y - 0.5)) : float2(0.16 * (Own.y - 0.5), 1.0);
	float2 Corner = float2(Own.y > 0.5 ? Q.x : 5.0 - Q.x, Own.z > 0.9 && Own.x > 0.3 ? Q.y : 5.0 - Q.y);
	float Crack = (Own.z > 0.9 ? dot(Corner, 0.707) - 1.0 - Own.x : dot(Q - 2.5, Lean) + (Own.y - 0.5) * 1.6) + (M4 - 0.48) * 1.1 + (M1 - 0.48) * 0.22;
	C *= 1.0 - 0.75 * max(M.Line(Crack, 0.007 + 0.012 * smoothstep(0.45, 0.6, M1), WM), Own.y > 0.62 ? M.Line(Crack, 0.045, WM) : 0.0);
	C *= 1.0 - 0.1 * exp(-abs(Crack) / 0.1);
}

// Where the transport stands: along its nose, and to its right.
float2 Off = At - Stand;
float Ahead = dot(Off, Nose);
float Aside = dot(Off, float2(-Nose.y, Nose.x));
// Oil under its two engines, where the bowser, the pickup and the lorry stand, and a spot of it on every third slab.
float Oil = 0.0;
{
	const float3 Drips[5] = { float3(25.2, 6.7, 1.0), float3(31.7, -0.94, 1.15), float3(5.5, -45.2, 0.8), float3(27.5, -46.6, 0.5), float3(-25.2, 5.2, 0.6) };
	float Spread = (M1 - 0.48) * 1.5 + (M4 - 0.48) * 1.2;
	for (int I = 0; I < 5; ++I)
	{
		float D = length(At - Drips[I].xy) / Drips[I].z + Spread;
		Oil = max(Oil, (1.0 - smoothstep(0.35, 1.25, D)) * (0.55 + 0.45 * (1.0 - smoothstep(0.2, 0.75, D))));
	}
	float Spot = length(Q - 0.8 - 3.4 * Own.yx) / (0.12 + 0.38 * Own.z) + (M1 - 0.48) * 1.6;
	Oil = max(Oil, Own.w < 0.33 ? 0.55 * (1.0 - smoothstep(0.4, 1.1, Spot)) : 0.0);
}

// The way in: down the taxiway's line, round, and straight to the stand. Its wheels' tracks, and the lorries' from the gate.
float2 Round = At - float2(SwingX, TaxiY + SwingRadius);
bool bStraight = Ahead > -3.0;
float Swing = At.x < SwingX && !bStraight ? length(Round) - SwingRadius : 9.0;
float Way = min(abs(Swing), min(At.x >= SwingX && At.y < TaxiY + 6.0 ? abs(At.y - TaxiY) : 9.0, bStraight && Ahead < NoseWheel ? abs(Aside) : 9.0));
float Lorries = At.x < 34.0 ? 0.2 * M.Hump((abs(At.y - (-42.5 + 2.5 * smoothstep(8.0, 30.0, -At.x))) - 0.86) / 0.2) : 0.0;
float Tracks = max(0.24 * M.Hump((Way - WheelsOut) / 0.24), Lorries);
C *= 1.0 - Tracks * (0.35 + 1.1 * M4);

// Paint, worn thin: yellow for the pilot; white for those who board: a round to wait in, a way to the ramp's foot, and the
// corners of the ground the wings need.
float Holds = smoothstep(0.2, 0.5, 0.5 * (M1 + M4) + (Grain - 1.0) * 0.25) * (1.0 - 0.6 * Joint);
float Yellow = max(M.Line(Way, 0.075, WM), M.Line(Ahead - NoseWheel, 0.2, WM) * M.Line(Aside, 1.4, WM));
C = lerp(C, 0.05, 0.45 * M.Line(Way, 0.15, WM));
C = lerp(C, float3(0.52, 0.325, 0.04), 0.88 * Yellow * Holds);
float Behind = RampFoot - Ahead;
float White = Behind > 0.35 && Behind < 14.4 ? M.Line(abs(Aside) - 1.15, 0.06, WM) * M.Dashes(Behind, 1.6, 1.0, WM) : 0.0;
float2 Out = At - Waiting;
float Reach = length(Out);
[branch] if (abs(Reach - RingRadius) < 0.5)
{
	float Open = dot(Out / Reach, Nose);
	White = max(White, M.Line(Reach - RingRadius, 0.06, WM) * M.Dashes(atan2(Out.y, Out.x) * RingRadius, 1.52, 0.95, WM) * (Open < 0.9922 ? 1.0 : 0.0));
}
float2 Box = float2(Ahead > 0.7 ? 11.0 - Ahead : Ahead + 9.6, 16.6 - abs(Aside));
White = max(White, max(M.Line(Box.x, 0.075, WM) * (Box.y > -0.075 && Box.y < 3.0 ? 1.0 : 0.0), M.Line(Box.y, 0.075, WM) * (Box.x > -0.075 && Box.x < 3.0 ? 1.0 : 0.0)));
C = lerp(C, float3(0.55, 0.53, 0.47), 0.85 * White * Holds);
C *= 1.0 - 0.66 * Oil;

// Its edge, but not where the taxiway and the road run on.
float2 Mid = abs(At - ApronMiddle) - ApronHalf;
float2 Fore = abs(At - ForecourtMiddle) - ForecourtHalf;
float Edge = -min(max(Mid.x, Mid.y), max(Fore.x, Fore.y));
Edge = (At.x > ApronX - 1.0 && abs(At.y - TaxiY) < 17.0) || (At.x < 0.0 && abs(At.y - RoadY) < 3.3) ? 9.0 : Edge;
float Rough = lerp(0.9, 0.42, Oil);
)");

		/** How both end: at their edge, in gravel. */
		const TCHAR* const VergeCode = TEXT(R"(
// Its edge breaks up into the gravel beside it.
[branch] if (Edge < 1.0)
{
	float4 Stones = Colours.SampleGrad(ColoursSampler, float3(At, 3.0), M.DX, M.DY);
	float Broken = Macro.SampleGrad(MacroSampler, At / 0.61 + 0.41, M.DX / 0.61, M.DY / 0.61).r - 0.48;
	float Fray = saturate(1.0 - (Edge + (M4 - 0.48) * 0.8 + Broken * 0.3) / 0.32);
	float A = saturate((Fray * 2.0 - 1.0 + (Stones.a - 0.5) * 0.9) * 2.0 + 0.5) * saturate(Fray * 6.0);
	C = lerp(C, Stones.rgb * float3(0.8, 0.74, 0.62), A);
	[branch] if (Near > 0.0 && A > 0.0) { N = lerp(N, Relief.SampleGrad(ReliefSampler, float3(At, 3.0), M.DX, M.DY).xy * 2.0 - 1.0, A); }
	Rough = lerp(Rough, 0.92, A);
}
OutNormal = normalize(float3(N * Near * 0.75, 1.0));
OutRough = Rough;
return C;
)");

		/** The slice's sheets the slabs are made of. */
		const TCHAR* const PouredSheet = TEXT("Photo/T_BD_CC0_ConcretePoured");
		const TCHAR* const WeatheredSheet = TEXT("Photo/T_BD_CC0_ConcreteWeathered");

		/** How bright a sheet is on the whole, for taking its pattern alone: the code holds every texel against it. */
		float ShadeOf(const TCHAR* Sheet)
		{
			const FLinearColor Mean = IronveilMapPhotos::MeanColor(LoadSaved<UTexture2D>(FString(IronveilMapArt::SliceArtRoot) / Sheet)).Get(FLinearColor(0.2f, 0.2f, 0.2f));
			return FMath::Max(Mean.R * 0.3f + Mean.G * 0.55f + Mean.B * 0.15f, 0.01f);
		}

		FString RunwayNumbers()
		{
			const FWayIn& Way = WayIn();
			return FString::Printf(TEXT("const float RunwayX = %.4f; const float ApronX = %.4f; const float TaxiY = %.4f; const float TurnX = %.4f; const float TurnY = %.4f; ")
				TEXT("const float TurnRadius = %.4f; const float WheelsOut = %.4f;\n"),
				RunwayMiddle, Apron.Max.X, Way.TaxiY, Way.TurnMiddle.X, Way.TurnMiddle.Y, FWayIn::TurnRadius, WheelsOut);
		}

		FString ApronNumbers()
		{
			const FWayIn& Way = WayIn();
			auto Pair = [](const TCHAR* Name, const FVector2D& Value) { return FString::Printf(TEXT("const float2 %s = float2(%.5f, %.5f);\n"), Name, Value.X, Value.Y); };
			return FString::Printf(TEXT("const float ApronX = %.4f; const float TaxiY = %.4f; const float SwingX = %.4f; const float SwingRadius = %.4f; const float RoadY = %.4f; "),
				Apron.Max.X, Way.TaxiY, Way.SwingMiddle.X, FWayIn::SwingRadius, RoadY)
				+ FString::Printf(TEXT("const float WheelsOut = %.4f; const float NoseWheel = %.4f; const float RampFoot = %.4f; const float RingRadius = %.4f; const float PouredShade = %.4f; const float WeatheredShade = %.4f;\n"),
					WheelsOut, NoseWheel, RampFoot, RingRadius, ShadeOf(PouredSheet), ShadeOf(WeatheredSheet))
				+ Pair(TEXT("Stand"), Way.Stand) + Pair(TEXT("Nose"), Way.Nose) + Pair(TEXT("Waiting"), IronveilDeparture::Waiting / 100.0)
				+ Pair(TEXT("ApronMiddle"), Apron.GetCenter()) + Pair(TEXT("ApronHalf"), Apron.GetExtent())
				+ Pair(TEXT("ForecourtMiddle"), Forecourt.GetCenter()) + Pair(TEXT("ForecourtHalf"), Forecourt.GetExtent());
		}

		/** A sheet of the slice's, by the name the code knows it under. */
		struct FSheetName
		{
			const TCHAR* Code;
			const TCHAR* Asset;
		};

		/** One paving's material: Surface, begun and ended as both are, reading three sheets of its own. Null when a sheet is missing or the graph fails. */
		UMaterialInterface* PavingMaterial(const TCHAR* Name, const FString& Numbers, const TCHAR* Surface, const FSheetName& First, const FSheetName& Second, const FSheetName& Third)
		{
			const FString Root = IronveilMapArt::SliceArtRoot;
			UTexture2D* const FirstSheet = LoadSaved<UTexture2D>(Root / First.Asset);
			UTexture2D* const SecondSheet = LoadSaved<UTexture2D>(Root / Second.Asset);
			UTexture2D* const ThirdSheet = LoadSaved<UTexture2D>(Root / Third.Asset);
			UTexture2D* const Macro = LoadSaved<UTexture2D>(Root / TEXT("T_BD_Macro"));
			UTexture2DArray* const Colours = LoadSaved<UTexture2DArray>(Root / TEXT("T_SL_GroundLayers"));
			UTexture2DArray* const Relief = LoadSaved<UTexture2DArray>(Root / TEXT("T_SL_GroundRelief"));
			const bool bComplete = FirstSheet && SecondSheet && ThirdSheet && Macro && Colours && Relief;
			UMaterial* const Material = bComplete ? IronveilMapMaterials::New(AirfieldRoot, Name) : nullptr;
			if (!Material)
			{
				return nullptr;
			}
			Material->bTangentSpaceNormal = false;
			FIronveilMaterialGraph Graph(*Material);
			const FString Code = Numbers + MarksCode + Surface + VergeCode;
			// The place comes straight from the texture coordinate: worked out on the way, a phone would halve its precision.
			const FIronveilMaterialPin Out = Graph.Custom(*Code, {
				{ TEXT("At"), Graph.TexCoord(0) }, { TEXT("Eye"), Graph.CameraRelativePosition() },
				{ FName(First.Code), Graph.TextureObject(FirstSheet) }, { FName(Second.Code), Graph.TextureObject(SecondSheet) }, { FName(Third.Code), Graph.TextureObject(ThirdSheet) },
				{ TEXT("Colours"), Graph.TextureObject(Colours) }, { TEXT("Relief"), Graph.TextureObject(Relief) }, { TEXT("Macro"), Graph.TextureObject(Macro) } },
				3, { { TEXT("OutNormal"), 3 }, { TEXT("OutRough"), 1 } });
			Graph.Output(Out, MP_BaseColor);
			Graph.Output({ Out.Expression, 1 }, MP_Normal);
			Graph.Output({ Out.Expression, 2 }, MP_Roughness);
			Graph.Output(Graph.Scalar(0.25f), MP_Specular);
			return IronveilMapMaterials::Finish(Material, Graph);
		}

		UMaterialInterface* RunwayMaterial()
		{
			return PavingMaterial(TEXT("M_HA_Runway"), RunwayNumbers(), RunwayCode, { TEXT("Asphalt"), TEXT("Photo/T_SL_Asphalt") }, { TEXT("AsphaltRelief"), TEXT("T_SL_AsphaltRelief") },
				{ TEXT("Wear"), TEXT("T_SL_RoadWear") });
		}

		UMaterialInterface* ApronMaterial()
		{
			return PavingMaterial(TEXT("M_HA_Apron"), ApronNumbers(), ApronCode, { TEXT("Poured"), PouredSheet }, { TEXT("PouredNormal"), TEXT("Photo/T_BD_CC0_ConcretePouredNormal") },
				{ TEXT("Weathered"), WeatheredSheet });
		}

		/** Paving of one look, cut into pieces that share their corners: no gap shows along a seam that has the same corners on both sides. */
		class FPavedSheet
		{
		public:
			FPavedSheet(FIronveilMeshBuilder& InMesh, int32 InSection) : Mesh(InMesh), Section(InSection) {}

			void Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
			{
				Mesh.AddQuad(Section, Corner(A), Corner(B), Corner(C), Corner(D), FVector3f::UpVector);
			}

			/** The cells between the cuts whose middle is paved. */
			void Grid(TConstArrayView<double> CutsX, TConstArrayView<double> CutsY, TFunctionRef<bool(const FVector2D& Middle)> IsPaved)
			{
				for (int32 X = 1; X < CutsX.Num(); ++X)
				{
					for (int32 Y = 1; Y < CutsY.Num(); ++Y)
					{
						if (IsPaved(FVector2D(CutsX[X - 1] + CutsX[X], CutsY[Y - 1] + CutsY[Y]) * 0.5))
						{
							Quad(FVector2D(CutsX[X - 1], CutsY[Y - 1]), FVector2D(CutsX[X], CutsY[Y - 1]), FVector2D(CutsX[X], CutsY[Y]), FVector2D(CutsX[X - 1], CutsY[Y]));
						}
					}
				}
			}

		private:
			int32 Corner(const FVector2D& At)
			{
				const FIntPoint Millimetres(FMath::RoundToInt32(At.X * 1000.0), FMath::RoundToInt32(At.Y * 1000.0));
				if (const int32* const Before = Corners.Find(Millimetres))
				{
					return *Before;
				}
				const int32 Vertex = Mesh.AddVertex(FVector3f(FVector(At * 100.0, IronveilDeparture::GroundHeight)), FVector3f::UpVector, FLinearColor::White, FVector2f(At));
				Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
				return Corners.Add(Millimetres, Vertex);
			}

			FIronveilMeshBuilder& Mesh;
			int32 Section;
			TMap<FIntPoint, int32> Corners;
		};

		/** The rows (X) the taxiway is cut at from the apron to the runway: close together round its corners. */
		TArray<double> TaxiRows()
		{
			TArray<double> Rows = { Apron.Max.X };
			for (int32 Step = 0; Step <= 5; ++Step)
			{
				Rows.Add(Apron.Max.X + ApronCorner - (ApronCorner - PavingRim) * FMath::Cos(UE_DOUBLE_HALF_PI * Step / 5.0));
			}
			for (int32 Step = 0; Step <= 6; ++Step)
			{
				Rows.Add(RunwayMiddle - RunwayHalf - RunwayCorner + (RunwayCorner - PavingRim) * FMath::Sin(UE_DOUBLE_HALF_PI * Step / 6.0));
			}
			return Rows;
		}

		/** How far the taxiway's asphalt reaches to each side of its middle line at X (m): rounded out into the apron and into the runway. */
		double TaxiReach(double X)
		{
			auto Rounded = [](double Corner, double Past)
			{
				return TaxiHalf + Corner - FMath::Sqrt(FMath::Max(FMath::Square(Corner - PavingRim) - FMath::Square(Past), 0.0));
			};
			const double IntoApron = Apron.Max.X + ApronCorner - X;
			const double IntoRunway = X - (RunwayMiddle - RunwayHalf - RunwayCorner);
			return IntoApron > 0.0 ? Rounded(ApronCorner, IntoApron) : Rounded(RunwayCorner, FMath::Max(IntoRunway, 0.0));
		}

		void AddAsphalt(FIronveilMeshBuilder& Mesh)
		{
			FPavedSheet Sheet(Mesh, PavingAsphalt);
			const double TaxiY = WayIn().TaxiY;
			const double Edge = RunwayHalf + PavingRim;
			// Cut every 25 m, for the haze that phones work out at the corners only, and where the taxiway's own cuts meet it.
			TArray<double> Along = { -RunwayEnd - PavingRim, RunwayEnd + PavingRim, TaxiY };
			for (double Y = -RunwayEnd + 25.0; Y < RunwayEnd; Y += 25.0)
			{
				Along.Add(Y);
			}
			for (const double Aside : { TaxiHalf, TaxiHalf + RunwayCorner })
			{
				Along.Add(TaxiY - Aside);
				Along.Add(TaxiY + Aside);
			}
			Along.Sort();
			Sheet.Grid({ RunwayMiddle - Edge, RunwayMiddle, RunwayMiddle + Edge }, Along, [](const FVector2D&) { return true; });
			const TArray<double> Rows = TaxiRows();
			for (int32 Row = 1; Row < Rows.Num(); ++Row)
			{
				const double Near = TaxiReach(Rows[Row - 1]);
				const double Far = TaxiReach(Rows[Row]);
				const double Reaches[][2] = { { -Near, -Far }, { -TaxiHalf, -TaxiHalf }, { 0.0, 0.0 }, { TaxiHalf, TaxiHalf }, { Near, Far } };
				for (int32 Column = 1; Column < UE_ARRAY_COUNT(Reaches); ++Column)
				{
					Sheet.Quad(FVector2D(Rows[Row - 1], TaxiY + Reaches[Column - 1][0]), FVector2D(Rows[Row], TaxiY + Reaches[Column - 1][1]),
						FVector2D(Rows[Row], TaxiY + Reaches[Column][1]), FVector2D(Rows[Row - 1], TaxiY + Reaches[Column][0]));
				}
			}
		}

		void AddConcrete(FIronveilMeshBuilder& Mesh)
		{
			const double TaxiY = WayIn().TaxiY;
			const double Mouth = TaxiHalf + ApronCorner;
			const FBox2D Whole = Apron.ExpandBy(PavingRim);
			TArray<double> CutsX = { Forecourt.Min.X - PavingRim, Whole.Min.X, Forecourt.Max.X + PavingRim, 12.5, Apron.Max.X, Whole.Max.X };
			TArray<double> CutsY = { Whole.Min.Y, TaxiY - Mouth, TaxiY - TaxiHalf, TaxiY, TaxiY + TaxiHalf, TaxiY + Mouth, Forecourt.Min.Y + PavingRim, Whole.Max.Y, Forecourt.Max.Y };
			CutsX.Sort();
			CutsY.Sort();
			const FBox2D Before(FVector2D(Forecourt.Min.X - PavingRim, Forecourt.Min.Y + PavingRim), FVector2D(Forecourt.Max.X + PavingRim, Forecourt.Max.Y));
			FPavedSheet(Mesh, PavingConcrete).Grid(CutsX, CutsY, [&](const FVector2D& Middle)
			{
				// Beside the taxiway's mouth the slabs' rim goes on; in it the asphalt begins.
				return Before.IsInside(Middle) || (Whole.IsInside(Middle) && (Middle.X < Apron.Max.X || FMath::Abs(Middle.Y - TaxiY) > Mouth));
			});
		}

		/** The corners of the taxiway's one side, from the apron to the runway: Side 1 toward +Y, -1 toward -Y. */
		TArray<FVector2D> TaxiSide(double Side)
		{
			TArray<FVector2D> Points;
			for (const double X : TaxiRows())
			{
				if (X > Apron.Max.X + PavingRim * 0.5)
				{
					Points.Add(FVector2D(X, WayIn().TaxiY + Side * TaxiReach(X)));
				}
			}
			return Points;
		}

		/** The gravel round all of it, but for the hangar's front and the mouth of the road, whose own verge goes on from there. */
		void AddPavingVerge(FIronveilMeshBuilder& Mesh)
		{
			const FBox2D Whole = Apron.ExpandBy(PavingRim);
			const double RunwayWest = -RunwayEnd - PavingRim;
			const double RunwayEast = RunwayEnd + PavingRim;
			const double RunwayNear = RunwayMiddle - RunwayHalf - PavingRim;
			const double RunwayFar = RunwayMiddle + RunwayHalf + PavingRim;
			constexpr double Beyond = 10.0;
			// From the road's far side round the apron and the runway to the hangar.
			TArray<FVector2D> Round = { { Whole.Min.X - Beyond, RoadY - RoadHalf }, { Whole.Min.X, RoadY - RoadHalf }, Whole.Min, { Whole.Max.X, Whole.Min.Y } };
			Round.Append(TaxiSide(-1.0));
			Round.Append({ { RunwayNear, RunwayWest }, { RunwayFar, RunwayWest }, { RunwayFar, RunwayEast }, { RunwayNear, RunwayEast } });
			TArray<FVector2D> Back = TaxiSide(1.0);
			Algo::Reverse(Back);
			Round.Append(Back);
			const double HangarSide = Forecourt.Max.X + PavingRim;
			Round.Append({ Whole.Max, { HangarSide, Whole.Max.Y }, { HangarSide, Forecourt.Max.Y }, { HangarSide, Forecourt.Max.Y + Beyond } });
			// And from the hangar's other side to the road.
			const double Outer = Forecourt.Min.X - PavingRim;
			const double Step = Forecourt.Min.Y + PavingRim;
			const TArray<FVector2D> Short = { { Outer, Forecourt.Max.Y + Beyond }, { Outer, Forecourt.Max.Y }, { Outer, Step }, { Whole.Min.X, Step }, { Whole.Min.X, RoadY + RoadHalf },
				{ Whole.Min.X - Beyond, RoadY + RoadHalf } };
			auto Level = [](const FVector2D&) { return 0.0; };
			AddVerge(Mesh, PavingVerge, VergeAlong(Round, VergeStep), 1.0, Level);
			AddVerge(Mesh, PavingVerge, VergeAlong(Short, VergeStep), 1.0, Level);
		}

		FIronveilMeshCollisionShapes SolidGround()
		{
			const float Top = static_cast<float>(IronveilDeparture::GroundHeight);
			const FVector3f Half(SolidSide * 0.5f, SolidSide * 0.5f, SolidDepth * 0.5f);
			FIronveilMeshCollisionShapes Shapes;
			for (int32 North = -SolidNorth; North <= SolidNorth; ++North)
			{
				for (int32 East = -SolidEast; East <= SolidEast; ++East)
				{
					const FVector3f Middle(North * SolidSide, East * SolidSide, Top - SolidDepth * 0.5f);
					Shapes.Boxes.Add(FBox3f(Middle - Half, Middle + Half));
				}
			}
			return Shapes;
		}

		/** Logs how far the transport's own middle strays from the line painted for it on the way in: they are written down in two places. */
		void CheckLine()
		{
			double Farthest = 0.0;
			for (double Seconds = IronveilDeparture::TouchesDown; Seconds < IronveilDeparture::RampDown; Seconds += 0.1)
			{
				const FVector Middle = IronveilDeparture::AircraftAt(Seconds).Place.GetLocation() - IronveilDeparture::Origin;
				Farthest = FMath::Max(Farthest, WayIn().DistanceTo(FVector2D(Middle) / 100.0));
			}
			if (Farthest > 0.3)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("Airfield: the transport strays %.2f m from its painted line; FWayIn must follow FArrival."), Farthest);
			}
			else
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Airfield: the transport keeps to its painted line within %.2f m."), Farthest);
			}
		}

		/** A lamp on its stem beside the paving, its glass Glass (linear), its foot at Foot (cm). */
		void AddEdgeLamp(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, const FLinearColor& Glass)
		{
			const FLinearColor Iron = Painted(0.09f, 0.09f, 0.085f);
			const FLinearColor Yellow = Painted(0.46f, 0.3f, 0.035f);
			Mesh.AddTube(0, Foot, FVector3f::UpVector, 3.f, 13.f, 11.f, 7, Iron);
			Mesh.AddTube(0, Foot + FVector3f(0.f, 0.f, 3.f), FVector3f::UpVector, 21.f, 2.6f, 2.6f, 5, Yellow, false);
			Mesh.AddTube(0, Foot + FVector3f(0.f, 0.f, 24.f), FVector3f::UpVector, 5.f, 6.5f, 7.f, 7, Yellow);
			Mesh.AddTube(0, Foot + FVector3f(0.f, 0.f, 29.f), FVector3f::UpVector, 8.f, 5.4f, 3.2f, 7, Glass);
		}
	}

	FWayIn::FWayIn()
		: Stand(IronveilDeparture::Stand / 100.0)
		, Nose(FVector2D(1.0, 0.0).GetRotated(IronveilDeparture::StandYaw))
	{
		// Backwards from the stand: the last straight, then the bend to the nose's right hand, whose far side is the taxiway's line.
		SwingMiddle = Stand - Nose * Straight + FVector2D(Nose.Y, -Nose.X) * SwingRadius;
		TaxiY = SwingMiddle.Y - SwingRadius;
		TurnMiddle = FVector2D(RunwayMiddle - TurnRadius, TaxiY + TurnRadius);
	}

	double FWayIn::DistanceTo(const FVector2D& At) const
	{
		const double Ahead = FVector2D::DotProduct(At - Stand, Nose);
		if (Ahead > -Straight && At.Y > TaxiY + SwingRadius * 0.5 && FVector2D::Distance(At, Stand) < 2.0 * SwingRadius)
		{
			return FMath::Abs(FVector2D::CrossProduct(Nose, At - Stand));
		}
		if (At.X < SwingMiddle.X)
		{
			return FMath::Abs(FVector2D::Distance(At, SwingMiddle) - SwingRadius);
		}
		if (At.X < TurnMiddle.X)
		{
			return FMath::Abs(At.Y - TaxiY);
		}
		return At.Y < TurnMiddle.Y ? FMath::Abs(FVector2D::Distance(At, TurnMiddle) - TurnRadius) : FMath::Abs(At.X - RunwayMiddle);
	}

	const FWayIn& WayIn()
	{
		static const FWayIn Way;
		return Way;
	}

	TArray<FVergePoint> VergeAlong(const TArray<FVector2D>& Line, double Step)
	{
		auto OutOf = [&Line](int32 From)
		{
			const FVector2D Along = (Line[From + 1] - Line[From]).GetSafeNormal();
			return FVector2D(Along.Y, -Along.X);
		};
		TArray<FVergePoint> Points;
		for (int32 Index = 1; Index + 1 < Line.Num(); ++Index)
		{
			const FVector2D Before = OutOf(Index - 1);
			const FVector2D After = OutOf(Index);
			const double Turn = FMath::RadiansToDegrees(FMath::Atan2(FVector2D::CrossProduct(Before, After), FVector2D::DotProduct(Before, After)));
			if (Turn > 30.0)
			{
				// Round an outer corner in a fan.
				const int32 Blades = FMath::CeilToInt32(Turn / 23.0);
				for (int32 Blade = 0; Blade <= Blades; ++Blade)
				{
					Points.Add({ Line[Index], Before.GetRotated(Turn * Blade / Blades) });
				}
			}
			else
			{
				// Through any other bend along its mitre, so the gravel keeps its width.
				Points.Add({ Line[Index], (Before + After) / (1.0 + FVector2D::DotProduct(Before, After)) });
			}
			if (Index + 2 < Line.Num())
			{
				const int32 Steps = FMath::CeilToInt32(FVector2D::Distance(Line[Index], Line[Index + 1]) / Step);
				for (int32 Next = 1; Next < Steps; ++Next)
				{
					Points.Add({ FMath::Lerp(Line[Index], Line[Index + 1], static_cast<double>(Next) / Steps), After });
				}
			}
		}
		return Points;
	}

	void AddVerge(FIronveilMeshBuilder& Mesh, int32 Section, const TArray<FVergePoint>& Points, double Wide, TFunctionRef<double(const FVector2D&)> LevelAt)
	{
		/** How far out (m), how far on the way from the paving's level to under the turf, how much gravel, and how ragged it is there. */
		struct FRow
		{
			double Out;
			double Down;
			double Gravel;
			double Ragged;
		};
		const FRow Rows[] = { { -0.2, 0.3, 0.9, 0.0 }, { 0.0, 0.06, 0.9, 0.0 }, { 0.9, 0.1, 0.62, 0.7 }, { 2.0, 0.35, 0.16, 0.7 }, { 3.3, 1.0, 0.0, 0.0 } };
		constexpr int32 NumRows = UE_ARRAY_COUNT(Rows);
		constexpr double UnderTurf = 4.0;
		TArray<int32> Vertices;
		for (const FVergePoint& Point : Points)
		{
			const double Level = LevelAt(Point.Edge);
			const FVector2D End = Point.Edge + Point.Out * Rows[NumRows - 1].Out * Wide;
			const double Low = DrawnLand(End) - TurfDrop - UnderTurf;
			for (const FRow& Row : Rows)
			{
				const FVector2D At = Point.Edge + Point.Out * Row.Out * Wide;
				const double Ragged = (Patches(At, 5.0, 71) + Patches(At, 1.9, 72) - 1.0) * Row.Ragged;
				const float Gravel = static_cast<float>(FMath::Clamp(Row.Gravel + Ragged, 0.0, 1.0));
				const FVector Place(At * 100.0, IronveilDeparture::GroundHeight + FMath::Lerp(Level, Low, Row.Down));
				const int32 Vertex = Mesh.AddVertex(FVector3f(Place), LandNormal(At), FLinearColor(Gravel * 0.3f, Gravel, 0.f, 0.f));
				Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
				Mesh.SetData(Vertex, FVector2f(0.2f, 0.f));
				Vertices.Add(Vertex);
			}
		}
		for (int32 Point = 1; Point < Points.Num(); ++Point)
		{
			for (int32 Row = 1; Row < NumRows; ++Row)
			{
				const int32 Here = Point * NumRows + Row;
				Mesh.AddQuad(Section, Vertices[Here - NumRows - 1], Vertices[Here - NumRows], Vertices[Here], Vertices[Here - 1], FVector3f::UpVector);
			}
		}
	}

	FLinearColor Painted(float R, float G, float B)
	{
		// The white paint's tint and mottle together, and the bend its material reads the vertices' bytes with.
		constexpr float Paint = 0.66f;
		auto Bent = [](float Shade) { return FMath::Pow(FMath::Clamp(Shade / Paint, 0.f, 1.f), 2.2f); };
		return FLinearColor(Bent(R), Bent(G), Bent(B));
	}

	UStaticMesh* BuildPaving(const IronveilMapArt::FLibrary& Art)
	{
		CheckLine();
		UMaterialInterface* const Asphalt = RunwayMaterial();
		UMaterialInterface* const Concrete = ApronMaterial();
		if (!Asphalt || !Concrete)
		{
			return nullptr;
		}
		FIronveilMeshBuilder Mesh(PavingSectionCount);
		AddAsphalt(Mesh);
		AddConcrete(Mesh);
		AddPavingVerge(Mesh);
		UE_LOG(LogIronveilContent, Display, TEXT("Airfield: the paving has %d triangles."), Mesh.NumTriangles());
		// The place its vertices carry must stay exact over the runway's 900 m, or its lines would wander.
		return IronveilMeshAssets::SaveStaticMesh(FString(AirfieldRoot) / TEXT("SM_HA_Paving"), { &Mesh }, { 1.f }, { Asphalt, Concrete, Art.Terrain }, EIronveilMeshCollision::Simple, SolidGround(), -1, true);
	}

	UStaticMesh* BuildLamps(const IronveilMapArt::FLibrary& Art)
	{
		const FLinearColor White = Painted(0.62f, 0.62f, 0.58f);
		const FLinearColor Blue = Painted(0.05f, 0.14f, 0.5f);
		const FLinearColor Green = Painted(0.06f, 0.36f, 0.12f);
		const double TaxiY = WayIn().TaxiY;
		FIronveilMeshBuilder Mesh;
		auto Add = [&Mesh](double X, double Y, const FLinearColor& Glass)
		{
			AddEdgeLamp(Mesh, FVector3f(FVector(X * 100.0, Y * 100.0, IronveilDeparture::GroundHeight - TurfDrop * 0.5)), Glass);
		};
		// White along the runway every 30 m, but not in the taxiway's mouth; green across both its ends; blue round the taxiway.
		constexpr double Beside = RunwayHalf + 1.4;
		for (int32 Pair = -15; Pair < 15; ++Pair)
		{
			const double Y = Pair * 30.0 + 15.0;
			Add(RunwayMiddle + Beside, Y, White);
			if (FMath::Abs(Y - TaxiY) > 21.0)
			{
				Add(RunwayMiddle - Beside, Y, White);
			}
		}
		for (int32 Across = -3; Across <= 3; ++Across)
		{
			Add(RunwayMiddle + Across * 4.6, RunwayEnd + 1.6, Green);
			Add(RunwayMiddle + Across * 4.6, -RunwayEnd - 1.6, Green);
		}
		for (const double Side : { -1.0, 1.0 })
		{
			for (const double X : { 57.5, 63.0, 69.5, 73.6 })
			{
				Add(X, TaxiY + Side * (TaxiReach(X) + 1.1), Blue);
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(FString(AirfieldRoot) / TEXT("SM_HA_Lamps"), { &Mesh }, { 1.f }, { Art.Surface(EMapSurface::PaintWhite) }, EIronveilMeshCollision::None);
	}
}
