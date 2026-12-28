#include "UI/IronveilHUD.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Combat/ArmorComponent.h"
#include "Combat/CombatFeedback.h"
#include "Combat/HealthComponent.h"
#include "CanvasItem.h"
#include "Components/CapsuleComponent.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "Core/IronveilTestCommands.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropAir.h"
#include "Drop/IronveilDropTuning.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameMode.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameModes/IronveilBattleRoyaleGameMode.h"
#include "GameModes/IronveilGameState.h"
#include "GlobalRenderResources.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Items/AttachmentDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ThrowableDefinition.h"
#include "Items/ItemPickup.h"
#include "Items/LootBox.h"
#include "Player/IronveilPlayerController.h"
#include "Player/IronveilPlayerState.h"
#include "Player/IronveilProfile.h"
#include "Player/IronveilRewards.h"
#include "Rendering/SlateRenderer.h"
#include "TextureResource.h"
#include "TimerManager.h"
#include "UI/BagScreenWidget.h"
#include "UI/DepartureWidget.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilUIStyle.h"
#include "UI/ItemPresentation.h"
#include "UI/LandingMarkWidget.h"
#include "UI/LootBoxWidget.h"
#include "UI/LootHUDWidget.h"
#include "UI/MapWidgets.h"
#include "UI/MatchOverlayWidget.h"
#include "UI/PerformanceReadoutWidget.h"
#include "UI/TouchHUDWidget.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/IronveilGrenade.h"
#include "Weapons/ThrowComponent.h"
#include "Weapons/WeaponDefinition.h"
#include "World/IronveilAircraftBunker.h"
#include "World/IronveilMapInfo.h"

#define LOCTEXT_NAMESPACE "IronveilHUD"

namespace
{
	/** The scoreboard redraws at most this often; pings and counts change every few frames. */
	constexpr float ScoreboardRefreshInterval = 0.25f;

	// Teammate markers, in layout units (GetLayoutScale), and their height over the capsule top: from the head up a small
	// pointer, the number's plate (and the heart of one who is down beside it), then the words.
	constexpr float TagPointerHalfWidth = 7.f;
	constexpr float TagPointerHeight = 8.f;
	constexpr float TagPlateSize = 26.f;
	constexpr float TagPlateEdge = 2.f;
	constexpr float TagHeartSize = 22.f;
	constexpr float TagHeartGap = 4.f;
	constexpr float TagWordSize = 18.f;
	constexpr float TagAboveHead = 30.f;
	/** And so much higher over one who hangs under a canopy, whose cloth and lines it covered. */
	constexpr float TagAboveCanopy = 440.f;
	/** Least room between one tag's words and the next tag. */
	constexpr float TagWordsClear = 8.f;
	/** And between them and another teammate's plate: nearer, its number reads as part of the name. */
	constexpr float TagPlateClear = 24.f;
	/** Font sizes are points: a point is this many pixels, and a line of text a little taller than its size. */
	constexpr float PixelsPerPoint = 96.f / 72.f;
	constexpr float LineHeightPerSize = 1.2f;

	// The player's marker in the world. It fades out as they arrive, and steps back while they aim.
	constexpr float WorldPinSize = 28.f;
	/** Half the pin's width, as a share of its height, and the room under it when it stands on a teammate's tag. */
	constexpr float WorldPinHalfWidth = 0.3f;
	constexpr float WorldPinTagGap = 3.f;
	constexpr float WorldPinGoneMetres = 5.f;
	constexpr float WorldPinFullMetres = 14.f;
	constexpr float WorldPinAimOpacity = 0.4f;
	/** The pin's tip, from the middle of its glyph, as a share of the glyph's height. */
	constexpr float WorldPinFoot = 0.44f;
	/** How far over and under the player's own height the ground at the marker is looked for (cm). */
	constexpr double MarkerGroundReach = 30000.0;

	/** How long after a shot the Nearby list stays out of the way. */
	constexpr float ShotQuietSeconds = 1.f;

	/** The bag screen's Drop leaves a magazine's worth of ammo at a time (Drop all leaves the rest). */
	constexpr int32 BagAmmoDropStep = 30;

	// The grenade arc: a light line along the predicted flight, and a ring the blast's size where it goes off.
	constexpr float ThrowArcThickness = 3.f;
	const FLinearColor ThrowArcColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.92f);
	constexpr int32 ThrowRingSegments = 40;
	const FLinearColor ThrowRingColor = IronveilUIStyle::DangerColor.CopyWithNewOpacity(0.9f);

	/** The door shuts in this many seconds or fewer: the note says so in amber. */
	constexpr int32 DropUrgentSeconds = 3;
	/** The plane's way leaves the maps in this time once it has flown off. */
	constexpr float FlightLineFadeSeconds = 0.5f;
	/** A press on the whole map's drop button lasts this long. */
	constexpr float MapPressSeconds = 0.1f;

	// The landing ring over the picture. The pointer to one that is out of it keeps this far from the picture's edge (in
	// layout units) and between these shares of its height, clear of the notes over it and of the thumbs.
	constexpr int32 LandingRingSegments = 48;
	/** Over the ground, so its line does not sink into a slope (cm). */
	constexpr float LandingRingClearance = 18.f;
	constexpr float LandingEdgeRoom = 60.f;
	/** A ring whose middle is lower than this lies on the health strip: the pointer takes over, until it is back a little higher up. */
	constexpr float LandingRingLowest = 0.8f;
	constexpr float LandingRingBack = 0.77f;
	/** With its arrow it ends over the health strip. */
	constexpr float LandingPointerLowest = 0.82f;
	constexpr float LandingPointerHighest = 0.26f;
	/** In the picture's lower half, between the stick and the button. */
	constexpr float LandingPointerLeftmost = 0.24f;
	constexpr float LandingPointerRightmost = 0.83f;
	/** Nearer to the ground than this (metres) nobody can turn back any more. */
	constexpr int32 EdgeCallLowest = 10;
	/** Half as wide as the hanging body's legs, with a little air (cm). */
	constexpr float LandingBodyWidth = 34.f;
	/**
	 * With its middle this near the line from the hips to the feet (layout units) only so much of the ring is left, all of it
	 * from the second distance on: flying straight ahead it lies round the player's own body, where a bright ring says that
	 * somebody aims at them.
	 */
	const FVector2f LandingRoundBody(90.f, 140.f);
	constexpr float LandingRoundBodyLeft = 0.25f;

	/** How long after IronveilDropClock::Ends the opening's screen waits at most for the word that its flight is over the land. */
	constexpr double DepartureSettleSeconds = 1.0;
	/**
	 * The match's screen comes up while the cloud is between a fifth and three quarters open: any sooner it would lie on plain
	 * white, and three seconds before the door opens it has to be there.
	 */
	constexpr double MatchScreenFrom = IronveilDropClock::Ends + IronveilDropClock::CloudStays + 0.2 * IronveilDropClock::CloudOpens;
	constexpr double MatchScreenThere = IronveilDropClock::Ends + IronveilDropClock::CloudStays + 0.75 * IronveilDropClock::CloudOpens;
	/** The middle of the hill over the hall, in the bunker's space: there the map has its sign. */
	const FVector2D BunkerHill(-2500.0, 0.0);
	/** From this much of it on, its buttons can be seen well enough to take a touch. */
	constexpr double MatchScreenTouchable = 0.5;

	/** What the players call the bunker this match opens at. */
	FText GetBunkerName(const AIronveilGameState& GameState)
	{
		const AIronveilAircraftBunker* Bunker = AIronveilAircraftBunker::FindAt(*GameState.GetWorld(), GameState.GetDeparture().Site);
		return Bunker ? Bunker->PlaceName : FText::GetEmpty();
	}

	/** The number painted over a seat of the transport: 1 is the first the players take. 0 for whoever has none. */
	int32 GetSeatNumber(const FIronveilBoarder& Boarder)
	{
		return Boarder.IsSet() && Boarder.Seat < IronveilDeparture::SeatCount ? Boarder.Seat + 1 : 0;
	}

	FText GetModeDisplayName(EIronveilTeamMode Mode)
	{
		switch (Mode)
		{
		case EIronveilTeamMode::Teams: return LOCTEXT("ModeTeams", "Teams");
		case EIronveilTeamMode::FreeForAll: return LOCTEXT("ModeFreeForAll", "Free-for-All");
		default: return LOCTEXT("ModeCoop", "Co-op");
		}
	}

	/** The lobby's entry for the map being played; null for a map the lobby does not offer. */
	const FIronveilPlayableMap* FindPlayableMap(const UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		const FString PackageName = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
		return GetDefault<UIronveilSettings>()->PlayableMaps.FindByPredicate([&PackageName](const FIronveilPlayableMap& Playable)
		{
			return Playable.Map.GetLongPackageName() == PackageName;
		});
	}

	FText GetMapDisplayName(const UWorld* World)
	{
		if (!World)
		{
			return FText::GetEmpty();
		}
		if (GetDefault<UIronveilSettings>()->IsBlockoutMap(World))
		{
			return LOCTEXT("TestRangeMap", "Test Range");
		}
		// The lobby's name for the map ("Brackenford"), never the asset's file name ("L_Brackenford").
		const FIronveilPlayableMap* Playable = FindPlayableMap(World);
		if (Playable && !Playable->Name.IsEmpty())
		{
			return FText::FromString(Playable->Name);
		}
		return FText::FromString(UWorld::RemovePIEPrefix(World->GetMapName()));
	}

	/**
	 * The results wait this long at most for a placement that replicates after the match state, before the grant. The
	 * engine sends a PlayerState once a second, so this leaves a second more for a slow or lossy link.
	 */
	constexpr double RewardSettleSeconds = 2.0;

	bool IsFallReport(const FEliminationReport& Report)
	{
		return !Report.Weapon && Report.DamageType.MatchesTag(IronveilTags::Damage_Type_World);
	}

	/** What did it, as a pictogram: the weapon's or throwable's own, else fire, an explosion, the ground for a fall, or the skull. */
	TCHAR GetKillCauseGlyph(const FEliminationReport& Report)
	{
		if (Report.Weapon)
		{
			return IronveilItemPresentation::GetGlyph(*GetDefault<UItemDefinition>(Report.Weapon));
		}
		if (Report.DamageType.MatchesTag(IronveilTags::Damage_Type_Fire))
		{
			return IronveilIcons::Incendiary;
		}
		if (Report.DamageType.MatchesTag(IronveilTags::Damage_Type_Explosive))
		{
			return IronveilIcons::Grenade;
		}
		return IsFallReport(Report) ? IronveilIcons::World : IronveilIcons::Kill;
	}

	FText GetKillCauseName(const FEliminationReport& Report)
	{
		if (Report.Weapon)
		{
			return GetDefault<UItemDefinition>(Report.Weapon)->DisplayName;
		}
		if (Report.DamageType.MatchesTag(IronveilTags::Damage_Type_Fire))
		{
			return LOCTEXT("CauseFire", "Fire");
		}
		if (Report.DamageType.MatchesTag(IronveilTags::Damage_Type_Explosive))
		{
			return LOCTEXT("CauseExplosion", "Explosion");
		}
		// Falls, and falling out of the world: World damage with no causer. Anything else has no name worth showing.
		return IsFallReport(Report) ? LOCTEXT("CauseFall", "Fall") : FText::GetEmpty();
	}

	FIronveilDeathCardView MakeDeathCard(const FEliminationReport& Report, int32 SurvivedSeconds)
	{
		FIronveilDeathCardView Card;
		Card.bHasEliminator = Report.Eliminator != nullptr;
		Card.Headline = Card.bHasEliminator ? FText::FromString(Report.Eliminator->GetPlayerName())
			: (IsFallReport(Report) ? LOCTEXT("FallDamage", "Fall Damage") : LOCTEXT("YouAreOut", "You're Out"));
		Card.bHeadshot = Report.bHeadshot;
		Card.CauseGlyph = GetKillCauseGlyph(Report);
		Card.CauseName = GetKillCauseName(Report);
		Card.DistanceMetres = Card.bHasEliminator ? Report.DistanceMetres : -1;
		Card.SurvivedSeconds = SurvivedSeconds;
		return Card;
	}

	/** The spectate panel's first line: "Eliminated by Kestrel09  ·  Assault Rifle  ·  42 m", or "Eliminated  ·  Fall". */
	FText MakeKilledByLine(const FIronveilDeathCardView& Card)
	{
		// Each part only when it is known, so no dot is left hanging.
		TArray<FText> Parts;
		Parts.Add(Card.bHasEliminator ? FText::Format(LOCTEXT("KilledByName", "Eliminated by {0}"), Card.Headline) : LOCTEXT("KilledByNobody", "Eliminated"));
		if (!Card.CauseName.IsEmpty())
		{
			Parts.Add(Card.CauseName);
		}
		if (Card.bHasEliminator && Card.DistanceMetres >= 0)
		{
			Parts.Add(FText::Format(LOCTEXT("KilledByMetres", "{0} m"), FText::AsNumber(Card.DistanceMetres)));
		}
		return FText::Join(LOCTEXT("KilledBySeparator", "  ·  "), Parts);
	}

	/** "60 XP": what one elimination adds, asked of the rewards' own rules; empty where nothing is earned. */
	FText MakeKillReward(const UWorld* World)
	{
		const FIronveilPlayableMap* Playable = FindPlayableMap(World);
		if (Playable && Playable->bFreeRoam)
		{
			return FText::GetEmpty();
		}
		FIronveilMatchRecord Match;
		const int32 Without = IronveilRewards::Compute(Match, FIronveilDailyProgress()).TotalXP;
		Match.Kills = 1;
		return FText::Format(LOCTEXT("KillReward", "{0} XP"), IronveilRewards::Compute(Match, FIronveilDailyProgress()).TotalXP - Without);
	}

	FText MakeModeAndMap(EIronveilTeamMode Mode, const UWorld* World)
	{
		return FText::Format(LOCTEXT("ModeAndMap", "{0}  ·  {1}"), GetModeDisplayName(Mode), GetMapDisplayName(World));
	}

	/** Team colours in the UI palette. Free-for-all has no sides, so names stay in the text colour. */
	FLinearColor GetTeamDisplayColor(EIronveilTeamMode Mode, int32 TeamId)
	{
		if (Mode != EIronveilTeamMode::FreeForAll)
		{
			if (TeamId == 0)
			{
				return IronveilUIStyle::InfoColor;
			}
			if (TeamId == 1)
			{
				return IronveilUIStyle::DangerColor;
			}
		}
		return IronveilUIStyle::TextColor;
	}

	/**
	 * A player's place in their team, 1 up, in the order of player ids and then of names (bots all share one id), so every
	 * machine gives a teammate the same number.
	 */
	int32 GetTeamNumber(const AIronveilGameState& GameState, const AIronveilPlayerState& Player)
	{
		const auto IsBefore = [](const AIronveilPlayerState& A, const AIronveilPlayerState& B)
		{
			return A.GetPlayerId() != B.GetPlayerId() ? A.GetPlayerId() < B.GetPlayerId() : A.GetPlayerName() < B.GetPlayerName();
		};
		int32 Number = 1;
		for (const APlayerState* Member : GameState.PlayerArray)
		{
			const AIronveilPlayerState* Other = Cast<AIronveilPlayerState>(Member);
			if (Other && Other != &Player && Other->GetTeamId() == Player.GetTeamId() && Other->GetStatus() != EParticipantStatus::Waiting
				&& IsBefore(*Other, Player))
			{
				++Number;
			}
		}
		return Number;
	}

	int32 GetMetresBetween(const FVector& A, const FVector& B)
	{
		return FMath::RoundToInt32(FVector::Dist(A, B) / 100.0);
	}

	/** Pixels to one unit of the widgets' layout, so that what is drawn on the canvas keeps its size beside them on every screen. */
	float GetLayoutScale(const UCanvas& Target)
	{
		return GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(FMath::TruncToInt32(Target.ClipX), FMath::TruncToInt32(Target.ClipY)));
	}

	/** Words or an icon on the canvas with the interface's dark edge, their middle at Middle. Size is in points of the layout. */
	void DrawCanvasWords(UCanvas& Target, UFont* AnyFont, const FText& Words, FSlateFontInfo Font, float Size, const FVector2D& Middle, const FLinearColor& Ink, float Opacity = 1.f)
	{
		const float Scale = GetLayoutScale(Target);
		Font.Size = Size * Scale;
		FCanvasTextItem Item(Middle, Words, Font, Ink.CopyWithNewOpacity(Ink.A * Opacity));
		Item.Font = AnyFont;
		Item.bCentreX = true;
		Item.bCentreY = true;
		Item.bOutlined = true;
		Item.OutlineColor = IronveilUIStyle::HudEdgeColor.CopyWithNewOpacity(IronveilUIStyle::HudEdgeColor.A * Opacity);
		Item.EnableShadow(IronveilUIStyle::ShadowColor, FVector2D(0.f, 2.f * Scale));
		Target.DrawItem(Item);
	}

	/** The room those words take on the canvas. Size is in points on this screen. */
	FVector2D MeasureCanvasWords(const FText& Words, FSlateFontInfo Font, float Size)
	{
		Font.Size = Size;
		return FSlateApplication::IsInitialized()
			? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font))
			: FVector2D(Words.ToString().Len() * Size * 0.6f, Size * PixelsPerPoint * LineHeightPerSize);
	}

	bool IsTaken(const TArray<FBox2D>& Taken, const FBox2D& Box)
	{
		return Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); });
	}

	FText GetTeamDisplayName(EIronveilTeamMode Mode, int32 TeamId)
	{
		if (Mode == EIronveilTeamMode::Coop)
		{
			return TeamId == 0 ? LOCTEXT("SquadTeam", "Squad") : LOCTEXT("HostileTeam", "Hostiles");
		}
		return TeamId == 0 ? LOCTEXT("BlueTeam", "Blue Team") : LOCTEXT("RedTeam", "Red Team");
	}

	/** Names ending in a number compare by that number, so "Bot 2" comes before "Bot 10". */
	bool IsNameBefore(const FString& A, const FString& B)
	{
		auto SplitTrailingNumber = [](const FString& Name, FString& OutPrefix, int32& OutNumber)
		{
			int32 DigitsStart = Name.Len();
			while (DigitsStart > 0 && FChar::IsDigit(Name[DigitsStart - 1]))
			{
				--DigitsStart;
			}
			OutPrefix = Name.Left(DigitsStart);
			OutNumber = DigitsStart < Name.Len() ? FCString::Atoi(*Name.Mid(DigitsStart)) : -1;
		};

		FString PrefixA;
		FString PrefixB;
		int32 NumberA = -1;
		int32 NumberB = -1;
		SplitTrailingNumber(A, PrefixA, NumberA);
		SplitTrailingNumber(B, PrefixB, NumberB);
		if (PrefixA == PrefixB && NumberA != NumberB)
		{
			return NumberA < NumberB;
		}
		return A < B;
	}

	/** Finished places first (best first), then the living, then by eliminations. */
	bool IsRankedAbove(const FScoreboardRow& A, const FScoreboardRow& B)
	{
		if (A.Placement > 0 && B.Placement > 0 && A.Placement != B.Placement)
		{
			return A.Placement < B.Placement;
		}
		if (A.bAlive != B.bAlive)
		{
			return A.bAlive;
		}
		if (A.Eliminations != B.Eliminations)
		{
			return A.Eliminations > B.Eliminations;
		}
		return IsNameBefore(A.Name, B.Name);
	}

	/**
	 * The nearest item in reach that Character can use and has room for, or a weapon to swap for; null when there is none. What
	 * would only be refused offers no button and hides nothing behind it: its row in the Nearby list says what it is.
	 */
	AIronveilItemPickup* FindNearestWanted(const AIronveilCharacter& Character)
	{
		AIronveilItemPickup* Nearest = nullptr;
		double NearestSquared = FMath::Square(Character.GetPickupReach());
		for (TActorIterator<AIronveilItemPickup> It(Character.GetWorld()); It; ++It)
		{
			const double Squared = FVector::DistSquared(It->GetActorLocation(), Character.GetActorLocation());
			if (Squared <= NearestSquared && It->IsAvailable() && It->GetContents().Item && IronveilItemPresentation::IsUseful(It->GetContents(), Character)
				&& (It->IsUsefulTo(&Character) || It->NeedsSwapFor(&Character)))
			{
				Nearest = *It;
				NearestSquared = Squared;
			}
		}
		return Nearest;
	}
}

