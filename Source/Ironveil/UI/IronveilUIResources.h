#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Subsystems/EngineSubsystem.h"
#include "IronveilUIResources.generated.h"

class UTexture2D;
struct FCompositeFont;

enum class EIronveilFont : uint8
{
	DisplaySemiBold,
	DisplayBold,
	Body,
	BodyMedium,
	BodySemiBold,
	Icon
};

/** White (tintable) or baked textures generated in code, so the UI needs no binary art assets. */
enum class EIronveilUITexture : uint8
{
	SoftDisc,
	Ring,
	Glow,
	RadialVignette,
	HorizontalFade,
	VerticalFade,
	SpinnerArc,
	DamageArc,
	/** Touch button: a translucent dark disc with a thin bright rim. */
	TouchDisc,
	/** The same, held down: brighter fill and rim. */
	TouchDiscPressed,
	TouchStickBase,
	TouchStickThumb,
	/** A scope seen from behind: clear lens with a duplex reticle, black all around it. */
	ScopeLens,
	/** A red-dot sight's glowing dot. */
	RedDot,
	Count
};

/**
 * Material Icons glyphs, drawn with EIronveilFont::Icon. Codepoints come from
 * Content/UI/Fonts/MaterialIcons-Regular.codepoints; look new icons up there.
 */
namespace IronveilIcons
{
	inline constexpr TCHAR Health = 0xE87D;      // favorite
	inline constexpr TCHAR Crosshair = 0xE1B3;   // gps_fixed
	inline constexpr TCHAR Headshot = 0xE39E;    // adjust
	inline constexpr TCHAR Aim = 0xE3B4;         // center_focus_strong
	inline constexpr TCHAR Sprint = 0xE566;      // directions_run
	inline constexpr TCHAR Jump = 0xEACF;        // keyboard_double_arrow_up
	inline constexpr TCHAR Reload = 0xE863;      // autorenew
	inline constexpr TCHAR Pause = 0xE034;       // pause
	inline constexpr TCHAR Play = 0xE037;        // play_arrow
	inline constexpr TCHAR Replay = 0xE042;      // replay
	inline constexpr TCHAR Home = 0xE88A;        // home
	inline constexpr TCHAR Power = 0xE8AC;       // power_settings_new
	inline constexpr TCHAR Group = 0xE7EF;       // group
	inline constexpr TCHAR Person = 0xE7FD;      // person
	inline constexpr TCHAR Trophy = 0xEA23;      // emoji_events
	inline constexpr TCHAR Medal = 0xEA3F;       // military_tech
	inline constexpr TCHAR Hourglass = 0xEA5B;   // hourglass_top
	inline constexpr TCHAR Touch = 0xE913;       // touch_app
	inline constexpr TCHAR Mouse = 0xE323;       // mouse
	inline constexpr TCHAR Keyboard = 0xE312;    // keyboard
	inline constexpr TCHAR Leaderboard = 0xF20C; // leaderboard
	inline constexpr TCHAR Spectate = 0xE8F4;    // visibility
	inline constexpr TCHAR Timer = 0xE425;       // timer
	inline constexpr TCHAR Previous = 0xE5CB;    // chevron_left
	inline constexpr TCHAR Next = 0xE5CC;        // chevron_right
	inline constexpr TCHAR Flag = 0xE153;        // flag
	inline constexpr TCHAR Swap = 0xE8D4;        // swap_horiz
	inline constexpr TCHAR Medkit = 0xF109;      // medical_services
	inline constexpr TCHAR Shield = 0xE9E0;      // shield
	inline constexpr TCHAR PickUp = 0xE925;      // pan_tool
	inline constexpr TCHAR Scope = 0xE3DC;       // filter_center_focus
	inline constexpr TCHAR Crouch = 0xEAD0;      // keyboard_double_arrow_down
	inline constexpr TCHAR ZoomIn = 0xE8FF;      // zoom_in
	inline constexpr TCHAR Settings = 0xE8B8;    // settings
	inline constexpr TCHAR SprintLock = 0xE897;  // lock
}

/**
 * Fonts and generated textures for the code-built UI.
 *
 * Fonts load at runtime from the TTF files in Content/UI/Fonts (staged with the game, see DefaultGame.ini), the same
 * way the engine loads its own Roboto. If a file is missing, text falls back to the engine font and a warning is
 * logged. Not created on dedicated servers, which have no UI.
 */
UCLASS()
class IRONVEIL_API UIronveilUIResources : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	static FSlateFontInfo GetFont(EIronveilFont Font, float Size);

	/** A single icon glyph as text, for a text block using EIronveilFont::Icon. */
	static FText GetIconText(TCHAR Glyph);

	/** Null only where the subsystem does not exist (dedicated servers, commandlets). */
	static UTexture2D* GetTexture(EIronveilUITexture Texture);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

private:
	static UIronveilUIResources* Get();

	const TSharedPtr<const FCompositeFont>& GetFamily(EIronveilFont Font);
	UTexture2D* FindOrCreateTexture(EIronveilUITexture Texture);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> Textures;

	TSharedPtr<const FCompositeFont> DisplayFamily;
	TSharedPtr<const FCompositeFont> BodyFamily;
	TSharedPtr<const FCompositeFont> IconFamily;
	bool bFontsLoaded = false;
};