AIronveilHUD::AIronveilHUD()
{
	PrimaryActorTick.bCanEverTick = true;
	HUDWidgetClass = UIronveilHUDWidget::StaticClass();
	OverlayWidgetClass = UMatchOverlayWidget::StaticClass();
}

void AIronveilHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}
	// Again for a match opened without the lobby, and for this world's sound.
	UIronveilInterfaceSettings::Apply(GetWorld());

	HUDWidget = CreateWidget<UIronveilHUDWidget>(PlayerController, HUDWidgetClass);
	if (HUDWidget)
	{
		HUDWidget->AddToViewport(0);
	}

	OverlayWidget = CreateWidget<UMatchOverlayWidget>(PlayerController, OverlayWidgetClass);
	if (OverlayWidget)
	{
		OverlayWidget->AddToViewport(10);
		OverlayWidget->OnResumeRequested.AddUObject(this, &ThisClass::HandleResume);
		OverlayWidget->OnRestartRequested.AddUObject(this, &ThisClass::HandleRestart);
		OverlayWidget->OnMainMenuRequested.AddUObject(this, &ThisClass::HandleMainMenu);
		OverlayWidget->OnQuitRequested.AddUObject(this, &ThisClass::HandleQuit);
		OverlayWidget->OnSettingsRequested.AddUObject(this, &ThisClass::HandleSettingsRequested);
		OverlayWidget->OnSettingsChanged.AddUObject(this, &ThisClass::HandleSettingsChanged);
		OverlayWidget->OnSettingsClosed.AddUObject(this, &ThisClass::HandleSettingsClosed);
	}

	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->OnHitConfirmed.AddUObject(this, &ThisClass::HandleHitConfirmed);
		IronveilController->OnDamageTaken.AddUObject(this, &ThisClass::HandleDamageTaken);
	}

	if (IronveilTouchControls::ShouldShow())
	{
		ShowTouchControls(PlayerController);
	}
	ShowMapLayer(PlayerController);

	// Over the touch controls, so the nearby list's rows can be tapped, and over the loot box, whose shade would dim the
	// notices of what was just taken from it.
	LootLayer = CreateWidget<ULootHUDWidget>(PlayerController, ULootHUDWidget::StaticClass());
	if (LootLayer)
	{
		LootLayer->AddToViewport(9);
		LootLayer->OnTake.AddUObject(this, &ThisClass::HandleNearbyTake);
	}

	BindToGameState();
	ApplyInputMode(false);

	IronveilTestCommands::Schedule(PlayerController, IronveilTestCommands::EScript::HUD);
}

void AIronveilHUD::ShowTouchControls(APlayerController* PlayerController)
{
	// Our own controls replace the engine's virtual joystick, which mobile platforms would otherwise add.
	PlayerController->ActivateTouchInterface(nullptr);

	// Above the HUD, below the match overlay.
	TouchWidget = CreateWidget<UTouchHUDWidget>(PlayerController, UTouchHUDWidget::StaticClass());
	if (TouchWidget)
	{
		TouchWidget->OnHealChosen = [this](TSubclassOf<UHealingDefinition> Item)
		{
			if (AIronveilCharacter* Character = Cast<AIronveilCharacter>(GetOwningPawn()))
			{
				// The one the press began with gives way: the player has just said which they want.
				Character->InterruptHealing();
				Character->StartHealing(Item);
				ChosenHeal = Item;
			}
		};
		TouchWidget->OnLeaveRequested = [this]()
		{
			HandleMainMenu();
		};
		TouchWidget->AddToViewport(5);
	}
	if (HUDWidget)
	{
		HUDWidget->SetTouchLayout(true);
	}
}

void AIronveilHUD::ShowMapLayer(APlayerController* PlayerController)
{
	MapInfo = AIronveilMapInfo::Find(GetWorld());
	if (!MapInfo.IsValid() || !MapInfo->MapTexture)
	{
		return;
	}
	// Over the HUD, under the touch controls (whose map button sits on the minimap).
	MapWidget = CreateWidget<UMapHUDWidget>(PlayerController, UMapHUDWidget::StaticClass());
	if (!MapWidget)
	{
		return;
	}
	MapWidget->AddToViewport(1);
	MapWidget->SetMap(MapInfo.Get());
	if (TouchWidget)
	{
		TouchWidget->SetMinimapShown(true);
	}
}

void AIronveilHUD::AddScreen(UUserWidget& Screen, int32 Order)
{
	Screen.AddToViewport(Order);
	ScreenAddedAt = GFrameCounter;
}

void AIronveilHUD::RestateLayers()
{
	// Slate redraws a phone's screen only where something changed (Slate.EnableGlobalInvalidation). A widget that is added
	// makes it build the list of all the layers anew, and a layer hidden in that same frame then vanishes from the picture
	// but not from what takes touches: the first crate of a match opened under the Open button, which nobody saw and which
	// swallowed every press on Take all. Said again once that frame is drawn, it is heard.
	if (!ScreenAddedAt.IsSet() || GFrameCounter <= ScreenAddedAt.GetValue())
	{
		return;
	}
	ScreenAddedAt.Reset();
	const UUserWidget* const Shown[] = { HUDWidget, MapWidget, TouchWidget, PerformanceReadout, DepartureWidget, BagWidget, FullMapWidget, LootWidget, LootLayer,
		OverlayWidget };
	for (const UUserWidget* Layer : Shown)
	{
		if (const TSharedPtr<SWidget> Drawn = Layer ? Layer->GetCachedWidget() : nullptr)
		{
			Drawn->Invalidate(EInvalidateWidgetReason::Visibility);
		}
	}
}

void AIronveilHUD::UpdatePerformanceReadout()
{
	const bool bWanted = UIronveilInterfaceSettings::Get().bPerformanceReadout;
	if (bWanted == (PerformanceReadout != nullptr))
	{
		return;
	}
	if (!bWanted)
	{
		PerformanceReadout->RemoveFromParent();
		PerformanceReadout = nullptr;
		return;
	}
	PerformanceReadout = CreateWidget<UPerformanceReadoutWidget>(GetOwningPlayerController(), UPerformanceReadoutWidget::StaticClass());
	if (PerformanceReadout)
	{
		// Over the touch controls, under every screen that covers the match.
		AddScreen(*PerformanceReadout, 6);
	}
}

void AIronveilHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AIronveilGameState* GameState = BoundGameState.Get())
	{
		GameState->OnEliminationReported.Remove(EliminationHandle);
	}
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->OnHitConfirmed.RemoveAll(this);
		IronveilController->OnDamageTaken.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

AIronveilPlayerController* AIronveilHUD::GetIronveilController() const
{
	return Cast<AIronveilPlayerController>(GetOwningPlayerController());
}

void AIronveilHUD::BindToGameState()
{
	// Clients receive the GameState some time after the HUD exists, so binding is retried until it succeeds.
	if (BoundGameState.IsValid())
	{
		return;
	}

	if (AIronveilGameState* GameState = GetWorld()->GetGameState<AIronveilGameState>())
	{
		BoundGameState = GameState;
		EliminationHandle = GameState->OnEliminationReported.AddUObject(this, &ThisClass::HandleElimination);
	}
}

void AIronveilHUD::DrawHUD()
{
	Super::DrawHUD();
	DrawWorldTags();
	DrawThrowArc();
	ShowLandingSpot();
	ShowAirStreaks();
}

void AIronveilHUD::ShowAirStreaks()
{
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Character = Viewer ? Cast<AIronveilCharacter>(Viewer->GetPawn()) : nullptr;
	if (!Canvas || !HUDWidget)
	{
		return;
	}
	FIronveilAirStreaks Streaks;
	if (Character && Character->GetDropAir() && Viewer->PlayerCameraManager && Viewer->GetViewTarget() == Character && !IsFullMapOpen())
	{
		const APlayerCameraManager& Camera = *Viewer->PlayerCameraManager;
		Streaks = Character->GetDropAir()->GetStreaks(Camera.GetCameraRotation(), Camera.GetFOVAngle(), Canvas->ClipX / Canvas->ClipY);
	}
	HUDWidget->ShowAirStreaks(Streaks);
}

void AIronveilHUD::ShowLandingSpot()
{
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Character = Viewer ? Cast<AIronveilCharacter>(Viewer->GetPawn()) : nullptr;
	if (!Canvas || !HUDWidget)
	{
		return;
	}
	FIronveilLandingView View;
	if (Character && Character->IsAlive() && Character->GetLandingSpot().IsShown() && Viewer->GetViewTarget() == Character && !IsFullMapOpen())
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		Viewer->GetPlayerViewPoint(ViewLocation, ViewRotation);
		GatherLandingView(*Character, ViewLocation, ViewRotation, View);
	}
	bLandingPointed = View.bPointer;
	HUDWidget->ShowLanding(View);
}

void AIronveilHUD::GatherLandingView(const AIronveilCharacter& Character, const FVector& ViewLocation, const FRotator& ViewRotation, FIronveilLandingView& OutView) const
{
	const FIronveilLandingSpot& Spot = Character.GetLandingSpot();
	OutView.Strength = Spot.Strength;
	OutView.bAtBorder = Spot.bAtBorder;
	const FVector2f Screen(Canvas->ClipX, Canvas->ClipY);
	const FVector Seen = ViewRotation.UnrotateVector(Spot.Place - ViewLocation);
	const auto OnScreen = [&](const FVector& World)
	{
		const FVector Projected = Canvas->Project(World);
		return FVector2f(Projected.X, Projected.Y) / Screen;
	};
	// Nearer to the picture's edge than this and it is as good as lost.
	const FVector2f Room = FVector2f(LandingEdgeRoom * GetLayoutScale(*Canvas)) / Screen;
	const FVector2f Middle = Seen.X > 10.0 ? OnScreen(Spot.Place) : FVector2f(-1.f);
	if (Middle.X < Room.X || Middle.X > 1.f - Room.X || Middle.Y < Room.Y || Middle.Y > (bLandingPointed ? LandingRingBack : LandingRingLowest))
	{
		// From the middle of the picture the way the head would turn to it, as far as the pointer may stand.
		const FVector2f Turn(Seen.Y, -Seen.Z);
		const FVector2f Way = Turn.IsNearlyZero() ? FVector2f(0.f, 1.f) : Turn.GetSafeNormal();
		const FVector2f Reach((0.5f - Room.X) * Screen.X, (Way.Y > 0.f ? LandingPointerLowest - 0.5f : 0.5f - LandingPointerHighest) * Screen.Y);
		const float Along = FMath::Min(FMath::IsNearlyZero(Way.X) ? UE_BIG_NUMBER : Reach.X / FMath::Abs(Way.X), FMath::IsNearlyZero(Way.Y) ? UE_BIG_NUMBER : Reach.Y / FMath::Abs(Way.Y));
		OutView.bPointer = true;
		OutView.PointerAt = FVector2f(0.5f) + Way * Along / Screen;
		if (OutView.PointerAt.Y > 0.5f)
		{
			OutView.PointerAt.X = FMath::Clamp(OutView.PointerAt.X, LandingPointerLeftmost, LandingPointerRightmost);
		}
		OutView.PointerWay = Way;
		OutView.Metres = FMath::RoundToInt(Spot.Distance / 100.f);
		return;
	}
	const FVector AxisA = FVector::CrossProduct(Spot.Up, FMath::Abs(Spot.Up.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector AxisB = FVector::CrossProduct(Spot.Up, AxisA);
	// The body stands in front of it: a limb's width round the line from its hips to its feet, on the screen.
	const FVector Body = Character.GetActorLocation();
	const float HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector2f Hips = OnScreen(Body + FVector(0.0, 0.0, HalfHeight * 0.6)) * Screen;
	const FVector2f Feet = OnScreen(Body - FVector(0.0, 0.0, HalfHeight)) * Screen;
	const float LimbWidth = LandingBodyWidth * FVector2f::Distance(Hips, Feet) / (HalfHeight * 1.6f);
	const auto FromBody = [&](const FVector2f& Point)
	{
		return FVector2f::Distance(FVector2f(FMath::ClosestPointOnSegment2D(FVector2D(Point), FVector2D(Hips), FVector2D(Feet))), Point);
	};
	OutView.Strength *= FMath::Lerp(LandingRoundBodyLeft, 1.f, FMath::SmoothStep(LandingRoundBody.X, LandingRoundBody.Y, FromBody(Middle * Screen) / GetLayoutScale(*Canvas)));
	for (int32 Segment = 0; Segment <= LandingRingSegments; ++Segment)
	{
		const float Angle = UE_TWO_PI * Segment / LandingRingSegments;
		const FVector2f Point = OnScreen(Spot.Place + Spot.Up * LandingRingClearance + (AxisA * FMath::Cos(Angle) + AxisB * FMath::Sin(Angle)) * Spot.Width * 0.5f);
		OutView.Ring.Add(Point);
		OutView.Behind.Add(FromBody(Point * Screen) < LimbWidth);
	}
}

void AIronveilHUD::DrawThrowArc()
{
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Character = Viewer ? Cast<AIronveilCharacter>(Viewer->GetPawn()) : nullptr;
	const UThrowComponent* Throw = Character ? Character->GetThrow() : nullptr;
	FVector Position;
	FVector Velocity;
	if (!Canvas || !Throw || !Throw->IsAiming() || !Throw->GetLaunch(Position, Velocity))
	{
		return;
	}

	// The flight as the grenade will fly it: gravity, every bounce, to where it lies when the fuse runs out.
	TArray<FVector> Points;
	FVector Rest;
	FVector RestNormal;
	AIronveilGrenade::PredictFlight(GetWorld(), Character, Position, Velocity, Throw->GetFuseSeconds(), Points, Rest, RestNormal, Throw->BurstsOnImpact());

	FVector ViewLocation;
	FRotator ViewRotation;
	Viewer->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector ViewDirection = ViewRotation.Vector();
	auto OnScreen = [&](const FVector& World, FVector2D& OutScreen)
	{
		if (FVector::DotProduct(World - ViewLocation, ViewDirection) <= 10.f)
		{
			return false;
		}
		const FVector Projected = Canvas->Project(World);
		OutScreen = FVector2D(Projected.X, Projected.Y);
		return true;
	};

	// A light line along the path, a dark edge under it so it reads over sky and sand alike.
	const float Scale = GetLayoutScale(*Canvas);
	FVector2D Previous;
	bool bHasPrevious = false;
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		FVector2D Screen;
		const bool bVisible = OnScreen(Points[Index], Screen);
		if (bVisible && bHasPrevious && Index > 1)
		{
			const float Fade = 1.f - 0.45f * static_cast<float>(Index) / Points.Num();
			FCanvasLineItem Edge(Previous, Screen);
			Edge.SetColor(FLinearColor(0.f, 0.f, 0.f, 0.45f * Fade));
			Edge.LineThickness = ThrowArcThickness * 2.2f * Scale;
			Canvas->DrawItem(Edge);
			FCanvasLineItem Line(Previous, Screen);
			Line.SetColor(ThrowArcColor.CopyWithNewOpacity(ThrowArcColor.A * Fade));
			Line.LineThickness = ThrowArcThickness * Scale;
			Canvas->DrawItem(Line);
		}
		Previous = Screen;
		bHasPrevious = bVisible;
	}

	// Where it goes off: a ring the size of the blast lying on the ground there, and a mark at its middle.
	const FVector Normal = RestNormal.GetSafeNormal();
	const FVector AxisA = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector AxisB = FVector::CrossProduct(Normal, AxisA);
	const float Radius = Throw->GetBlastRadius();
	bHasPrevious = false;
	for (int32 Segment = 0; Segment <= ThrowRingSegments; ++Segment)
	{
		const float Angle = UE_TWO_PI * Segment / ThrowRingSegments;
		const FVector Point = Rest + Normal * 5.f + (AxisA * FMath::Cos(Angle) + AxisB * FMath::Sin(Angle)) * Radius;
		FVector2D Screen;
		const bool bVisible = OnScreen(Point, Screen);
		if (bVisible && bHasPrevious)
		{
			FCanvasLineItem Line(Previous, Screen);
			Line.SetColor(ThrowRingColor);
			Line.LineThickness = 2.f * Scale;
			Canvas->DrawItem(Line);
		}
		Previous = Screen;
		bHasPrevious = bVisible;
	}
	FVector2D Centre;
	if (OnScreen(Rest, Centre))
	{
		const float Size = ThrowArcThickness * 3.f * Scale;
		FCanvasTileItem Tile(Centre - FVector2D(Size * 0.5f), GWhiteTexture, FVector2D(Size), ThrowArcColor);
		Tile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tile);
	}
}

/** A teammate's tag over their head, worked out for all of them before any is drawn. */
struct AIronveilHUD::FTeammateTag
{
	float Distance = 0.f;
	FVector2D Tip = FVector2D::ZeroVector;
	FVector2D PlateMiddle = FVector2D::ZeroVector;
	FVector2D WordsMiddle = FVector2D::ZeroVector;
	/** The plate with its edge and, on the ground, the heart beside it. */
	FBox2D PlateBox = FBox2D(ForceInit);
	FText Words;
	int32 Number = 0;
	bool bDown = false;
	bool bBeingHelped = false;
	bool bWordsFit = true;
};

void AIronveilHUD::DrawWorldTags()
{
	// Behind the bag, the full map, the scoreboard or the menu they would only be faint marks round its edges.
	const bool bOverlay = OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
	if (!Canvas || bOverlay || IsBagOpen() || IsFullMapOpen() || IsScoreboardShown() || DeparturePhase == EIronveilDeparturePhase::Boarding)
	{
		return;
	}
	const float Scale = GetLayoutScale(*Canvas);
	TArray<FTeammateTag> MateTags;
	GatherTeammateTags(MateTags);
	MateTags.Sort([](const FTeammateTag& A, const FTeammateTag& B) { return A.Distance < B.Distance; });

	// Where no words go: under the top shade, which dulls them, and on the left fire button.
	TArray<FBox2D> NoWords;
	NoWords.Add(FBox2D(FVector2D::ZeroVector, FVector2D(Canvas->ClipX, UIronveilHUDWidget::TopShadeHeight * Scale)));
	if (const TOptional<FBox2D> LeftFire = TouchWidget ? TouchWidget->GetLeftFireBox() : TOptional<FBox2D>())
	{
		const FVector2D Screen(Canvas->ClipX, Canvas->ClipY);
		NoWords.Add(FBox2D(LeftFire->Min * Screen, LeftFire->Max * Screen));
	}

	// Teammates in line with each other: the nearest keeps their words, and one behind them only the numbered plate. Beside
	// another's plate not even the nearest has words, for that number would read as part of the name.
	TArray<FBox2D> TagBoxes;
	for (FTeammateTag& Tag : MateTags)
	{
		const FVector2D Words = MeasureCanvasWords(Tag.Words, IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Label), TagWordSize * Scale);
		const FBox2D WordsBox(Tag.WordsMiddle - Words * 0.5, Tag.WordsMiddle + Words * 0.5);
		const FBox2D Clear = WordsBox.ExpandBy(TagWordsClear * Scale);
		const FBox2D ClearOfPlates = WordsBox.ExpandBy(TagPlateClear * Scale);
		Tag.bWordsFit = !IsTaken(NoWords, Clear) && !IsTaken(TagBoxes, Clear)
			&& !MateTags.ContainsByPredicate([&Tag, &ClearOfPlates](const FTeammateTag& Other) { return &Other != &Tag && Other.PlateBox.Intersect(ClearOfPlates); });
		TagBoxes.Add(Tag.PlateBox);
		if (Tag.bWordsFit)
		{
			TagBoxes.Add(WordsBox);
		}
	}
	// The marker under the teammates, the far ones under the near. The opening keeps the picture free of it.
	if (DeparturePhase == EIronveilDeparturePhase::None)
	{
		DrawMapMarker(TagBoxes, NoWords);
	}
	for (int32 Index = MateTags.Num() - 1; Index >= 0; --Index)
	{
		DrawTeammateTag(MateTags[Index]);
	}
}

void AIronveilHUD::GatherTeammateTags(TArray<FTeammateTag>& OutTags) const
{
	const AIronveilGameState* GameState = GetWorld()->GetGameState<AIronveilGameState>();
	APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilPlayerState* ViewerState = Viewer ? Viewer->GetPlayerState<AIronveilPlayerState>() : nullptr;
	if (!GameState || !ViewerState || GameState->GetTeamMode() == EIronveilTeamMode::FreeForAll || ViewerState->GetTeamId() == INDEX_NONE)
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	Viewer->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector ViewDirection = ViewRotation.Vector();
	const AActor* Watched = Viewer->GetViewTarget();
	const FVector From = Watched ? Watched->GetActorLocation() : ViewLocation;
	const float Scale = GetLayoutScale(*Canvas);

	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		const AIronveilCharacter* Mate = *It;
		const AIronveilPlayerState* MateState = Mate->GetPlayerState<AIronveilPlayerState>();
		if (Mate == Watched || !Mate->IsAlive() || !MateState || MateState->GetTeamId() != ViewerState->GetTeamId())
		{
			continue;
		}
		const FVector Above = Mate->GetActorLocation() + FVector(0.f, 0.f, Mate->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + TagAboveHead
			+ (Mate->GetDropStage() == EIronveilDropStage::Canopy ? TagAboveCanopy : 0.f));
		if (FVector::DotProduct(Above - ViewLocation, ViewDirection) <= 0.f)
		{
			continue;
		}
		const FVector Projected = Canvas->Project(Above);
		FTeammateTag& Tag = OutTags.AddDefaulted_GetRef();
		Tag.Distance = static_cast<float>(FVector::Dist(ViewLocation, Above));
		Tag.Tip = FVector2D(Projected.X, Projected.Y);
		Tag.Number = GetTeamNumber(*GameState, *MateState);
		Tag.bDown = Mate->IsKnockedDown();
		Tag.bBeingHelped = Tag.bDown && Mate->FindReviver() != nullptr;
		Tag.PlateMiddle = Tag.Tip - FVector2D(0.f, TagPointerHeight + TagPlateSize * 0.5f) * Scale;
		const FVector2D PlateHalf((TagPlateSize * 0.5f + TagPlateEdge) * Scale);
		const FVector2D Heart(Tag.bDown ? (TagHeartSize * PixelsPerPoint + TagHeartGap) * Scale : 0.f, 0.f);
		Tag.PlateBox = FBox2D(Tag.PlateMiddle - PlateHalf, Tag.PlateMiddle + PlateHalf + Heart);

		// The name while they are near enough for it to matter who it is; the distance always.
		const FText Metres = FText::Format(LOCTEXT("TagMetres", "{0} m"), GetMetresBetween(From, Mate->GetActorLocation()));
		Tag.Words = Tag.Distance < TeammateNameRange
			? FText::Format(LOCTEXT("TagNameMetres", "{0}  {1}"), FText::FromString(MateState->GetPlayerName()), Metres)
			: Metres;
		const float WordsRise = TagPointerHeight + TagPlateSize + TagPlateEdge + TagWordSize * PixelsPerPoint * LineHeightPerSize * 0.5f;
		Tag.WordsMiddle = Tag.Tip - FVector2D(0.f, WordsRise * Scale);
	}
}

void AIronveilHUD::DrawTeammateTag(const FTeammateTag& Tag)
{
	const UTexture2D* const PlateTexture = UIronveilUIResources::GetTexture(EIronveilUITexture::SoftShade);
	if (!PlateTexture)
	{
		return;
	}
	const float Scale = GetLayoutScale(*Canvas);
	const FLinearColor Color = IronveilUIStyle::GetTeammateColor(Tag.Number);

	// A small pointer with its tip over the head, and the plate standing on it.
	FCanvasTriangleItem Pointer(Tag.Tip - FVector2D(TagPointerHalfWidth, TagPointerHeight) * Scale, Tag.Tip + FVector2D(TagPointerHalfWidth, -TagPointerHeight) * Scale,
		Tag.Tip, GWhiteTexture);
	Pointer.SetColor(Color);
	Pointer.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Pointer);
	const auto DrawPlate = [&](float Size, const FLinearColor& Tint)
	{
		FCanvasTileItem Plate(Tag.PlateMiddle - FVector2D(Size * 0.5f * Scale), PlateTexture->GetResource(), FVector2D(Size * Scale), Tint);
		Plate.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Plate);
	};
	DrawPlate(TagPlateSize + 2.f * TagPlateEdge, IronveilUIStyle::HudEdgeColor);
	DrawPlate(TagPlateSize, Color);
	FSlateFontInfo Figures = UIronveilUIResources::GetFont(EIronveilFont::FiguresBold, IronveilUIStyle::MinTextSize * Scale);
	FCanvasTextItem Figure(Tag.PlateMiddle, FText::AsNumber(Tag.Number), Figures, IronveilUIStyle::BackdropColor);
	Figure.Font = GetCanvasFont();
	Figure.bCentreX = true;
	Figure.bCentreY = true;
	Canvas->DrawItem(Figure);
	if (Tag.bDown)
	{
		// Someone on the ground also carries what they need, in amber: red is the enemy's.
		DrawCanvasWords(*Canvas, GetCanvasFont(), UIronveilUIResources::GetIconText(IronveilIcons::Revive), UIronveilUIResources::GetFont(EIronveilFont::Icon, TagHeartSize), TagHeartSize,
			Tag.PlateMiddle + FVector2D((TagPlateSize + TagHeartSize * PixelsPerPoint) * 0.5f + TagHeartGap, 0.f) * Scale, Tag.bBeingHelped ? IronveilUIStyle::AccentColor : IronveilUIStyle::CriticalColor);
	}
	if (Tag.bWordsFit)
	{
		DrawCanvasWords(*Canvas, GetCanvasFont(), Tag.Words, IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Label), TagWordSize, Tag.WordsMiddle, IronveilUIStyle::TextColor);
	}
}

UFont* AIronveilHUD::GetCanvasFont()
{
	if (!CanvasFont)
	{
		CanvasFont = NewObject<UFont>(this);
		CanvasFont->FontCacheType = EFontCacheType::Runtime;
	}
	return CanvasFont;
}

void AIronveilHUD::DrawMapMarker(const TArray<FBox2D>& TagBoxes, const TArray<FBox2D>& NoWords)
{
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Character = Viewer ? Cast<AIronveilCharacter>(Viewer->GetPawn()) : nullptr;
	if (!MapMarker.IsSet() || !Character || !Character->IsAlive())
	{
		return;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	Viewer->GetPlayerViewPoint(ViewLocation, ViewRotation);
	if (FVector::DotProduct(MapMarkerGround - ViewLocation, ViewRotation.Vector()) <= 10.f)
	{
		return;
	}
	// Measured over the ground, as under the compass and on the full map.
	const float Metres = static_cast<float>(FVector2D::Distance(MapMarker.GetValue(), FVector2D(Character->GetActorLocation())) / 100.0);
	const float Opacity = FMath::GetMappedRangeValueClamped(FVector2f(WorldPinGoneMetres, WorldPinFullMetres), FVector2f(0.f, 1.f), Metres)
		* (Character->IsAiming() ? WorldPinAimOpacity : 1.f);
	if (Opacity <= 0.01f)
	{
		return;
	}
	const float Scale = GetLayoutScale(*Canvas);
	const FVector Projected = Canvas->Project(MapMarkerGround);
	const float PinHeight = WorldPinSize * PixelsPerPoint;
	FVector2D PinMiddle(Projected.X, Projected.Y - PinHeight * WorldPinFoot * Scale);
	// Behind a teammate's tag nobody would see it: there it stands on top of the tag. Every step takes it over one more box.
	const FVector2D PinHalf = FVector2D(PinHeight * WorldPinHalfWidth, PinHeight * 0.5f) * Scale;
	for (int32 Step = 0; Step < TagBoxes.Num(); ++Step)
	{
		const FBox2D PinBox(PinMiddle - PinHalf, PinMiddle + PinHalf);
		const FBox2D* const InTheWay = TagBoxes.FindByPredicate([&PinBox](const FBox2D& Tag) { return Tag.Intersect(PinBox); });
		if (!InTheWay)
		{
			break;
		}
		PinMiddle.Y = InTheWay->Min.Y - PinHalf.Y - WorldPinTagGap * Scale;
	}
	DrawCanvasWords(*Canvas, GetCanvasFont(), UIronveilUIResources::GetIconText(IronveilIcons::Pin), UIronveilUIResources::GetFont(EIronveilFont::Icon, WorldPinSize), WorldPinSize,
		PinMiddle, IronveilUIStyle::CriticalColor, Opacity);
	const FVector2D WordsMiddle = PinMiddle - FVector2D(0.f, (PinHeight + TagWordSize * PixelsPerPoint * LineHeightPerSize) * 0.5f * Scale);
	const FText Words = FText::Format(LOCTEXT("TagMetres", "{0} m"), FMath::RoundToInt32(Metres));
	const FSlateFontInfo WordsFont = IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Label);
	const FVector2D Room = MeasureCanvasWords(Words, WordsFont, TagWordSize * Scale);
	// Where there is no room the pin goes without: its distance also stands under the compass.
	const FBox2D WordsBox = FBox2D(WordsMiddle - Room * 0.5, WordsMiddle + Room * 0.5).ExpandBy(TagWordsClear * Scale);
	if (!IsTaken(TagBoxes, WordsBox) && !IsTaken(NoWords, WordsBox))
	{
		// The pin alone is amber: amber words sink into autumn leaves.
		DrawCanvasWords(*Canvas, GetCanvasFont(), Words, WordsFont, TagWordSize, WordsMiddle, IronveilUIStyle::TextColor, Opacity);
	}
}

void AIronveilHUD::GatherMates(TArray<FIronveilMateView>& OutMates) const
{
	const AIronveilGameState* GameState = GetWorld()->GetGameState<AIronveilGameState>();
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilPlayerState* ViewerState = Viewer ? Viewer->GetPlayerState<AIronveilPlayerState>() : nullptr;
	if (!GameState || !ViewerState || GameState->GetTeamMode() == EIronveilTeamMode::FreeForAll || ViewerState->GetTeamId() == INDEX_NONE)
	{
		return;
	}
	const AActor* const Watched = Viewer->GetViewTarget();
	for (const APlayerState* Member : GameState->PlayerArray)
	{
		const AIronveilPlayerState* Mate = Cast<AIronveilPlayerState>(Member);
		if (!Mate || Mate == ViewerState || Mate->GetTeamId() != ViewerState->GetTeamId() || Mate->GetStatus() == EParticipantStatus::Waiting)
		{
			continue;
		}
		FIronveilMateView& View = OutMates.AddDefaulted_GetRef();
		View.Name = Mate->GetPlayerName();
		View.Number = GetTeamNumber(*GameState, *Mate);
		// A body too far off is not sent to this machine: the public record still knows who is out.
		const AIronveilCharacter* Body = Cast<AIronveilCharacter>(Mate->GetPawn());
		const UHealthComponent* Health = Body ? Body->GetHealth() : nullptr;
		if (Body && Watched && Body != Watched)
		{
			View.Metres = GetMetresBetween(Watched->GetActorLocation(), Body->GetActorLocation());
		}
		if (Mate->GetStatus() == EParticipantStatus::Eliminated)
		{
			View.State = EIronveilMateState::Out;
		}
		else if (Health && Health->IsKnockedDown())
		{
			const AIronveilCharacter* Reviver = Body->FindReviver();
			View.State = Reviver ? EIronveilMateState::BeingRevived : EIronveilMateState::Down;
			View.Share = Reviver ? Reviver->GetReviveProgress() : Health->GetKnockHealthNormalized();
		}
		else if (Health)
		{
			View.Share = Health->GetHealthNormalized();
		}
	}
	const auto Rank = [](const FIronveilMateView& View)
	{
		return View.State == EIronveilMateState::Down ? 0 : View.State == EIronveilMateState::BeingRevived ? 1 : View.State == EIronveilMateState::Up ? 2 : 3;
	};
	// By number within a rank, so the lines never change places while nothing happens.
	OutMates.Sort([&Rank](const FIronveilMateView& A, const FIronveilMateView& B)
	{
		return Rank(A) != Rank(B) ? Rank(A) < Rank(B) : A.Number < B.Number;
	});
}

void AIronveilHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	RestateLayers();
	BindToGameState();
	UpdateDeparturePhase();
	// A choice lasts for one use: the next press on the heal button picks the best item again.
	const AIronveilCharacter* Healer = Cast<AIronveilCharacter>(GetOwningPawn());
	if (!Healer || !Healer->IsHealingOrStarting())
	{
		ChosenHeal = nullptr;
	}
	FIronveilHUDViewData Data = GatherViewData();
	Data.bScoreboardShown = IsScoreboardShown();
	Data.bLootOpen = IsLootOpen();
	Data.bViewCovered = IsBagOpen() || IsFullMapOpen();
	GatherMates(Data.Mates);
	// A magazine that has just lost rounds is a shot (or a switch to a smaller one, which may quieten the list too).
	ShotQuietLeft = Data.bHasWeapon && Data.MagazineAmmo < LastMagazineAmmo ? ShotQuietSeconds : FMath::Max(ShotQuietLeft - DeltaSeconds, 0.f);
	LastMagazineAmmo = Data.MagazineAmmo;
	// Put away for the whole opening, in the heaviest scene there is for a phone.
	if (HUDWidget && DeparturePhase == EIronveilDeparturePhase::None)
	{
		HUDWidget->Refresh(Data, DeltaSeconds);
	}
	// Before the touch layer: what a long board hangs down over steps aside in the same frame.
	UpdateScoreboard(DeltaSeconds);
	if (TouchWidget)
	{
		Data.bScoreboardLow = HUDWidget && HUDWidget->DoesScoreboardReach(IronveilTouchControls::GetBottomLineHeight());
		TouchWidget->Refresh(Data);
	}
	UpdateOverlay();
	UpdateDeparture(DeltaSeconds);
	UpdatePerformanceReadout();

	// The opening has no minimap: there the view is gathered for the whole map alone.
	const bool bMinimap = DeparturePhase == EIronveilDeparturePhase::None;
	if (MapWidget && (bMinimap || IsFullMapOpen()))
	{
		const FMapView View = GatherMapView();
		if (bMinimap)
		{
			MapWidget->Refresh(View);
		}
		if (IsFullMapOpen())
		{
			// Like the bag, the map gives way to menus and results.
			if (OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden)
			{
				CloseFullMap();
			}
			else
			{
				FullMapWidget->Refresh(View);
				FullMapWidget->ShowDrop(Data, TouchWidget != nullptr);
			}
		}
	}

	UpdateLootBox(Data);
	if (LootLayer)
	{
		FLootHUDView LootView = Data.bScoreboardShown ? FLootHUDView() : GatherLootView();
		LootView.bTouch = TouchWidget != nullptr;
		LootView.bQuiet = ShotQuietLeft > 0.f;
		LootView.bAiming = Data.bAiming;
		LootView.bCovered = Data.bViewCovered;
		LootView.LockMarker = TouchWidget ? TouchWidget->GetLockMarkerBox() : TOptional<FBox2D>();
		LootLayer->Refresh(LootView, DeltaSeconds);
		UpdatePickupToasts();
		if (HUDWidget)
		{
			// On a phone the list stands beside the kill callout, which is when it fills with the victim's loot.
			HUDWidget->KeepCalloutLeftOf(LootLayer->GetTouchListLeftEdge());
		}
	}

	if (IsBagOpen())
	{
		// The bag shuts as the player goes down, who can use nothing out of it, or when a menu or results take over.
		const bool bOverlay = OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
		if (!Data.bAlive || Data.bKnockedDown || bOverlay)
		{
			CloseBag();
		}
		else
		{
			BagWidget->Refresh(GatherBagView());
		}
	}
}

EIronveilDeparturePhase AIronveilHUD::FindDeparturePhase() const
{
	const AIronveilGameState* GameState = BoundGameState.Get();
	if (!GameState || !GameState->GetDeparture().bPlanned)
	{
		return EIronveilDeparturePhase::None;
	}
	if (GameState->IsBeforeFlight())
	{
		const bool bCalled = GameState->GetDeparture().IsSet() && GameState->GetDepartureSeconds() >= IronveilDropClock::BoardingFrom;
		return bCalled ? EIronveilDeparturePhase::Boarding : EIronveilDeparturePhase::Waiting;
	}
	// On a client the word that a body is over the land can come a moment after the clock.
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Watched = Viewer ? Cast<AIronveilCharacter>(Viewer->GetViewTarget()) : nullptr;
	const bool bNotYet = Watched && Watched->GetDropStage() == EIronveilDropStage::Boarding
		&& GameState->GetDepartureSeconds() < IronveilDropClock::Ends + DepartureSettleSeconds;
	return bNotYet ? EIronveilDeparturePhase::Boarding : EIronveilDeparturePhase::None;
}

void AIronveilHUD::UpdateDeparturePhase()
{
	const EIronveilDeparturePhase Phase = FindDeparturePhase();
	if (Phase == DeparturePhase)
	{
		return;
	}
	DeparturePhase = Phase;
	if (Phase == EIronveilDeparturePhase::Boarding)
	{
		// From the call on the match moves the player: whatever a finger or a key still holds is let go.
		CloseFullMap();
		if (TouchWidget)
		{
			TouchWidget->ReleaseAll();
		}
		if (AIronveilPlayerController* IronveilController = GetIronveilController())
		{
			IronveilController->ReleaseCharacterInputs();
		}
	}
}

void AIronveilHUD::UpdateDeparture(float DeltaSeconds)
{
	const AIronveilGameState* GameState = BoundGameState.Get();
	const APlayerController* Viewer = GetOwningPlayerController();
	if (!OverlayWidget || !Viewer)
	{
		return;
	}
	BringUpMatchScreen();

	FDepartureScreenView View;
	View.Phase = DeparturePhase;
	View.bBeforeMatch = OverlayWidget->GetMode() == EMatchOverlayMode::PreMatch;
	View.bNobodyThere = !Cast<AIronveilCharacter>(Viewer->GetViewTarget());
	// Whoever only watches has no seat: somebody else's number would read as their own.
	const AIronveilCharacter* Body = Cast<AIronveilCharacter>(Viewer->GetPawn());
	View.SeatNumber = Body ? GetSeatNumber(Body->GetBoarder()) : 0;
	View.bCovered = IsFullMapOpen() || (!View.bBeforeMatch && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden);
	// Only a mode that flies has an opening, and its dark to lift even without the bunker (?Bunker=0).
	const bool bFlies = GameState && GameState->GetDefaultGameMode<AIronveilBattleRoyaleGameMode>();
	const bool bOpening = (bFlies && View.bBeforeMatch) || DeparturePhase != EIronveilDeparturePhase::None;
	if (!DepartureWidget && bOpening)
	{
		MakeDepartureWidget();
	}
	if (!DepartureWidget)
	{
		return;
	}
	if (GameState && GameState->GetDeparture().IsSet())
	{
		View.Seconds = GameState->GetDepartureSeconds();
		const int32 Second = FMath::FloorToInt32(View.Seconds.GetValue());
		if (Second != DepartureCountedAt)
		{
			DepartureCountedAt = Second;
			DepartureWidget->SetPlace(GetBunkerName(*GameState));
			const int32 Here = GameState->CountParticipants();
			DepartureWidget->SetPlayers(Here, FMath::Max(GameState->CountHumanPlayers() + GameState->GetPlannedBotCount(), Here));
		}
	}
	DepartureWidget->Refresh(View, DeltaSeconds);

	if (!bOpening && DepartureWidget->IsOver())
	{
		DepartureWidget->RemoveFromParent();
		DepartureWidget = nullptr;
		// One taken away has the list built anew as well.
		ScreenAddedAt = GFrameCounter;
	}
}

void AIronveilHUD::MakeDepartureWidget()
{
	DepartureWidget = CreateWidget<UDepartureWidget>(GetOwningPlayerController(), UDepartureWidget::StaticClass());
	if (!DepartureWidget)
	{
		return;
	}
	DepartureWidget->OnMapRequested = [this]() { ToggleFullMap(); };
	DepartureWidget->OnMenuRequested = [this]() { ToggleMatchMenu(); };
	if (TouchWidget)
	{
		DepartureWidget->AddButtons(/*bWithMap*/ MapWidget != nullptr);
	}
	// Over the match and its touch controls, under every screen that covers them.
	AddScreen(*DepartureWidget, 7);
}

double AIronveilHUD::GetMatchScreenShare() const
{
	const AIronveilGameState* GameState = BoundGameState.Get();
	const bool bFromBunker = DeparturePhase == EIronveilDeparturePhase::None && GameState && GameState->GetDeparture().IsSet();
	return bFromBunker ? FMath::SmoothStep(MatchScreenFrom, MatchScreenThere, GameState->GetDepartureSeconds()) : 1.0;
}

void AIronveilHUD::BringUpMatchScreen()
{
	const float Share = static_cast<float>(GetMatchScreenShare());
	UWidget* const Parts[] = { HUDWidget, MapWidget, TouchWidget };
	for (UWidget* Part : Parts)
	{
		if (Part)
		{
			Part->SetRenderOpacity(Share);
		}
	}
}

bool AIronveilHUD::IsBagOpen() const
{
	return BagWidget && BagWidget->IsVisible();
}

void AIronveilHUD::ToggleBag()
{
	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}
	if (IsBagOpen())
	{
		CloseBag();
		return;
	}
	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(PlayerController->GetPawn());
	const bool bOverlay = OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
	if (!Character || !Character->IsAlive() || Character->IsKnockedDown() || bOverlay || DeparturePhase != EIronveilDeparturePhase::None)
	{
		return;
	}
	if (!BagWidget)
	{
		BagWidget = CreateWidget<UBagScreenWidget>(PlayerController, UBagScreenWidget::StaticClass());
		BagWidget->OnClosed.AddUObject(this, &ThisClass::CloseBag);
		BagWidget->OnDrop.AddUObject(this, &ThisClass::HandleBagDrop);
		BagWidget->OnUse.AddUObject(this, &ThisClass::HandleBagUse);
		// Over the HUD and the touch controls, under the match menu.
		AddScreen(*BagWidget, 8);
	}
	BagWidget->Refresh(GatherBagView());
	BagWidget->SetVisibility(ESlateVisibility::Visible);
	UpdateOverlay();
}

bool AIronveilHUD::IsFullMapOpen() const
{
	return FullMapWidget && FullMapWidget->IsVisible();
}

void AIronveilHUD::ToggleFullMap()
{
	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController || !PlayerController->IsLocalController() || !MapInfo.IsValid() || !MapWidget)
	{
		return;
	}
	if (IsFullMapOpen())
	{
		CloseFullMap();
		return;
	}
	const bool bOverlay = OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
	if (bOverlay || DeparturePhase == EIronveilDeparturePhase::Boarding)
	{
		return;
	}
	CloseBag();
	if (!FullMapWidget)
	{
		FullMapWidget = CreateWidget<UFullMapWidget>(PlayerController, UFullMapWidget::StaticClass());
		FullMapWidget->OnClosed = [this]() { CloseFullMap(); };
		FullMapWidget->OnDropPressed = [this]()
		{
			CloseFullMap();
			if (AIronveilPlayerController* Controller = GetIronveilController())
			{
				// The map has gone from under the finger, so its lift is not heard: let go once the press has been used.
				Controller->HandleTouchAction(EIronveilTouchAction::Jump, true);
				FTimerHandle LetGo;
				GetWorldTimerManager().SetTimer(LetGo, FTimerDelegate::CreateWeakLambda(Controller, [Controller]() { Controller->HandleTouchAction(EIronveilTouchAction::Jump, false); }), MapPressSeconds, /*bLoop*/ false);
			}
		};
		FullMapWidget->OnMarkerChanged = [this](const TOptional<FVector2D>& Marker)
		{
			SetMapMarker(Marker);
			FullMapWidget->Refresh(GatherMapView());
		};
		// With the bag: over the HUD and the touch controls, under the match menu.
		AddScreen(*FullMapWidget, 8);
		FullMapWidget->SetMap(MapInfo.Get());
		for (TActorIterator<AIronveilAircraftBunker> It(GetWorld()); It; ++It)
		{
			FullMapWidget->AddLandmark(IronveilIcons::Aircraft, FVector2D(It->GetSite().ToWorld(BunkerHill)));
		}
	}
	FullMapWidget->Refresh(GatherMapView());
	FullMapWidget->SetVisibility(ESlateVisibility::Visible);
	UpdateOverlay();
}

void AIronveilHUD::CloseFullMap()
{
	if (IsFullMapOpen())
	{
		FullMapWidget->SetVisibility(ESlateVisibility::Collapsed);
		UpdateOverlay();
	}
}

void AIronveilHUD::SetMapMarker(const TOptional<FVector2D>& Marker)
{
	MapMarker = Marker;
	if (!Marker.IsSet())
	{
		return;
	}
	const APawn* Pawn = GetOwningPawn();
	const double Around = Pawn ? Pawn->GetActorLocation().Z : 0.0;
	MapMarkerGround = FVector(Marker.GetValue(), Around);
	FHitResult Hit;
	const FVector Reach(0.0, 0.0, MarkerGroundReach);
	if (GetWorld()->LineTraceSingleByChannel(Hit, MapMarkerGround + Reach, MapMarkerGround - Reach, ECC_Visibility,
		FCollisionQueryParams(SCENE_QUERY_STAT(IronveilMapMarkerGround), /*bTraceComplex*/ false, Pawn)))
	{
		MapMarkerGround = Hit.ImpactPoint;
	}
}

FMapView AIronveilHUD::GatherMapView() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(IronveilHUD_GatherMapView);
	FMapView View;
	APlayerController* Viewer = GetOwningPlayerController();
	if (!Viewer)
	{
		return View;
	}
	// The player's own character, or whoever they are spectating.
	const APawn* Watched = Cast<APawn>(Viewer->GetViewTarget());
	if (Watched)
	{
		View.bHasPlayer = true;
		View.PlayerLocation = Watched->GetActorLocation();
		View.PlayerYaw = Watched->GetActorRotation().Yaw;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	Viewer->GetPlayerViewPoint(ViewLocation, ViewRotation);
	View.ViewYaw = ViewRotation.Yaw;
	View.Marker = MapMarker;
	const AIronveilGameState* GameState = GetWorld()->GetGameState<AIronveilGameState>();
	const AIronveilCharacter* WatchedCharacter = Cast<AIronveilCharacter>(Watched);
	const EIronveilDropStage DropStage = WatchedCharacter && WatchedCharacter->IsAlive() ? WatchedCharacter->GetDropStage() : EIronveilDropStage::None;
	const bool bWaiting = DeparturePhase == EIronveilDeparturePhase::Waiting;
	View.bBeforeFlight = bWaiting;
	if (GameState && GameState->GetFlight().IsSet() && (bWaiting || IsOverTheLand(DropStage)))
	{
		const FIronveilFlight Flight = GameState->GetFlight();
		const double Now = GameState->GetServerWorldTimeSeconds();
		FMapFlight& Line = View.Flight.Emplace();
		Line.Start = FVector2D(Flight.Start);
		Line.DoorOpens = FVector2D(Flight.GetLocation(Flight.StartTime + Flight.DoorOpens));
		Line.DoorCloses = FVector2D(Flight.GetLocation(Flight.StartTime + Flight.DoorCloses));
		Line.Plane = FVector2D(Flight.GetLocation(Now));
		Line.Heading = Flight.Heading;
		Line.bAhead = bWaiting;
		Line.bAboard = DropStage == EIronveilDropStage::Aboard;
		Line.bPlaneThere = !bWaiting && (Line.bAboard || !Flight.IsOver(Now));
		Line.Opacity = Line.bAboard ? 1.f : FMath::Clamp(1.f - static_cast<float>(Now - Flight.StartTime - Flight.DoorCloses) / FlightLineFadeSeconds, 0.f, 1.f);
	}
	if (WatchedCharacter && WatchedCharacter->GetLandingSpot().IsShown())
	{
		View.Landing = FVector2D(WatchedCharacter->GetLandingSpot().Place);
		View.bLandingAtBorder = WatchedCharacter->GetLandingSpot().bAtBorder;
	}
	const AIronveilCharacter* Own = Cast<AIronveilCharacter>(Viewer->GetPawn());
	View.bUnderCompassTaken = !Own || !Own->IsAlive() || (HUDWidget && HUDWidget->IsCalloutShowing());
	if (const AIronveilMapInfo* Info = MapInfo.Get())
	{
		View.MapName = Info->MapName;
		// Coming down, every place on the way would call its name.
		if (const FIronveilMapPlace* Place = DropStage == EIronveilDropStage::None ? Info->FindPlaceAt(View.PlayerLocation) : nullptr)
		{
			View.PlaceName = Place->Name;
		}
		if (bWaiting)
		{
			View.PlaceName = GetBunkerName(*GameState);
		}
	}

	// Teammates (teams and co-op), as on the in-world markers.
	const AIronveilPlayerState* ViewerState = Viewer->GetPlayerState<AIronveilPlayerState>();
	if (GameState && ViewerState && GameState->GetTeamMode() != EIronveilTeamMode::FreeForAll && ViewerState->GetTeamId() != INDEX_NONE)
	{
		for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
		{
			const AIronveilCharacter* Mate = *It;
			const AIronveilPlayerState* MateState = Mate->GetPlayerState<AIronveilPlayerState>();
			if (Mate != Watched && Mate->IsAlive() && MateState && MateState->GetTeamId() == ViewerState->GetTeamId())
			{
				View.Teammates.Add({ Mate->GetActorLocation(), FText::FromString(MateState->GetPlayerName()), GetTeamNumber(*GameState, *MateState) });
			}
		}
	}
	return View;
}

AIronveilHUD::FInteraction AIronveilHUD::FindInteraction(const AIronveilCharacter& Character) const
{
	FInteraction Found;
	if (!Character.IsAlive() || Character.IsKnockedDown() || Character.IsBlownOver() || Character.GetDropStage() != EIronveilDropStage::None)
	{
		return Found;
	}
	if (Character.IsReviving())
	{
		Found.Kind = EIronveilInteraction::StopRevive;
		Found.Caption = LOCTEXT("StopReviving", "Stop reviving");
		Found.Word = LOCTEXT("StopWord", "Stop");
		return Found;
	}
	if (const AIronveilCharacter* Mate = Character.FindRevivable())
	{
		const APlayerState* MateState = Mate->GetPlayerState();
		Found.Kind = EIronveilInteraction::Revive;
		Found.Caption = FText::Format(LOCTEXT("ReviveCaption", "Revive {0}"), MateState ? FText::FromString(MateState->GetPlayerName()) : LOCTEXT("Teammate", "teammate"));
		Found.Word = LOCTEXT("ReviveWord", "Revive");
		return Found;
	}
	Found.Pickup = FindNearestWanted(Character);
	Found.Box = AIronveilLootBox::FindNearest(GetWorld(), Character.GetActorLocation(), Character.GetInteractRange() * 1.4f);
	if (Found.Pickup && Found.Box)
	{
		// What a player stands at is what they mean: a rifle two steps off does not keep the crate at their feet shut, nor the other way round.
		const FVector Body = Character.GetActorLocation();
		if (FVector::DistSquared(Found.Box->GetActorLocation(), Body) < FVector::DistSquared(Found.Pickup->GetActorLocation(), Body))
		{
			Found.Pickup = nullptr;
		}
		else
		{
			Found.Box = nullptr;
		}
	}
	if (Found.Pickup)
	{
		const bool bSwap = Found.Pickup->NeedsSwapFor(&Character);
		Found.Kind = bSwap ? EIronveilInteraction::SwapPickup : EIronveilInteraction::TakePickup;
		Found.Caption = FText::Format(bSwap ? LOCTEXT("SwapCaption", "Swap for {0}") : LOCTEXT("TakeCaption", "Take {0}"), GetDefault<UItemDefinition>(Found.Pickup->GetContents().Item)->DisplayName);
		Found.Word = bSwap ? LOCTEXT("SwapWord", "Swap") : LOCTEXT("TakeWord", "Take");
		return Found;
	}
	if (Found.Box)
	{
		Found.Kind = EIronveilInteraction::OpenLootBox;
		Found.Caption = LOCTEXT("OpenSupplies", "Open supplies");
		Found.Word = LOCTEXT("OpenWord", "Open");
	}
	return Found;
}

FLootHUDView AIronveilHUD::GatherLootView() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(IronveilHUD_GatherLootView);
	FLootHUDView View;
	APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	const bool bOverlay = OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
	// With both hands on a teammate, or thrown over by a blast, nothing is taken, so nothing is offered.
	const bool bHandsFree = Character && Character->IsAlive() && !Character->IsKnockedDown() && !Character->IsReviving() && !Character->IsBlownOver();
	if (!bHandsFree || IsBagOpen() || IsFullMapOpen() || IsLootOpen() || bOverlay
		|| DeparturePhase != EIronveilDeparturePhase::None)
	{
		return View;
	}
	// The list holds what is within reach; nothing further off is named (items on the ground are seen as themselves).
	const float ListRange = Character->GetPickupReach();
	const FVector Feet = Character->GetActorLocation();

	struct FCandidate
	{
		AIronveilItemPickup* Pickup;
		float Distance;
		bool bUseless;
		bool bHeals;
	};
	const UHealthComponent* Health = Character->GetHealth();
	View.bHurt = Health && Health->GetHealth() < 0.5f * Health->GetMaxHealth();
	TArray<FCandidate> Candidates;
	for (TActorIterator<AIronveilItemPickup> It(GetWorld()); It; ++It)
	{
		const float Distance = FVector::Dist(It->GetActorLocation(), Feet);
		if (It->IsAvailable() && It->GetContents().Item && Distance <= ListRange)
		{
			const UItemDefinition* Item = GetDefault<UItemDefinition>(It->GetContents().Item);
			Candidates.Add({ *It, Distance, !IronveilItemPresentation::IsUseful(It->GetContents(), *Character),
				IronveilItemPresentation::GetCategory(*Item) == IronveilItemPresentation::ECategory::Healing });
		}
	}
	// What the player has no use for comes last, whatever its distance, and what heals first while they are badly hurt. Then
	// nearest first, with what Interact takes at the head whatever the tie; its row carries the "E  Take" prompt.
	const AIronveilItemPickup* InteractTarget = FindInteraction(*Character).Pickup;
	Candidates.Sort([InteractTarget, bHurt = View.bHurt](const FCandidate& A, const FCandidate& B)
	{
		if (A.bUseless != B.bUseless)
		{
			return B.bUseless;
		}
		if (bHurt && A.bHeals != B.bHeals)
		{
			return A.bHeals;
		}
		if ((A.Pickup == InteractTarget) != (B.Pickup == InteractTarget))
		{
			return A.Pickup == InteractTarget;
		}
		return A.Distance < B.Distance;
	});

	for (const FCandidate& Candidate : Candidates)
	{
		if (View.Nearby.Num() >= ULootHUDWidget::MaxListed)
		{
			break;
		}
		const FItemGrant& Contents = Candidate.Pickup->GetContents();
		const UItemDefinition* Item = GetDefault<UItemDefinition>(Contents.Item);
		if (Candidate.bUseless)
		{
			// Two of what the player has no use for are one line, not two.
			if (FLootRowView* Same = View.Nearby.FindByPredicate([Item](const FLootRowView& Row) { return Row.bUseless && Row.Item == Item; }))
			{
				Same->Count += Contents.Count;
				continue;
			}
		}
		FLootRowView& Row = View.Nearby.AddDefaulted_GetRef();
		Row.Pickup = Candidate.Pickup;
		Row.Name = Item->DisplayName;
		Row.Count = Contents.Count;
		Row.Detail = IronveilItemPresentation::GetDetail(Contents, Character);
		Row.Item = Item;
		Row.Glyph = IronveilItemPresentation::GetGlyph(*Item);
		Row.Tier = IronveilItemPresentation::GetTierColor(*Item);
		Row.bUseless = Candidate.bUseless;
		Row.bInteract = Candidate.Pickup == InteractTarget && !Candidate.bUseless;
		Row.bUpgrade = IronveilItemPresentation::IsUpgrade(Contents, Character);
		Row.bSwap = Candidate.Pickup->NeedsSwapFor(Character);
	}
	return View;
}

void AIronveilHUD::HandleNearbyTake(AIronveilItemPickup* Pickup)
{
	APlayerController* PlayerController = GetOwningPlayerController();
	if (AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Nearby list: %s asked for."), *GetNameSafe(Pickup ? Pickup->GetContents().Item.Get() : nullptr));
		Character->TakePickup(Pickup);
	}
}

void AIronveilHUD::UpdatePickupToasts()
{
	APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	const UInventoryComponent* Inventory = PlayerController ? PlayerController->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!Character || !Character->IsAlive() || !Inventory)
	{
		LastCarriedPawn = nullptr;
		LastCarried.Reset();
		return;
	}
	// Everything carried, the bag and the armour worn, as counts.
	TMap<TObjectPtr<UClass>, int32> Carried;
	for (const FInventoryEntry& Entry : Inventory->GetEntries())
	{
		if (Entry.Item && Entry.Count > 0)
		{
			Carried.FindOrAdd(Entry.Item.Get()) += Entry.Count;
		}
	}
	if (Inventory->GetBag())
	{
		Carried.FindOrAdd(Inventory->GetBag().Get()) += 1;
	}
	if (const UArmorComponent* Armor = Character->GetArmor())
	{
		for (const EArmorSlot Slot : { EArmorSlot::Helmet, EArmorSlot::Vest })
		{
			if (const TSubclassOf<UArmorDefinition> Worn = Armor->GetPiece(Slot).Item)
			{
				Carried.FindOrAdd(Worn.Get()) += 1;
			}
		}
	}
	// A new body (the match's start, a respawn) brings its loadout: no toasts for that.
	if (LastCarriedPawn.Get() != Character)
	{
		LastCarriedPawn = const_cast<AIronveilCharacter*>(Character);
		LastCarried = MoveTemp(Carried);
		return;
	}
	for (const TPair<TObjectPtr<UClass>, int32>& Now : Carried)
	{
		const int32* Before = LastCarried.Find(Now.Key);
		const int32 Gained = Now.Value - (Before ? *Before : 0);
		if (Gained <= 0)
		{
			continue;
		}
		const UItemDefinition* Item = GetDefault<UItemDefinition>(Now.Key.Get());
		const bool bWorn = Item->IsA<UArmorDefinition>() || Item->IsA<UBackpackDefinition>();
		FLootToast Toast;
		Toast.Glyph = IronveilItemPresentation::GetGlyph(*Item);
		Toast.Name = Item->DisplayName;
		Toast.Tier = IronveilItemPresentation::GetTierColor(*Item);
		// Worn gear is put on at once; everything else is counted in.
		if (bWorn)
		{
			Toast.Tag = LOCTEXT("ToastWorn", "Equipped");
		}
		else
		{
			Toast.Amount = FText::Format(LOCTEXT("ToastCount", "+{0}"), Gained);
		}
		LootLayer->ShowToast(Toast);
	}
	LastCarried = MoveTemp(Carried);
}

void AIronveilHUD::OpenLootBox(AIronveilLootBox* Box)
{
	APlayerController* PlayerController = GetOwningPlayerController();
	if (!Box || !PlayerController || IsBagOpen())
	{
		return;
	}
	if (!LootWidget)
	{
		LootWidget = CreateWidget<ULootBoxWidget>(PlayerController, ULootBoxWidget::StaticClass());
		LootWidget->OnClosed.AddUObject(this, &ThisClass::CloseLootBox);
		LootWidget->OnTake.AddUObject(this, &ThisClass::HandleLootTake);
		// Over the HUD and the touch controls, under the match menu, like the bag.
		AddScreen(*LootWidget, 8);
	}
	OpenBox = Box;
	if (TouchWidget)
	{
		const IronveilTouchControls::FPlaces& Places = TouchWidget->GetPlaces();
		LootWidget->StandUnder(Places.GetMiddle(EIronveilTouchSpot::PickUp), Places.GetArea());
	}
	LootWidget->Refresh(Box->GetFallenName(), Box->GetContents(), Cast<AIronveilCharacter>(PlayerController->GetPawn()));
	LootWidget->SetVisibility(ESlateVisibility::Visible);
	UpdateOverlay();
	LootWidget->SetKeyboardFocus();
}

void AIronveilHUD::CloseLootBox()
{
	OpenBox.Reset();
	if (IsLootOpen())
	{
		LootWidget->SetVisibility(ESlateVisibility::Collapsed);
		UpdateOverlay();
	}
}

bool AIronveilHUD::IsLootOpen() const
{
	return LootWidget && LootWidget->IsVisible();
}

void AIronveilHUD::HandleLootTake(int32 Index)
{
	const APlayerController* PlayerController = GetOwningPlayerController();
	AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	if (Character && OpenBox.IsValid())
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Loot panel: row %d asked for."), Index);
		Character->TakeLoot(OpenBox.Get(), Index);
	}
}

void AIronveilHUD::UpdateLootBox(const FIronveilHUDViewData& Data)
{
	if (!IsLootOpen())
	{
		return;
	}
	const APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	const AIronveilLootBox* Box = OpenBox.Get();
	const bool bOverlay = OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
	// It shuts when the box is empty or out of reach, the player cannot act, or a menu takes over.
	if (!Character || !Box || Box->GetContents().Num() == 0 || !Character->CanAct() || bOverlay
		|| FVector::DistSquared(Box->GetActorLocation(), Character->GetActorLocation()) > FMath::Square(Character->GetInteractRange() * 2.f))
	{
		CloseLootBox();
		return;
	}
	LootWidget->Refresh(Box->GetFallenName(), Box->GetContents(), Character);
}

void AIronveilHUD::CloseBag()
{
	if (IsBagOpen())
	{
		BagWidget->SetVisibility(ESlateVisibility::Collapsed);
		UpdateOverlay();
	}
}

void AIronveilHUD::HandleBagDrop(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Bag: drop %d of %s asked for."), Count, *GetNameSafe(Item.Get()));
		IronveilController->RequestDropItem(Item, Count);
	}
}

void AIronveilHUD::HandleBagUse(TSubclassOf<UItemDefinition> Item)
{
	UE_LOG(LogIronveil, Verbose, TEXT("Bag: use of %s asked for."), *GetNameSafe(Item.Get()));
	// A healing item: that one, after the bag closes (input is blocked while it is open).
	CloseBag();
	AIronveilCharacter* Character = Cast<AIronveilCharacter>(GetOwningPawn());
	if (Character && Item && Item->IsChildOf(UHealingDefinition::StaticClass()))
	{
		ChosenHeal = Item.Get();
		Character->StartHealing(ChosenHeal);
	}
	// A throwable: the one the next throw uses.
	UThrowComponent* Throw = Character ? Character->FindComponentByClass<UThrowComponent>() : nullptr;
	if (Throw && Item && Item->IsChildOf(UThrowableDefinition::StaticClass()))
	{
		Throw->SelectThrowable(TSubclassOf<UThrowableDefinition>(Item.Get()));
		if (LootLayer)
		{
			const UItemDefinition* Ready = GetDefault<UItemDefinition>(Item);
			FLootToast Toast;
			Toast.Glyph = IronveilItemPresentation::GetGlyph(*Ready);
			Toast.Name = Ready->DisplayName;
			Toast.Tag = LOCTEXT("ThrowableReady", "Ready");
			Toast.Tier = IronveilItemPresentation::GetTierColor(*Ready);
			LootLayer->ShowToast(Toast);
		}
	}
}

FBagView AIronveilHUD::GatherBagView() const
{
	FBagView View;
	const APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	const UInventoryComponent* Inventory = PlayerController ? PlayerController->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!Character || !Inventory)
	{
		return View;
	}

	const UEquipmentComponent* Equipment = Character->GetEquipment();
	int32 SlotIndex = 0;
	for (const EWeaponSlot Slot : { EWeaponSlot::Primary, EWeaponSlot::Sidearm })
	{
		const AIronveilWeapon* Weapon = Equipment ? Equipment->GetWeaponInSlot(Slot) : nullptr;
		const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
		FBagWeaponView& WeaponView = View.Weapons[SlotIndex++];
		if (Definition)
		{
			WeaponView.Item = Weapon->GetDefinitionClass();
			WeaponView.Name = Definition->DisplayName;
			WeaponView.Icon = IronveilIcons::ForWeapon(Definition->Presentation.HudIcon);
			WeaponView.MagazineAmmo = Weapon->GetMagazineAmmo();
			WeaponView.ReserveAmmo = Weapon->GetReserveAmmo();
			WeaponView.bInHand = Weapon == Equipment->GetActiveWeapon();
			if (const UItemDefinition* Round = Definition->AmmoType ? GetDefault<UItemDefinition>(Definition->AmmoType) : nullptr)
			{
				WeaponView.Calibre = Round->DisplayName;
			}
			// Every slot the weapon has, in order: what is fitted there, or the slot's own outline.
			const TCHAR SlotGlyphs[] = { IronveilIcons::RedDot, IronveilIcons::Suppressor, IronveilIcons::Magazine, IronveilIcons::Grip, IronveilIcons::Stock };
			for (int32 SlotNumber = 0; SlotNumber < static_cast<int32>(EAttachmentSlot::Count); ++SlotNumber)
			{
				const EAttachmentSlot AttachmentSlot = static_cast<EAttachmentSlot>(SlotNumber);
				if ((Definition->AttachmentSlots & IronveilAttachments::Bit(AttachmentSlot)) == 0)
				{
					continue;
				}
				FBagAttachmentSlotView& SlotView = WeaponView.AttachmentSlots.AddDefaulted_GetRef();
				SlotView.Glyph = SlotGlyphs[SlotNumber];
				for (const TSubclassOf<UAttachmentDefinition>& Attachment : Weapon->GetAttachments())
				{
					if (Attachment && GetDefault<UAttachmentDefinition>(Attachment)->Slot == AttachmentSlot)
					{
						SlotView.Glyph = IronveilItemPresentation::GetGlyph(*GetDefault<UItemDefinition>(Attachment));
						SlotView.bFitted = true;
					}
				}
			}
		}
	}
	if (const UArmorComponent* Armor = Character->GetArmor())
	{
		auto PieceView = [](const FWornArmor& Piece)
		{
			FBagArmorView PieceInBag;
			if (const UArmorDefinition* Definition = Piece.GetDefinition())
			{
				PieceInBag.Level = Definition->Level;
				PieceInBag.Item = Definition;
				PieceInBag.Name = Definition->DisplayName;
				PieceInBag.Durability = Piece.Durability;
				PieceInBag.MaxDurability = Definition->MaxDurability;
			}
			return PieceInBag;
		};
		View.Helmet = PieceView(Armor->GetPiece(EArmorSlot::Helmet));
		View.Vest = PieceView(Armor->GetPiece(EArmorSlot::Vest));
	}
	View.BagLevel = Inventory->GetBagLevel();
	View.Bag = Inventory->GetBag() ? GetDefault<UItemDefinition>(Inventory->GetBag()) : nullptr;
	View.CapacityMultiplier = Inventory->GetBag() ? GetDefault<UBackpackDefinition>(Inventory->GetBag())->CapacityMultiplier : 1.f;

	// Everything else carried, in a steady order: what heals, what is thrown, then ammunition.
	for (const FInventoryEntry& Entry : Inventory->GetEntries())
	{
		if (!Entry.Item || Entry.Count <= 0 || Entry.Item->IsChildOf(UWeaponDefinition::StaticClass()))
		{
			continue;
		}
		// An item past its stack size takes more than one stack: the bag shows it once, with all that is carried.
		const TSubclassOf<UItemDefinition> ItemClass(Entry.Item.Get());
		if (FBagItemView* Listed = View.Items.FindByPredicate([ItemClass](const FBagItemView& Other) { return Other.Item == ItemClass; }))
		{
			Listed->Count += Entry.Count;
			continue;
		}
		const UItemDefinition* Definition = GetDefault<UItemDefinition>(Entry.Item);
		FBagItemView& Item = View.Items.AddDefaulted_GetRef();
		Item.Item = Entry.Item;
		Item.Name = Definition->DisplayName;
		Item.Count = Entry.Count;
		Item.Limit = Inventory->GetCarryLimit(Entry.Item);
		Item.Icon = IronveilItemPresentation::GetGlyph(*Definition);
		Item.Accent = IronveilItemPresentation::GetAccent(*Definition);
		Item.Tier = IronveilItemPresentation::GetTierColor(*Definition);
		const IronveilItemPresentation::ECategory Category = IronveilItemPresentation::GetCategory(*Definition);
		// Healing first, then throwables, ammunition and attachments.
		switch (Category)
		{
		case IronveilItemPresentation::ECategory::Healing:
		{
			Item.Category = 0;
			Item.bUsable = true;
			const TSubclassOf<UHealingDefinition> Healing(Entry.Item.Get());
			if (Character->FindHealingItem(Healing) != Healing)
			{
				Item.NoUse = IronveilTouchRules::GetHealRefusal(Character->GetHealth()->GetHealthNormalized());
			}
			break;
		}
		case IronveilItemPresentation::ECategory::Throwable: Item.Category = 1; Item.bUsable = true; Item.bThrowable = true; break;
		case IronveilItemPresentation::ECategory::Ammo: Item.Category = 2; Item.DropStep = BagAmmoDropStep; break;
		case IronveilItemPresentation::ECategory::Attachment: Item.Category = 3; break;
		default: Item.Category = 4; break;
		}
		if (Category == IronveilItemPresentation::ECategory::Attachment)
		{
			// Where it is: on one of the weapons, or spare in the bag.
			Item.Detail = LOCTEXT("AttachmentSpare", "Spare");
			for (const EWeaponSlot Slot : { EWeaponSlot::Primary, EWeaponSlot::Sidearm })
			{
				const AIronveilWeapon* Weapon = Equipment ? Equipment->GetWeaponInSlot(Slot) : nullptr;
				if (Weapon && Weapon->GetAttachments().Contains(TSubclassOf<UAttachmentDefinition>(Entry.Item.Get())))
				{
					Item.Detail = FText::Format(LOCTEXT("AttachmentOn", "On {0}"), Weapon->GetDefinition()->DisplayName);
					break;
				}
			}
		}
		else if (Category == IronveilItemPresentation::ECategory::Healing || Category == IronveilItemPresentation::ECategory::Throwable)
		{
			FItemGrant One;
			One.Item = Entry.Item;
			Item.Detail = IronveilItemPresentation::GetDetail(One, Character);
		}
	}
	View.Items.StableSort([](const FBagItemView& A, const FBagItemView& B) { return A.Category < B.Category; });
	return View;
}

bool AIronveilHUD::IsScoreboardShown() const
{
	// In the match only: the lobby and the results show their own lists, and before the flight there is no score yet.
	return (bScoreboardHeld || bScoreboardToggled) && OverlayWidget && OverlayWidget->GetMode() == EMatchOverlayMode::Hidden
		&& DeparturePhase == EIronveilDeparturePhase::None;
}

void AIronveilHUD::UpdateScoreboard(float DeltaSeconds)
{
	if (!HUDWidget)
	{
		return;
	}

	const bool bShown = IsScoreboardShown();
	HUDWidget->SetScoreboardVisible(bShown);
	ScoreboardRefreshTimeLeft -= DeltaSeconds;
	if (bShown && ScoreboardRefreshTimeLeft <= 0.f)
	{
		ScoreboardRefreshTimeLeft = ScoreboardRefreshInterval;
		HUDWidget->UpdateScoreboard(GatherScoreboard(/*bLobby*/ false));
	}
}

void AIronveilHUD::SetScoreboardHeld(bool bHeld)
{
	bScoreboardHeld = bHeld;
	ScoreboardRefreshTimeLeft = 0.f;
}

void AIronveilHUD::ToggleScoreboard()
{
	// Switched on unseen, it would stand there when the flight begins.
	if (DeparturePhase != EIronveilDeparturePhase::None)
	{
		return;
	}
	bScoreboardToggled = !bScoreboardToggled;
	ScoreboardRefreshTimeLeft = 0.f;
}

FScoreboardView AIronveilHUD::GatherScoreboard(bool bLobby) const
{
	FScoreboardView View;
	View.bLobby = bLobby;
	const AIronveilGameState* GameState = BoundGameState.Get();
	if (!GameState)
	{
		return View;
	}

	const EIronveilTeamMode Mode = GameState->GetTeamMode();
	View.Title = bLobby ? LOCTEXT("RosterTitle", "Players") : LOCTEXT("ScoreboardTitle", "Scoreboard");
	View.Subtitle = bLobby ? FText::GetEmpty() : MakeModeAndMap(Mode, GetWorld());

	const APlayerController* PlayerController = GetOwningPlayerController();
	const APlayerState* OwnState = PlayerController ? PlayerController->PlayerState.Get() : nullptr;

	// Free-for-all is one ranked list; the other modes group by team. Anyone without a team is only watching.
	TMap<int32, FScoreboardSection> Teams;
	FScoreboardSection Watching;
	Watching.Heading = LOCTEXT("WatchingSection", "Watching");
	Watching.Color = IronveilUIStyle::MutedTextColor;
	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		const AIronveilPlayerState* Participant = Cast<AIronveilPlayerState>(PlayerState);
		if (!Participant || Participant->IsOnlyASpectator())
		{
			continue;
		}

		FScoreboardRow Row;
		Row.Name = Participant->GetPlayerName();
		Row.Eliminations = Participant->GetKills();
		Row.Placement = Participant->GetPlacement();
		Row.PingMs = Participant->IsABot() ? -1 : FMath::RoundToInt(Participant->GetPingInMilliseconds());
		Row.bAlive = Participant->IsAlive();
		Row.bEliminated = Participant->GetStatus() == EParticipantStatus::Eliminated;
		Row.bLocalPlayer = Participant == OwnState;

		const int32 TeamId = Participant->GetTeamId();
		if (TeamId == INDEX_NONE)
		{
			Watching.Rows.Add(MoveTemp(Row));
			continue;
		}
		const int32 SectionKey = Mode == EIronveilTeamMode::FreeForAll ? 0 : TeamId;
		FScoreboardSection* Section = Teams.Find(SectionKey);
		if (!Section)
		{
			Section = &Teams.Add(SectionKey);
			if (Mode == EIronveilTeamMode::FreeForAll)
			{
				Section->Color = IronveilUIStyle::MutedTextColor;
			}
			else
			{
				Section->Heading = GetTeamDisplayName(Mode, TeamId);
				Section->Color = GetTeamDisplayColor(Mode, TeamId);
			}
		}
		Section->Rows.Add(MoveTemp(Row));
	}

	Teams.KeySort(TLess<int32>());
	for (TPair<int32, FScoreboardSection>& Team : Teams)
	{
		FScoreboardSection& Section = Team.Value;
		Section.Rows.Sort(&IsRankedAbove);
		if (!Section.Heading.IsEmpty())
		{
			int32 Alive = 0;
			for (const FScoreboardRow& Row : Section.Rows)
			{
				Alive += Row.bAlive ? 1 : 0;
			}
			Section.Summary = bLobby
				? FText::Format(LOCTEXT("TeamPlayers", "{0} {0}|plural(one=player,other=players)"), Section.Rows.Num())
				: FText::Format(LOCTEXT("TeamAlive", "{0} alive"), Alive);
		}
		View.Sections.Add(MoveTemp(Section));
	}
	if (Watching.Rows.Num() > 0)
	{
		View.Sections.Add(MoveTemp(Watching));
	}

	if (bLobby && GameState->GetPlannedBotCount() > 0)
	{
		View.Footer = FText::Format(LOCTEXT("BotsFill", "+{0} {0}|plural(one=bot fills,other=bots fill) the match"), GameState->GetPlannedBotCount());
	}
	return View;
}

FLobbyView AIronveilHUD::GatherLobbyView() const
{
	FLobbyView View;
	const AIronveilGameState* GameState = BoundGameState.Get();
	if (!GameState)
	{
		return View;
	}

	View.Heading = MakeModeAndMap(GameState->GetTeamMode(), GetWorld());
	if (GameState->IsPreMatchCountdownRunning())
	{
		View.Status = FText::Format(LOCTEXT("LobbyStarting", "Match starts in {0}"), FMath::CeilToInt(GameState->GetPreMatchSecondsRemaining()));
	}
	else
	{
		const int32 Missing = FMath::Max(GameState->GetPlayersNeededToStart() - GameState->CountHumanPlayers(), 1);
		View.Status = FText::Format(LOCTEXT("LobbyWaiting", "Waiting for {0} more {0}|plural(one=player,other=players)"), Missing);
		View.bWaiting = true;
	}
	View.Roster = GatherScoreboard(/*bLobby*/ true);
	return View;
}

bool AIronveilHUD::CanRequestRestart() const
{
	const ENetMode NetMode = GetNetMode();
	return NetMode == NM_Standalone || NetMode == NM_ListenServer;
}

void AIronveilHUD::GatherDropData(const UIronveilCharacterMovementComponent& Movement, FIronveilHUDViewData& Data) const
{
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	const AIronveilGameState* GameState = GetWorld()->GetGameState<AIronveilGameState>();
	const FIronveilFlight Flight = GameState ? GameState->GetFlight() : FIronveilFlight();
	const APawn* Pawn = Movement.GetPawnOwner();
	// Past the land's edge there is nothing below to measure to: over the land's lowest ground, as the plane's height is.
	const float Below = Movement.GetHeightAboveGround();
	const float Height = Below < UIronveilCharacterMovementComponent::NothingBelow || !Pawn ? Below : FMath::Max(Flight.Height - static_cast<float>(Flight.Start.Z - Pawn->GetActorLocation().Z), 0.f);
	Data.DropTop = FMath::RoundToInt(Flight.Height / 100.f);
	// In the plane its own height: over hill and valley the ground's would only wander up and down.
	Data.DropHeight = Data.DropStage == EIronveilDropStage::Aboard ? Data.DropTop : FMath::RoundToInt(Height / 100.f);
	Data.DropOpenFrom = FMath::RoundToInt(Tuning.HandOpenHeight / 100.f);
	Data.DropOpensAt = FMath::RoundToInt(Tuning.AutoOpenHeight / 100.f);
	const UIronveilCharacterMovementComponent::FDropState& Drop = Movement.GetDropState();
	Data.bDropHeld = Drop.bHeld && !Drop.bSpent;
	Data.DropCaption = LOCTEXT("DropDown", "Down");
	Data.DropGlyph = IronveilIcons::Descend;
	Data.PickupPrompt = LOCTEXT("DropPromptDown", "Space: down");
	if (Data.DropStage == EIronveilDropStage::Aboard)
	{
		const double Flown = GameState ? GameState->GetServerWorldTimeSeconds() - Flight.StartTime : 0.0;
		const bool bDoorOpen = Movement.MayJumpFromPlane();
		Data.DropCaption = LOCTEXT("DropJump", "Jump");
		Data.DropGlyph = IronveilIcons::Skydive;
		Data.PickupPrompt = bDoorOpen ? LOCTEXT("DropPromptJump", "Space: jump") : FText::GetEmpty();
		const int32 Left = FMath::Max(FMath::CeilToInt((bDoorOpen ? Flight.DoorCloses : Flight.DoorOpens) - Flown), 0);
		Data.bDropCalls = bDoorOpen;
		Data.DropWait = bDoorOpen ? 0 : FMath::Max(Left, 1);
		if (Left > 0)
		{
			Data.DropNote = FText::Format(bDoorOpen ? LOCTEXT("DropDoorShuts", "Auto-jump in {0} s") : LOCTEXT("DropDoorOpens", "Jump in {0} s"), Left);
			Data.bDropNoteUrgent = bDoorOpen && Left <= DropUrgentSeconds;
		}
	}
	else if (Data.DropStage == EIronveilDropStage::FreeFall && Height <= Tuning.HandOpenHeight)
	{
		Data.DropNote = FText::Format(LOCTEXT("DropOpensItself", "Parachute auto-opens at {0} m"), Data.DropOpensAt);
		Data.bCanOpenCanopy = true;
		// A key that is already down goes on diving, and opens only with the next press.
		if (!Drop.bHeld)
		{
			Data.PickupPrompt = LOCTEXT("DropPromptOpen", "Space: open");
		}
	}
	else if (const AIronveilCharacter* const Faller = Cast<AIronveilCharacter>(Pawn); Faller && Faller->GetLandingSpot().IsShown() && Faller->GetLandingSpot().bAtBorder)
	{
		// Why the mark on the ground is amber.
		Data.DropNote = LOCTEXT("DropLandsAtEdge", "Lands at the map's edge");
		Data.bDropNoteUrgent = true;
	}
	Data.bDropAtEdge = Data.DropHeight >= EdgeCallLowest && Movement.IsSteeringOverBorder();
	if (const FBox2D Land = Movement.GetLand(); Land.bIsValid && Pawn)
	{
		const FVector2D Back = Land.GetCenter() - FVector2D(Pawn->GetActorLocation());
		const APlayerController* Viewer = GetOwningPlayerController();
		Data.DropWayBack = FMath::FindDeltaAngleDegrees(Viewer ? static_cast<float>(Viewer->GetControlRotation().Yaw) : 0.f, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Back.Y, Back.X))));
	}
	Data.bMapMarked = MapMarker.IsSet();
}

FIronveilHUDViewData AIronveilHUD::GatherViewData() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(IronveilHUD_GatherViewData);
	FIronveilHUDViewData Data;
	Data.Departure = DeparturePhase;
	Data.bScreenUp = GetMatchScreenShare() >= MatchScreenTouchable;
	if (DepartureWidget && DeparturePhase == EIronveilDeparturePhase::Waiting)
	{
		Data.DropNote = DepartureWidget->GetWaitLine();
		Data.bDropNoteUrgent = DepartureWidget->IsLastCall();
	}

	const APlayerController* PlayerController = GetOwningPlayerController();
	if (const AIronveilPlayerController* IronveilPlayer = Cast<AIronveilPlayerController>(PlayerController))
	{
		Data.bSprintAsked = IronveilPlayer->GetTouchStick().IsSprintRequested();
	}
	if (const AIronveilPlayerState* Participant = PlayerController ? PlayerController->GetPlayerState<AIronveilPlayerState>() : nullptr)
	{
		Data.Kills = Participant->GetKills();
		// Only once the player is out: the death card's placement and the spectate line.
		if (OwnDeath.IsSet())
		{
			const AIronveilGameState* OwnGameState = BoundGameState.Get();
			const bool bTeams = OwnGameState && OwnGameState->GetTeamMode() == EIronveilTeamMode::Teams;
			Data.OwnPlacement = Participant->GetPlacement();
			// Teams are placed as a whole, so the count is of teams (as on the results).
			Data.PlacementOf = bTeams ? 2 : (OwnGameState ? OwnGameState->CountParticipants() : 0);
			Data.KilledByLine = OwnDeathLine;
		}
	}
	const AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	if (Character)
	{
		Data.bAlive = Character->IsAlive();
		Data.FlashAmount = Character->GetFlashAmount();
		Data.bAiming = Character->IsAiming();
		Data.bSprinting = Character->IsSprinting();
		Data.bBlownOver = Character->IsBlownOver();
		Data.bProne = Character->IsProne();
		Data.bCrouched = Character->bIsCrouched && !Data.bProne;
		Data.bScoped = Character->IsViewedInFirstPerson();
		Data.bOverSight = Character->IsAimingOverSight();
		const UEquipmentComponent* Held = Character->GetEquipment();
		Data.bSightMounted = Held && Held->GetActiveWeapon() && Held->GetActiveWeapon()->HasMountedSight();
		if (const UThrowComponent* Throw = Character->GetThrow())
		{
			Data.Throwables = Throw->GetCarriedCount();
			Data.bThrowAiming = Throw->IsAiming();
			if (const TSubclassOf<UThrowableDefinition> Chosen = Throw->GetCarriedThrowable())
			{
				const UItemDefinition* ChosenItem = GetDefault<UItemDefinition>(Chosen);
				Data.ThrowGlyph = IronveilItemPresentation::GetGlyph(*ChosenItem);
				Data.ThrowName = IronveilItemPresentation::GetShortName(*ChosenItem);
			}
			if (const TSubclassOf<UThrowableDefinition> Next = Throw->GetNextThrowable())
			{
				Data.NextThrowGlyph = IronveilItemPresentation::GetGlyph(*GetDefault<UItemDefinition>(Next));
			}
		}
		if (const UInventoryComponent* Inventory = PlayerController->FindComponentByClass<UInventoryComponent>())
		{
			Data.BagLevel = Inventory->GetBagLevel();
		}
		Data.ScopeZoom = Character->GetScopeZoom();
		Data.SightKick = Character->GetSightKick();
		Data.bThroughLens = Data.bScoped && Data.ScopeZoom >= AIronveilCharacter::ScopeLensMinZoom;
		if (const UHealthComponent* Health = Character->GetHealth())
		{
			Data.Health = Health->GetHealth();
			Data.HealthNormalized = Health->GetHealthNormalized();
		}
		if (const UArmorComponent* Armor = Character->GetArmor())
		{
			Data.Armor = Armor->GetArmor();
			Data.ArmorNormalized = Armor->GetArmorNormalized();
			// Each piece's level and what is left of it, for the gear chips.
			for (const EArmorSlot Slot : { EArmorSlot::Helmet, EArmorSlot::Vest })
			{
				const FWornArmor& Piece = Armor->GetPiece(Slot);
				const int32 Level = Piece.Item ? GetDefault<UArmorDefinition>(Piece.Item)->Level : 0;
				(Slot == EArmorSlot::Helmet ? Data.HelmetLevel : Data.VestLevel) = Level;
				(Slot == EArmorSlot::Helmet ? Data.HelmetLeft : Data.VestLeft) = Level > 0 ? Piece.GetDurabilityNormalized() : 0.f;
			}
		}
		Data.bHealing = Character->IsHealingOrStarting();
		Data.HealingProgress = Character->GetHealingProgress();

		// Knocked down, a revive under way, and what Interact would do here (the server checks it all again).
		if (const UHealthComponent* KnockHealth = Character->GetHealth(); KnockHealth && KnockHealth->IsKnockedDown())
		{
			Data.bKnockedDown = true;
			Data.KnockHealth = KnockHealth->GetKnockHealth();
			Data.KnockHealthNormalized = KnockHealth->GetKnockHealthNormalized();
			Data.bBeingRevived = Character->FindReviver() != nullptr;
			Data.ReviveProgress = Character->GetReviveProgress();
			Data.ReviveSecondsLeft = Data.bBeingRevived ? Character->GetReviveSecondsLeft() : 0.f;
		}
		if (const AIronveilCharacter* Patient = Character->GetReviveTarget())
		{
			Data.bReviving = true;
			Data.ReviveProgress = Character->GetReviveProgress();
			Data.ReviveSecondsLeft = Character->GetReviveSecondsLeft();
			const APlayerState* PatientState = Patient->GetPlayerState();
			Data.ReviveName = PatientState ? FText::FromString(PatientState->GetPlayerName()) : LOCTEXT("Teammate", "teammate");
		}
		const FInteraction Interaction = FindInteraction(*Character);
		// While the box is open it shows what it holds; its own prompt would only sit behind it.
		if (Interaction.Kind != EIronveilInteraction::OpenLootBox || !IsLootOpen())
		{
			Data.Interaction = Interaction.Kind;
			Data.InteractCaption = Interaction.Caption;
			Data.InteractWord = Interaction.Word;
			Data.InteractTarget = Interaction.Pickup ? Interaction.Pickup->GetUniqueID() : 0;
			if (Interaction.Pickup && LootLayer && LootLayer->IsMarkedRowOutOfSight())
			{
				// The hand on the button says that it takes, so the word can say what.
				Data.InteractWord = GetDefault<UItemDefinition>(Interaction.Pickup->GetContents().Item)->DisplayName;
			}
		}
		switch (Data.Interaction)
		{
		case EIronveilInteraction::Revive: Data.InteractGlyph = IronveilIcons::Revive; break;
		case EIronveilInteraction::StopRevive: Data.InteractGlyph = IronveilIcons::Close; break;
		case EIronveilInteraction::SwapPickup: Data.InteractGlyph = IronveilIcons::Swap; break;
		case EIronveilInteraction::OpenLootBox: Data.InteractGlyph = IronveilIcons::OpenCrate; break;
		default: Data.InteractGlyph = IronveilIcons::PickUp; break;
		}
		const bool bRescue = Data.Interaction == EIronveilInteraction::Revive || Data.Interaction == EIronveilInteraction::StopRevive;
		Data.bInteractHelps = Data.Interaction == EIronveilInteraction::Revive;
		if (Data.Interaction == EIronveilInteraction::SwapPickup)
		{
			Data.SwapPickupName = GetDefault<UItemDefinition>(Interaction.Pickup->GetContents().Item)->DisplayName;
		}
		// An item on the ground has its key on its row in the Nearby list; saying it twice would only cover the view.
		if (bRescue || Data.Interaction == EIronveilInteraction::OpenLootBox)
		{
			Data.PickupPrompt = FText::Format(LOCTEXT("InteractPrompt", "E: {0}"), Data.InteractCaption);
		}
		// Facing a window or a low wall within reach: Jump goes over or through it. Never offered beside a teammate who needs
		// reviving, where a tap on the wrong one of the two buttons would cost them.
		const UIronveilCharacterMovementComponent* Movement = Character->GetIronveilMovement();
		Data.bWading = Movement && Movement->IsWading();
		Data.bNoRoomToStand = Movement && Movement->LacksRoomToStand();
		if (Movement && Movement->IsGoingOver())
		{
			// A vault folds the body up as a crouch does; only the player's own wish is what the button switches.
			Data.bCrouched &= Movement->bWantsToCrouch != 0;
		}
		Data.DropStage = Character->GetDropStage();
		if (IsOverTheLand(Data.DropStage))
		{
			GatherDropData(*Movement, Data);
		}
		Data.bCanVault = !bRescue && Character->CanAct() && Movement && Movement->CanVaultNow();
		if (Data.bCanVault && Data.PickupPrompt.IsEmpty())
		{
			Data.PickupPrompt = LOCTEXT("VaultPrompt", "Space: vault");
		}

		const UEquipmentComponent* Equipment = Character->GetEquipment();
		int32 SlotIndex = 0;
		for (const EWeaponSlot Slot : { EWeaponSlot::Primary, EWeaponSlot::Sidearm })
		{
			const AIronveilWeapon* Carried = Equipment ? Equipment->GetWeaponInSlot(Slot) : nullptr;
			const UWeaponDefinition* CarriedDefinition = Carried ? Carried->GetDefinition() : nullptr;
			FIronveilWeaponSlotView& SlotView = Data.WeaponSlots[SlotIndex++];
			if (!CarriedDefinition)
			{
				continue;
			}
			SlotView.bCarried = true;
			SlotView.bActive = Carried == Equipment->GetActiveWeapon();
			SlotView.Name = CarriedDefinition->DisplayName;
			SlotView.Icon = IronveilIcons::ForWeapon(CarriedDefinition->Presentation.HudIcon);
			SlotView.MagazineAmmo = Carried->GetMagazineAmmo();
			SlotView.MagazineSize = Carried->GetMagazineSize();
			SlotView.ReserveAmmo = Carried->GetReserveAmmo();
			if (const UItemDefinition* Round = CarriedDefinition->AmmoType ? GetDefault<UItemDefinition>(CarriedDefinition->AmmoType) : nullptr)
			{
				SlotView.Calibre = Round->DisplayName;
			}
			SlotView.FireMode = IronveilItemPresentation::GetFireModeName(*CarriedDefinition);
			for (const TSubclassOf<UAttachmentDefinition>& Mounted : Carried->GetAttachments())
			{
				if (Mounted)
				{
					SlotView.AttachmentGlyphs.Add(IronveilItemPresentation::GetGlyph(*GetDefault<UItemDefinition>(Mounted)));
				}
			}
			if (!SlotView.bActive)
			{
				Data.OtherWeaponName = CarriedDefinition->DisplayName;
			}
		}
		if (const AIronveilWeapon* Weapon = Equipment ? Equipment->GetActiveWeapon() : nullptr)
		{
			Data.bHasWeapon = true;
			Data.MagazineAmmo = Weapon->GetMagazineAmmo();
			Data.ReserveAmmo = Weapon->GetReserveAmmo();
			Data.bReloading = Weapon->GetWeaponState() == EWeaponState::Reloading;
			Data.bWeaponDrawing = Weapon->GetWeaponState() == EWeaponState::Equipping;
			Data.ReloadProgress = Weapon->GetReloadProgress();
			// As in a burst: a settled first round flies straighter than the crosshair shows, and the bars would jump apart with it.
			Data.SpreadDegrees = Weapon->GetCurrentSpread(0.0);
			Data.bAimOnEnemy = Data.bAlive && IsAimOnEnemy(*PlayerController, *Character, *Weapon);
			if (const UWeaponDefinition* Definition = Weapon->GetDefinition())
			{
				Data.MagazineSize = Weapon->GetMagazineSize();
				Data.WeaponName = Definition->DisplayName;
				Data.bScopeCanZoom = Weapon->GetZoomLevels().Num() > 1;
			}
		}

		// Recomputed every frame, so the arrow keeps pointing at the attacker while the player turns.
		if (bHasLastDamageSource && PlayerController)
		{
			const FVector ToSource = LastDamageSource - Character->GetActorLocation();
			Data.bHasDamageDirection = !ToSource.IsNearlyZero();
			Data.DamageDirectionDegrees = FRotator::NormalizeAxis(ToSource.Rotation().Yaw - PlayerController->GetControlRotation().Yaw);
		}
	}

	// The inventory replicates to its owner only, so only the local player's own count is known here.
	if (const UInventoryComponent* Inventory = PlayerController ? PlayerController->FindComponentByClass<UInventoryComponent>() : nullptr)
	{
		TArray<FIronveilHealView> Heals;
		for (const FInventoryEntry& Entry : Inventory->GetEntries())
		{
			if (!Entry.Item || Entry.Count <= 0 || !Entry.Item->IsChildOf(UHealingDefinition::StaticClass()))
			{
				continue;
			}
			const TSubclassOf<UHealingDefinition> Kind(Entry.Item.Get());
			FIronveilHealView* Heal = Heals.FindByPredicate([Kind](const FIronveilHealView& Other) { return Other.Item == Kind; });
			if (!Heal)
			{
				const UItemDefinition* Definition = GetDefault<UItemDefinition>(Entry.Item);
				Heal = &Heals.AddDefaulted_GetRef();
				Heal->Item = Kind;
				Heal->Glyph = IronveilItemPresentation::GetGlyph(*Definition);
				Heal->Name = Definition->DisplayName;
				Heal->bUseful = Character && Character->FindHealingItem(Kind) == Kind;
			}
			Heal->Count += Entry.Count;
		}
		// The heal button shows the item chosen while it is being used, else what a press would use now (or, at full health,
		// the first one carried), and how many of that there are; the others wait in its picker.
		const TSubclassOf<UHealingDefinition> InUse = Character && ChosenHeal && Character->IsHealingOrStarting() ? ChosenHeal
			: Character ? Character->FindHealingItem(nullptr) : TSubclassOf<UHealingDefinition>();
		const int32 ShownHeal = FMath::Max(Heals.IndexOfByPredicate([InUse](const FIronveilHealView& Heal) { return Heal.Item == InUse; }), 0);
		Data.HealGlyph = IronveilIcons::Medkit;
		if (Heals.IsValidIndex(ShownHeal))
		{
			Data.HealGlyph = Heals[ShownHeal].Glyph;
			Data.HealingItems = Heals[ShownHeal].Count;
			Data.bHealUseful = Heals[ShownHeal].bUseful;
			Heals.RemoveAt(ShownHeal);
		}
		Data.OtherHeals = MoveTemp(Heals);
	}

	const AIronveilGameState* GameState = BoundGameState.Get();
	if (GameState)
	{
		Data.AliveParticipants = GameState->CountAliveParticipants();
		Data.DropAboard = GameState->GetAboardCount();
		Data.bMatchRunning = GameState->IsMatchInProgress();
		Data.bMatchOver = GameState->IsDecided();
		Data.MatchSecondsRemaining = Data.bMatchRunning ? GameState->GetMatchSecondsRemaining() : -1.f;
	}

	// Looking at anyone other than yourself means spectating (the server picks who; see AIronveilGameMode).
	const APawn* ViewPawn = PlayerController ? Cast<APawn>(PlayerController->GetViewTarget()) : nullptr;
	if (ViewPawn && ViewPawn != PlayerController->GetPawn())
	{
		const AIronveilPlayerState* Watched = ViewPawn->GetPlayerState<AIronveilPlayerState>();
		Data.bSpectating = true;
		Data.SpectatedName = Watched ? FText::FromString(Watched->GetPlayerName()) : FText::GetEmpty();
		Data.SpectatedEliminations = Watched ? Watched->GetKills() : 0;
		Data.SpectatedColor = GetTeamDisplayColor(GameState ? GameState->GetTeamMode() : EIronveilTeamMode::Coop, Watched ? Watched->GetTeamId() : INDEX_NONE);
		const AIronveilCharacter* WatchedCharacter = Cast<AIronveilCharacter>(ViewPawn);
		if (const UHealthComponent* WatchedHealth = WatchedCharacter ? WatchedCharacter->GetHealth() : nullptr)
		{
			Data.SpectatedHealthNormalized = WatchedHealth->GetHealthNormalized();
			Data.SpectatedHealth = WatchedHealth->GetHealth();
			Data.bSpectatedKnockedDown = WatchedHealth->IsKnockedDown();
			Data.SpectatedKnockHealth = WatchedHealth->GetKnockHealth();
			Data.SpectatedKnockNormalized = WatchedHealth->GetKnockHealthNormalized();
		}
		if (const UArmorComponent* WatchedArmor = WatchedCharacter ? WatchedCharacter->GetArmor() : nullptr)
		{
			Data.SpectatedArmorNormalized = WatchedArmor->GetArmorNormalized();
		}
		// The weapon in their hands is in plain sight; what they carry is not.
		const UEquipmentComponent* WatchedEquipment = WatchedCharacter ? WatchedCharacter->GetEquipment() : nullptr;
		const AIronveilWeapon* WatchedWeapon = WatchedEquipment ? WatchedEquipment->GetActiveWeapon() : nullptr;
		Data.SpectatedWeapon = WatchedWeapon && WatchedWeapon->GetDefinition() ? WatchedWeapon->GetDefinition()->DisplayName : FText::GetEmpty();

		// Teammate or not, and where this player is among those that can be inspected: the server's own order (by
		// player id, teammates only while any of them is up), rebuilt from the player states.
		const AIronveilPlayerState* OwnState = PlayerController->GetPlayerState<AIronveilPlayerState>();
		const int32 OwnTeam = OwnState ? OwnState->GetTeamId() : INDEX_NONE;
		Data.bSpectatingTeammate = Watched && OwnTeam != INDEX_NONE && Watched->GetTeamId() == OwnTeam;
		if (Data.bSpectatingTeammate && GameState && GameState->GetTeamMode() != EIronveilTeamMode::FreeForAll)
		{
			Data.SpectatedColor = IronveilUIStyle::GetTeammateColor(GetTeamNumber(*GameState, *Watched));
		}
		if (GameState)
		{
			TArray<const AIronveilPlayerState*> Mates;
			TArray<const AIronveilPlayerState*> Everyone;
			for (const APlayerState* Member : GameState->PlayerArray)
			{
				const AIronveilPlayerState* IronveilMember = Cast<AIronveilPlayerState>(Member);
				if (!IronveilMember || IronveilMember == OwnState || !IronveilMember->IsAlive() || !IronveilMember->GetPawn())
				{
					continue;
				}
				Everyone.Add(IronveilMember);
				if (OwnTeam != INDEX_NONE && IronveilMember->GetTeamId() == OwnTeam)
				{
					Mates.Add(IronveilMember);
				}
			}
			TArray<const AIronveilPlayerState*>& Candidates = Mates.Num() > 0 ? Mates : Everyone;
			Candidates.Sort([](const AIronveilPlayerState& A, const AIronveilPlayerState& B) { return A.GetPlayerId() < B.GetPlayerId(); });
			Data.SpectateCount = Candidates.Num();
			Data.SpectateIndex = Candidates.IndexOfByKey(Watched) + 1;
		}
		// A teammate's supplies come from the server's team status, sent to the team only.
		const AIronveilPlayerController* IronveilController = Cast<AIronveilPlayerController>(PlayerController);
		if (const FTeammateStatus* Status = Data.bSpectatingTeammate && IronveilController ? IronveilController->FindTeammateStatus(Watched) : nullptr)
		{
			Data.bSpectatedTeamDetail = true;
			Data.SpectatedMagazineAmmo = Status->MagazineAmmo;
			Data.SpectatedReserveAmmo = Status->ReserveAmmo;
			Data.SpectatedHealingItems = Status->HealingItems;
			Data.SpectatedThrowables = Status->Throwables;
		}
	}
	return Data;
}

void AIronveilHUD::UpdateOverlay()
{
	if (!OverlayWidget)
	{
		return;
	}

	const AIronveilGameState* GameState = BoundGameState.Get();
	const FName CurrentMatchState = GameState ? GameState->GetMatchState() : MatchState::EnteringMap;

	if (CurrentMatchState == MatchState::EnteringMap || CurrentMatchState == MatchState::WaitingToStart)
	{
		bMenuRequested = false;
		// The lobby shows while a dedicated server gathers players; its last seconds are the big countdown.
		const bool bLobby = GameState && CurrentMatchState == MatchState::WaitingToStart
			&& (!GameState->IsPreMatchCountdownRunning() || GameState->IsLobbyCountdownRunning());
		if (bLobby)
		{
			OverlayWidget->ShowLobby(GatherLobbyView());
		}
		else
		{
			OverlayWidget->ShowPreMatch(FMath::CeilToInt(GameState ? GameState->GetPreMatchSecondsRemaining() : 0.f));
		}
	}
	else if (CurrentMatchState == MatchState::InProgress)
	{
		if (bMenuRequested && OverlayWidget->GetMode() != EMatchOverlayMode::Menu)
		{
			OverlayWidget->ShowMenu(CanRequestRestart());
		}
		else if (!bMenuRequested && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden)
		{
			OverlayWidget->Hide();
		}
	}
	else
	{
		bMenuRequested = false;
		ShowResults();
	}

	// Overlay screens own the whole view; the HUD would only show through their backdrop. The opening has a screen of its own.
	const bool bMatchScreen = OverlayWidget->GetMode() == EMatchOverlayMode::Hidden && DeparturePhase == EIronveilDeparturePhase::None;
	if (HUDWidget)
	{
		HUDWidget->SetVisibility(bMatchScreen ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (MapWidget)
	{
		// The bag and the full map are dark but not solid: the minimap would stand behind them as a grey square.
		const bool bMapShown = bMatchScreen && !IsBagOpen() && !IsFullMapOpen();
		MapWidget->SetVisibility(bMapShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	const bool bInteractive = OverlayWidget->IsInteractive() || IsBagOpen() || IsFullMapOpen() || IsLootOpen();
	if (bInteractive != bInteractiveInputApplied)
	{
		ApplyInputMode(bInteractive);
	}
}

void AIronveilHUD::ShowResults()
{
	const APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilPlayerState* Participant = PlayerController ? PlayerController->GetPlayerState<AIronveilPlayerState>() : nullptr;
	const AIronveilGameState* GameState = BoundGameState.Get();

	const bool bTeams = GameState && GameState->GetTeamMode() == EIronveilTeamMode::Teams;
	const float NextMatchSeconds = GameState ? GameState->GetNextMatchSecondsRemaining() : -1.f;

	FMatchResultsView Results;
	Results.bParticipant = Participant && Participant->GetTeamId() != INDEX_NONE;
	Results.bVictory = Results.bParticipant && GameState
		&& GameState->GetWinningTeam() != INDEX_NONE
		&& Participant->GetTeamId() == GameState->GetWinningTeam();
	Results.bDraw = Results.bParticipant && GameState && GameState->GetWinningTeam() == INDEX_NONE;
	Results.bFreeForAll = GameState && GameState->GetTeamMode() == EIronveilTeamMode::FreeForAll;
	Results.bCanRestart = CanRequestRestart();
	Results.bWaitingForHost = GetNetMode() == NM_Client && NextMatchSeconds < 0.f;
	Results.Placement = Participant ? Participant->GetPlacement() : 0;
	// Teams are placed as a whole, so the count is of teams.
	Results.ParticipantCount = bTeams ? 2 : (GameState ? GameState->CountParticipants() : 0);
	Results.Eliminations = Participant ? Participant->GetKills() : 0;
	Results.bEliminated = Participant && Participant->GetStatus() == EParticipantStatus::Eliminated;
	Results.Damage = FMath::RoundToInt(DamageDealt);
	Results.Headshots = HeadshotHits;
	// Only when somebody did it: a fall or an unknown cause has no name to put there.
	if (OwnDeath.IsSet() && OwnDeath->bHasEliminator)
	{
		Results.EliminatedBy = OwnDeath->Headline;
		Results.EliminatedByGlyph = OwnDeath->CauseGlyph;
		Results.EliminatedByDetail = OwnDeath->DistanceMetres >= 0
			? FText::Format(LOCTEXT("ResultsKilledBy", "{0}  ·  {1} m"), OwnDeath->CauseName, FText::AsNumber(OwnDeath->DistanceMetres))
			: OwnDeath->CauseName;
	}
	Results.SurvivedSeconds = OwnDeath.IsSet() ? OwnDeath->SurvivedSeconds : (GameState ? GameState->GetSecondsPlayed() : 0);
	// A free-roam walk (the asset showcase) is not a match. Only a finished match pays: this screen also shows while a
	// restart travels (LeavingMap) or a match aborts, before anyone has won. Rewards already paid stay through the travel.
	const FIronveilPlayableMap* Playable = FindPlayableMap(GetWorld());
	const bool bMatchFinished = GameState && GameState->GetMatchState() == MatchState::WaitingPostMatch;
	Results.View = Playable ? Playable->LoadingPicture : FSoftObjectPath();
	Results.bEarnsRewards = Results.bParticipant && !(Playable && Playable->bFreeRoam) && (bMatchFinished || GrantedRewards.IsSet());
	if (OverlayWidget->GetMode() != EMatchOverlayMode::Results)
	{
		ResultsOpenedAt = GetWorld()->GetRealTimeSeconds();
	}
	GrantMatchRewards(Results);
	Results.Rewards = GrantedRewards;

	// The winner (GameState) and placement and kills (PlayerState) can replicate after the match state, so this runs
	// every tick of the results phase and rebuilds the screen only when something it shows has changed.
	const FString Signature = FString::Printf(TEXT("%d%d%d%d%d%d%d%d%d|%d|%d|%d|%d|%d|%d|%d"), Results.bParticipant ? 1 : 0, Results.bVictory ? 1 : 0,
		Results.bDraw ? 1 : 0, Results.bFreeForAll ? 1 : 0, Results.bCanRestart ? 1 : 0, Results.bWaitingForHost ? 1 : 0,
		Results.bEliminated ? 1 : 0, Results.bEarnsRewards ? 1 : 0, Results.Rewards.IsSet() ? 1 : 0, Results.Placement, Results.ParticipantCount,
		Results.Eliminations, Results.SurvivedSeconds, Results.Damage, Results.Headshots, OwnDeath.IsSet() ? 1 : 0);
	if (OverlayWidget->GetMode() != EMatchOverlayMode::Results || Signature != ShownResultsSignature)
	{
		ShownResultsSignature = Signature;
		OverlayWidget->ShowResults(Results);
	}

	OverlayWidget->SetNextMatchCountdown(NextMatchSeconds >= 0.f ? FMath::CeilToInt(NextMatchSeconds) : -1);
	OverlayWidget->SetResultsScoreboard(GatherScoreboard(/*bLobby*/ false));
}

void AIronveilHUD::GrantMatchRewards(const FMatchResultsView& Results)
{
	// Once a match: the results rebuild as late data arrives. The placement prices a line, so the grant waits for it,
	// but never long. Only a teams draw places nobody; elsewhere the fallen are placed when they fall and the survivors
	// when the match ends (a free-for-all draw ranks them too), which a client can learn a second after the result.
	const AIronveilGameState* GameState = BoundGameState.Get();
	const bool bTeamsDraw = Results.bDraw && GameState && GameState->GetTeamMode() == EIronveilTeamMode::Teams;
	const bool bPlacementSettled = Results.Placement > 0 || bTeamsDraw || GetWorld()->GetRealTimeSeconds() - ResultsOpenedAt >= RewardSettleSeconds;
	if (GrantedRewards.IsSet() || !Results.bEarnsRewards || !bPlacementSettled)
	{
		return;
	}
	UIronveilProfile* Profile = UIronveilProfile::Load();
	FIronveilMatchRecord Match;
	Match.Placement = Results.Placement;
	Match.Kills = Results.Eliminations;
	Match.SurvivedSeconds = Results.SurvivedSeconds;
	Match.bVictory = Results.bVictory;
	const FIronveilRewards Rewards = IronveilRewards::Compute(Match, Profile->Daily);

	FMatchRewardsView View;
	View.Lines = Rewards.Lines;
	View.TotalXP = Rewards.TotalXP;
	View.Iron = Rewards.Iron;
	View.XPBefore = Profile->TotalXP;
	Profile->Record(Match, Rewards);
	View.XPAfter = Profile->TotalXP;
	View.IronBalance = Profile->Iron;
	const bool bSaved = Profile->Save();

	FString LineXP;
	for (const FIronveilRewardLine& Line : Rewards.Lines)
	{
		LineXP += FString::Printf(TEXT("%s%s +%d"), LineXP.IsEmpty() ? TEXT("") : TEXT(", "), *Line.Label.ToString(), Line.XP);
	}
	UE_LOG(LogIronveil, Log, TEXT("Rewards: %s = %d XP, +%d Iron (placement %d, %d kills, %d s); the profile has %d XP, %d Iron and %d matches (%s)."),
		*LineXP, Rewards.TotalXP, Rewards.Iron, Match.Placement, Match.Kills, Match.SurvivedSeconds, Profile->TotalXP, Profile->Iron, Profile->Matches,
		bSaved ? TEXT("saved") : TEXT("NOT saved"));
	GrantedRewards = MoveTemp(View);
}

void AIronveilHUD::ApplyInputMode(bool bInteractive)
{
	bInteractiveInputApplied = bInteractive;

	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController)
	{
		return;
	}

	// Menus and results own the screen: hidden touch controls let go of every finger and take no touches, so the
	// overlay's buttons get them.
	if (TouchWidget)
	{
		if (bInteractive)
		{
			TouchWidget->ReleaseAll();
		}
		TouchWidget->SetVisibility(bInteractive ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}

	if (bInteractive)
	{
		if (AIronveilPlayerController* IronveilController = GetIronveilController())
		{
			IronveilController->ReleaseCharacterInputs();
		}

		// Game-and-UI (not UI-only) so the menu key still reaches Enhanced Input and can close the menu.
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		if (OverlayWidget)
		{
			InputMode.SetWidgetToFocus(OverlayWidget->TakeWidget());
		}
		PlayerController->SetInputMode(InputMode);
		PlayerController->SetShowMouseCursor(true);
	}
	else
	{
		PlayerController->SetInputMode(FInputModeGameOnly());
		PlayerController->SetShowMouseCursor(false);
	}
}

bool AIronveilHUD::IsBlockingGameplayInput() const
{
	return (OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden) || IsBagOpen() || IsFullMapOpen() || IsLootOpen();
}

void AIronveilHUD::ToggleMatchMenu()
{
	const AIronveilGameState* GameState = BoundGameState.Get();
	if (!GameState || !GameState->IsMatchInProgress())
	{
		return;
	}

	bMenuRequested = !bMenuRequested;
	UpdateOverlay();
}

bool AIronveilHUD::IsAimOnEnemy(const APlayerController& PlayerController, const AIronveilCharacter& Character, const AIronveilWeapon& Weapon) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(IronveilHUD_IsAimOnEnemy);
	const UWeaponDefinition* Definition = Weapon.GetDefinition();
	if (!Definition)
	{
		return false;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	PlayerController.GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Direction = ViewRotation.Vector();
	// From level with the character, as AIronveilWeapon aims, so nobody between the camera and the player counts.
	const float AlongToEyes = FMath::Max(FVector::DotProduct(Character.GetPawnViewLocation() - ViewLocation, Direction), 0.f);
	const FVector Start = ViewLocation + Direction * AlongToEyes;
	const FVector End = ViewLocation + Direction * Definition->Firing.MaxRange;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IronveilHUDAimOnEnemy), /*bTraceComplex*/ false, &Character);
	QueryParams.AddIgnoredActor(&Weapon);
	// Shots pass through teammates while friendly fire is off (AHitscanWeapon), so an enemy behind one still counts.
	constexpr int32 MaxTeammatesSeenThrough = 4;
	for (int32 Pass = 0; Pass <= MaxTeammatesSeenThrough; ++Pass)
	{
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, IronveilCollision::Weapon, QueryParams))
		{
			return false;
		}
		if (!AIronveilGameState::IsShotProtected(&Character, Hit.GetActor()))
		{
			const AIronveilCharacter* Target = Cast<AIronveilCharacter>(Hit.GetActor());
			return Target && Target->IsAlive() && AIronveilPlayerState::AreHostile(&Character, Target);
		}
		QueryParams.AddIgnoredActor(Hit.GetActor());
	}
	return false;
}

void AIronveilHUD::HandleHitConfirmed(const FCombatFeedback& Feedback)
{
	DamageDealt += Feedback.Amount;
	HeadshotHits += Feedback.bHeadshot ? 1 : 0;
	if (!HUDWidget)
	{
		return;
	}
	HUDWidget->ShowHitMarker(Feedback.bKilled, Feedback.bHeadshot);
	if (Feedback.bHasHitLocation)
	{
		HUDWidget->ShowDamageNumber(Feedback.HitLocation, Feedback.Amount, Feedback.bHeadshot, Feedback.bKilled);
	}
}

void AIronveilHUD::HandleDamageTaken(const FCombatFeedback& Feedback)
{
	bHasLastDamageSource = Feedback.bHasSource;
	LastDamageSource = Feedback.SourceLocation;
	if (HUDWidget)
	{
		HUDWidget->ShowDamageTaken();
	}
}

void AIronveilHUD::HandleElimination(const FEliminationReport& Report)
{
	const APlayerController* PlayerController = GetOwningPlayerController();
	const APlayerState* OwnState = PlayerController ? PlayerController->PlayerState.Get() : nullptr;
	const bool bOwnDeath = OwnState && Report.Victim == OwnState && !Report.bKnockdown;
	// Kept before anything else, so the spectate line and the results have it even without a HUD widget.
	if (bOwnDeath)
	{
		const AIronveilGameState* GameState = BoundGameState.Get();
		OwnDeath = MakeDeathCard(Report, GameState ? GameState->GetSecondsPlayed() : 0);
		OwnDeathLine = MakeKilledByLine(OwnDeath.GetValue());
	}
	if (!HUDWidget)
	{
		return;
	}

	const FText VictimName = Report.Victim ? FText::FromString(Report.Victim->GetPlayerName()) : LOCTEXT("Unknown", "Someone");
	const FText EliminatorName = Report.Eliminator ? FText::FromString(Report.Eliminator->GetPlayerName()) : FText::GetEmpty();

	FIronveilFeedEntry Entry;
	Entry.Eliminator = EliminatorName;
	Entry.Victim = VictimName;
	Entry.bHeadshot = Report.bHeadshot;
	Entry.bKnockdown = Report.bKnockdown;
	Entry.bEliminatorIsYou = OwnState && Report.Eliminator == OwnState;
	Entry.bVictimIsYou = OwnState && Report.Victim == OwnState;
	Entry.CauseGlyph = GetKillCauseGlyph(Report);
	HUDWidget->AddFeedEntry(Entry);

	if (Report.bKnockdown)
	{
		// The player's own knockdown needs no callout: the title and bar in the middle say it for as long as it lasts.
		if (OwnState && Report.Eliminator == OwnState && Report.Victim != OwnState)
		{
			HUDWidget->ShowCenterMessage(IronveilIcons::Revive, LOCTEXT("YouKnockedEyebrow", "Knocked down"), VictimName, IronveilUIStyle::AccentColor);
		}
		return;
	}

	if (bOwnDeath)
	{
		HUDWidget->ShowDeathCard(OwnDeath.GetValue());
	}
	else if (OwnState && Report.Eliminator == OwnState)
	{
		HUDWidget->ShowCenterMessage(IronveilIcons::Kill,
			Report.bHeadshot ? LOCTEXT("YouEliminatedHeadshot", "Headshot elimination") : LOCTEXT("YouEliminatedEyebrow", "Eliminated"),
			VictimName, IronveilUIStyle::AccentColor, MakeKillReward(GetWorld()));
	}
}

void AIronveilHUD::HandleResume()
{
	bMenuRequested = false;
	UpdateOverlay();
}

void AIronveilHUD::OpenSettings(bool bFromMenu)
{
	const AIronveilGameState* GameState = BoundGameState.Get();
	const AIronveilPlayerController* IronveilController = GetIronveilController();
	if (!OverlayWidget || !IronveilController || !GameState || !GameState->IsMatchInProgress())
	{
		return;
	}
	bMenuRequested = true;
	bSettingsReturnToMenu = bFromMenu;
	OverlayWidget->ShowSettings(IronveilController->GetControlSettings(), TouchWidget != nullptr);
	UpdateOverlay();
}

void AIronveilHUD::HandleSettingsRequested()
{
	OpenSettings(/*bFromMenu*/ true);
}

void AIronveilHUD::HandleSettingsChanged(const FIronveilControlSettings& Settings)
{
	// Applied at once, so a sensitivity change can be felt before closing.
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->SetControlSettings(Settings);
	}
}

void AIronveilHUD::HandleSettingsClosed()
{
	if (const AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->SaveControlSettings();
	}
	if (bSettingsReturnToMenu && OverlayWidget)
	{
		OverlayWidget->ShowMenu(CanRequestRestart());
	}
	else
	{
		bMenuRequested = false;
	}
	UpdateOverlay();
}

void AIronveilHUD::HandleRestart()
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->RequestRestartMatch();
	}
}

void AIronveilHUD::HandleMainMenu()
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->ReturnToMainMenu();
	}
}

void AIronveilHUD::HandleQuit()
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->QuitToDesktop();
	}
}

#undef LOCTEXT_NAMESPACE
