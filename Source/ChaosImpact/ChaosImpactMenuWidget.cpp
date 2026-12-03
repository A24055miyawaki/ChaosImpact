#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactReplays.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactTitleIntro.h"
#include "ChaosImpactTitleDemo.h"
#include "ChaosImpactMusic.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ChaosImpactTouchLayoutEditor.h"
#include "ChaosImpactParty.h"
#include "ChaosImpactRuleCard.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/GameViewportClient.h"
#include "ChaosImpactPaint.h"

#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactTitleDemo.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactSessionSubsystem.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactCharacterSelect.h"
#include "ChaosImpact.h"
#include "ChaosImpactColourEdit.h"
#include "ChaosImpactMyCharaMaker.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactGallery.h"
#include "ChaosImpactRecordBoards.h"
#include "ChaosImpactCollectionBoard.h"
#include "ChaosImpactMovies.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactProfileCard.h"
#include "ChaosImpactCollectionPaint.h"
#include "ChaosImpactDojoMenu.h"
#include "ChaosImpactModeMenu.h"
#include "ChaosImpactDojoLessons.h"
#include "ChaosImpactDojoVideo.h"
#include "ChaosImpactBallSwitch.h"
#include "ChaosImpactChargeWidget.h"
#include "ChaosImpactDojo.h"
#include "ChaosImpactLocalTourney.h"
#include "ChaosImpactLoadoutSubsystem.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSettingsScreen.h"
#include "ChaosImpactResults.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableText.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "ImageUtils.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ChaosImpactSoloStages.h"
#include "InputCoreTypes.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "ChaosImpactPhonePad.h"

namespace
{
	// The shared colours and helpers (ChaosImpactPaint), named here so a unity build that puts this file beside one using
	// ChaosImpactPaint sees one and the same thing, not two.
	using ChaosImpactPaint::Ink;
	using ChaosImpactPaint::Fire;
	using ChaosImpactPaint::Ice;
	using ChaosImpactPaint::Gold;
	using ChaosImpactPaint::Paper;
	using ChaosImpactPaint::Muted;
	using ChaosImpactPaint::Violet;
	using ChaosImpactPaint::PlayerAccents;
	using ChaosImpactPaint::WithAlpha;
	using ChaosImpactPaint::EaseOut;
	using ChaosImpactPaint::MakeSkewed;
	using ChaosImpactPaint::ETextAlign;

	// The rules screen's list of kinds: five rows of tiles (バトル / バトルロイヤル / そのほか / パーティ / 大会).
	// (2026-11-23: 大会 = トーナメント and リーグ戦, under the others; the rows a little closer so the five stay above もどる.)
	constexpr int32 ModePickerRows = 5;
	constexpr float ModePickerTop = 200.0f;
	constexpr float ModePickerStep = 103.0f;
	constexpr float ModePickerTile = 93.0f;
	FLinearColor ModePickerRowColor(const int32 Row)
	{
		return Row == 0 ? Fire : Row == 1 ? Gold : Row == 2 ? Violet : Row == 3 ? FLinearColor(1.0f, 0.18f, 0.42f, 1.0f) : FLinearColor(0.3f, 0.9f, 0.55f, 1.0f);
	}

	bool IsMenuKeyAllowed(const UChaosImpactMenuWidget* Widget, const FKey Key)
	{
		const AChaosImpactPlayerController* Controller = Widget
			? Cast<AChaosImpactPlayerController>(Widget->GetOwningPlayer()) : nullptr;
		if (!Controller || !Controller->IsTrainingMode())
		{
			return true;
		}
		// Player entry hears every device: whichever presses first takes the next place.
		if (Widget->GetScreen() == EChaosImpactScreen::ControllerAssignment)
		{
			return true;
		}
		// A lone player works the menus with either device (team select, pause, rules, results). With several
		// local players each device belongs to its own player; online follows the room's any-device rule.
		const UGameInstance* GameInstance = Widget->GetGameInstance();
		if (GameInstance && GameInstance->GetLocalPlayers().Num() <= 1)
		{
			return true;
		}
		return Controller->AcceptsInputKey(Key);
	}

	/** Player entry sees every controller's buttons, whichever Slate user they belong to. */
	class FControllerJoinProcessor : public IInputProcessor
	{
	public:
		explicit FControllerJoinProcessor(UChaosImpactMenuWidget* InWidget) : Widget(InWidget) {}

		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}

		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			UChaosImpactMenuWidget* Menu = Widget.Get();
			return Menu && Menu->HandleAnyUserKeyDown(InKeyEvent);
		}

		virtual bool HandleAnalogInputEvent(FSlateApplication& SlateApp, const FAnalogInputEvent& InAnalogInputEvent) override
		{
			UChaosImpactMenuWidget* Menu = Widget.Get();
			return Menu && Menu->HandleAnyUserAnalog(InAnalogInputEvent);
		}

		virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			UChaosImpactMenuWidget* Menu = Widget.Get();
			return Menu && Menu->HandleAnyUserKeyUp(InKeyEvent);
		}

		virtual const TCHAR* GetDebugName() const override { return TEXT("ChaosImpactControllerJoin"); }

	private:
		TWeakObjectPtr<UChaosImpactMenuWidget> Widget;
	};

	bool IsMenuMouseAllowed(const UChaosImpactMenuWidget* Widget)
	{
		const AChaosImpactPlayerController* Controller = Widget
			? Cast<AChaosImpactPlayerController>(Widget->GetOwningPlayer()) : nullptr;
		// (Player entry hears every device, the mouse included.)
		if (Widget && Widget->GetScreen() == EChaosImpactScreen::ControllerAssignment)
		{
			return true;
		}
		// The full-screen pause belongs to P1, but the mouse may belong to P2-P4. Reduced mouse controls must
		// still be able to close that menu without borrowing P1's controller.
		if (Controller && Widget && (Widget->GetScreen() == EChaosImpactScreen::Pause
			|| Widget->GetScreen() == EChaosImpactScreen::Settings
			|| Widget->GetScreen() == EChaosImpactScreen::TrainingSettings
			|| Widget->GetScreen() == EChaosImpactScreen::TrainingOverlay))
		{
			if (const UGameInstance* Instance = Controller->GetGameInstance())
			{
				for (const ULocalPlayer* Local : Instance->GetLocalPlayers())
				{
					const AChaosImpactPlayerController* MousePlayer = Local ? Cast<AChaosImpactPlayerController>(Local->GetPlayerController(Controller->GetWorld())) : nullptr;
					if (MousePlayer && !MousePlayer->IsUsingGamepad()
						&& ChaosImpactSettings::GetPlayerControlScheme(MousePlayer) != EChaosImpactControlScheme::Normal) { return true; }
				}
			}
		}
		return !Controller || !Controller->IsTrainingMode() || !Controller->IsPrimaryUsingGamepad();
	}

	// Drawing and pointer hit testing both use this design space: 1600 x 900, or 900 x 1600 on a phone held upright
	// (スマホ版, for the screens laid out that way: UChaosImpactMenuWidget::HasPortraitLayout).
	FVector2D GMenuCanvas(1600.0, 900.0);
	/** マイルーム's コレクション on an upright screen: its 1600 x 900 page scaled to the 900 width, in the middle. */
	constexpr float CollectionUprightScale = 900.0f / 1600.0f;
	constexpr float CollectionUprightTop = (1600.0f - 900.0f * 900.0f / 1600.0f) * 0.5f;

	bool IsPortraitCanvas()
	{
		return GMenuCanvas.Y > GMenuCanvas.X;
	}

	/** A design point as the コレクション's page sees it (the same, unless upright). */
	FVector2D ToCollectionPoint(const FVector2D& DesignPoint)
	{
		return GMenuCanvas.Y > GMenuCanvas.X ? (DesignPoint - FVector2D(0.0, CollectionUprightTop)) / CollectionUprightScale : DesignPoint;
	}

	/** A part of a landscape page drawn somewhere else on an upright one: its point From lands on To, sized by Scale. */
	FGeometry MoveDesign(const FGeometry& Design, const FVector2D& From, const FVector2D& To, const float Scale)
	{
		return Design.MakeChild(FVector2f(Design.GetLocalSize()), FSlateLayoutTransform(Scale, FVector2f(To - From * Scale)));
	}

	float DesignScale(const FGeometry& Geometry)
	{
		return FMath::Max(0.01f, FMath::Min(Geometry.GetLocalSize().X / static_cast<float>(GMenuCanvas.X),
			Geometry.GetLocalSize().Y / static_cast<float>(GMenuCanvas.Y)));
	}


	/** Tips shown one after another while waiting online (a few seconds each). */
	const TCHAR* OnlineWaitTip(const float Time)
	{
		static const TCHAR* Tips[] = {
			TEXT("ためて投げると、速くて重い一球になる"),
			TEXT("ダッシュ中はボールをすり抜けられる"),
			TEXT("ボール化すると、味方に投げてもらえる"),
			TEXT("同じあいことばの人だけが、同じ部屋に入れる"),
			TEXT("ロビーではボールで遊びながら待てる"),
			TEXT("特殊ボールは、拾うまで何が出るかわからない"),
		};
		return Tips[FMath::FloorToInt(Time / 4.0f) % UE_ARRAY_COUNT(Tips)];
	}

	struct FMenuPainter
	{
		const FGeometry& Geometry;
		FSlateWindowElementList& Elements;
		int32 Layer;
		float Alpha = 1.0f;

		void Box(float X, float Y, float W, float H, FLinearColor Color) const
		{
			if (W <= 0.0f || H <= 0.0f)
			{
				return;
			}
			FSlateDrawElement::MakeBox(Elements, Layer,
				Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, WithAlpha(Color, Alpha));
		}

		void Line(FVector2D From, FVector2D To, FLinearColor Color, float Width = 1.0f) const
		{
			const TArray<FVector2D> Points{From, To};
			FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(),
				Points, ESlateDrawEffect::None, WithAlpha(Color, Alpha), true, Width);
		}

		void Ring(FVector2D Center, float Radius, FLinearColor Color, float Width, int32 Segments = 56) const
		{
			TArray<FVector2D> Points;
			Points.Reserve(Segments + 1);
			for (int32 Segment = 0; Segment <= Segments; ++Segment)
			{
				const float Angle = UE_TWO_PI * Segment / Segments;
				Points.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
			}
			FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(),
				Points, ESlateDrawEffect::None, WithAlpha(Color, Alpha), true, Width);
		}

		void Outline(float X, float Y, float W, float H, FLinearColor Color, float Width) const
		{
			Box(X, Y, W, Width, Color);
			Box(X, Y + H - Width, W, Width, Color);
			Box(X, Y, Width, H, Color);
			Box(X + W - Width, Y, Width, H, Color);
		}

		void Text(const FString& Value, float X, float Y, float Size, FLinearColor Color,
			ETextAlign Align = ETextAlign::Left, FName Face = TEXT("Black"),
			float OutlineSize = 0.0f, FLinearColor OutlineColor = Ink) const
		{
			if (Value.IsEmpty() || Alpha * Color.A <= 0.001f)
			{
				return;
			}
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(Face, Size,
				FFontOutlineSettings(FMath::RoundToInt(OutlineSize), WithAlpha(OutlineColor, Alpha * Color.A)));
			if (Align != ETextAlign::Left)
			{
				const float Width = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()
					->Measure(Value, Font).X;
				X -= Align == ETextAlign::Center ? Width * 0.5f : Width;
			}
			const FVector2f Area(2400.0f, Size * 2.4f);
			// Drawn once: an offset drop-shadow copy read as doubled text.
			FSlateDrawElement::MakeText(Elements, Layer,
				Geometry.ToPaintGeometry(Area, FSlateLayoutTransform(FVector2f(X, Y))),
				Value, Font, ESlateDrawEffect::None, WithAlpha(Color, Alpha));
		}
	};

	/**
	 * Rules screen, クラッシュボール: a card beside the rows with the field in miniature (red goal, the giant ball, blue
	 * goal, each team's throws pushing it the other way) and the rule in four short points.
	 */
	void PaintCrashRuleGuide(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time)
	{
		constexpr float W = 390.0f;
		constexpr float H = 484.0f;
		const float In = EaseOut((Time - 0.3f) / 0.35f);
		const FGeometry Card = MakeSkewed(Design, 1100.0f + (1.0f - In) * 90.0f, 196.0f, W, H, -0.06f);
		const FMenuPainter P{Card, Elements, Layer, In};
		const FLinearColor Red = ChaosImpactMatch::GetTeamColor(0);
		const FLinearColor Blue = ChaosImpactMatch::GetTeamColor(1);
		P.Box(10.0f, 12.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		P.Box(0.0f, 0.0f, W, H, FLinearColor(0.012f, 0.016f, 0.03f, 0.94f));
		P.Box(0.0f, 0.0f, W, 8.0f, Violet);
		P.Text(TEXT("クラッシュボール"), 26.0f, 18.0f, 28.0f, Paper);
		P.Text(FString::Printf(TEXT("2チーム ・ %d分"), ChaosImpactMatch::CrashBallMinutes), 28.0f, 60.0f, 16.0f, Violet, ETextAlign::Left, TEXT("Bold"));

		// The field: red goal left, blue goal right, the giant ball rocking between them as throws land.
		const FMenuPainter F{Card, Elements, Layer + 1, In};
		constexpr float FX = 24.0f;
		constexpr float FY = 90.0f;
		constexpr float FW = W - 48.0f;
		constexpr float FH = 120.0f;
		F.Box(FX, FY, FW, FH, FLinearColor(0.035f, 0.05f, 0.09f, 1.0f));
		F.Box(FX + FW * 0.5f - 1.0f, FY + 6.0f, 2.0f, FH - 12.0f, WithAlpha(Paper, 0.18f));
		F.Box(FX, FY + 4.0f, FW * 0.5f, 3.0f, WithAlpha(Red, 0.35f));
		F.Box(FX + FW * 0.5f, FY + 4.0f, FW * 0.5f, 3.0f, WithAlpha(Blue, 0.35f));
		const auto Goal = [&](const float X, const FLinearColor& Color, const float Facing)
		{
			F.Box(X - 12.0f, FY + FH * 0.5f - 30.0f, 24.0f, 60.0f, WithAlpha(Color, 0.25f));
			F.Line(FVector2D(X + Facing * 12.0f, FY + FH * 0.5f - 30.0f), FVector2D(X - Facing * 12.0f, FY + FH * 0.5f - 30.0f), Color, 4.0f);
			F.Line(FVector2D(X - Facing * 12.0f, FY + FH * 0.5f - 30.0f), FVector2D(X - Facing * 12.0f, FY + FH * 0.5f + 30.0f), Color, 4.0f);
			F.Line(FVector2D(X - Facing * 12.0f, FY + FH * 0.5f + 30.0f), FVector2D(X + Facing * 12.0f, FY + FH * 0.5f + 30.0f), Color, 4.0f);
		};
		Goal(FX + 18.0f, Red, 1.0f);
		Goal(FX + FW - 18.0f, Blue, -1.0f);
		const float Sway = FMath::Sin(Time * 1.3f) * 34.0f;
		const FVector2D Ball(FX + FW * 0.5f + Sway, FY + FH * 0.5f);
		// Each team's small balls fly in from its own side and knock the giant ball towards the other goal.
		for (int32 Team = 0; Team < 2; ++Team)
		{
			const float Phase = FMath::Frac(Time * 0.9f + Team * 0.5f);
			const float Side = Team == 0 ? -1.0f : 1.0f;
			const FVector2D From(Ball.X + Side * 120.0f, Ball.Y + (Team == 0 ? 26.0f : -26.0f));
			const FVector2D Shot = FMath::Lerp(From, Ball + FVector2D(Side * 26.0f, 0.0f), Phase);
			const FLinearColor Color = Team == 0 ? Red : Blue;
			F.Ring(Shot, 3.5f, WithAlpha(Color, FMath::Sin(Phase * UE_PI)), 7.0f, 16);
			// The way this team pushes.
			const float ArrowX = Ball.X - Side * 44.0f;
			const float Tip = ArrowX - Side * 26.0f;
			F.Line(FVector2D(ArrowX, Ball.Y + (Team == 0 ? -38.0f : 38.0f)), FVector2D(Tip, Ball.Y + (Team == 0 ? -38.0f : 38.0f)), Color, 4.0f);
			F.Line(FVector2D(Tip, Ball.Y + (Team == 0 ? -38.0f : 38.0f)), FVector2D(Tip + Side * 9.0f, Ball.Y + (Team == 0 ? -46.0f : 30.0f)), Color, 4.0f);
			F.Line(FVector2D(Tip, Ball.Y + (Team == 0 ? -38.0f : 38.0f)), FVector2D(Tip + Side * 9.0f, Ball.Y + (Team == 0 ? -30.0f : 46.0f)), Color, 4.0f);
		}
		F.Ring(Ball, 12.0f, Gold, 24.0f, 40);
		F.Ring(Ball, 24.0f, Ink, 3.0f, 40);
		F.Ring(Ball + FVector2D(-7.0f, -7.0f), 3.0f, WithAlpha(Paper, 0.8f), 6.0f, 12);

		// The rule in four points.
		struct FPoint { const TCHAR* Head; const TCHAR* Body; FLinearColor Color; };
		const FPoint Points[] = {
			{TEXT("巨大球を押す"), TEXT("ボールを当てて押す。溜めるほど強い"), Gold},
			{TEXT("ゴールでKO勝ち"), TEXT("相手ゴールに入れたら即勝利"), Violet},
			{TEXT("カウント"), TEXT("100から減る。少ない方が勝ち"), Ice},
			{TEXT("延長戦"), TEXT("負けている側が攻める間は続く"), Fire},
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Points); ++Index)
		{
			const float PointIn = EaseOut((Time - 0.45f - Index * 0.07f) / 0.3f);
			const FMenuPainter L{Card, Elements, Layer + 1, In * PointIn};
			const float Y = 230.0f + Index * 62.0f + (1.0f - PointIn) * 14.0f;
			L.Box(24.0f, Y + 4.0f, 30.0f, 30.0f, Points[Index].Color);
			L.Text(FString::FromInt(Index + 1), 39.0f, Y + 6.0f, 18.0f, Ink, ETextAlign::Center);
			L.Text(Points[Index].Head, 66.0f, Y, 21.0f, Paper);
			L.Text(Points[Index].Body, 66.0f, Y + 31.0f, 14.0f, Muted, ETextAlign::Left, TEXT("Bold"));
		}
	}

	/** Deep navy field split by a blue slab on the left and a red slab on the right. */
	void PaintBackdrop(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const float Time, const FSlateBrush* Demo = nullptr, const float DemoAlpha = 0.0f, const float Open = 1.0f)
	{
		const FMenuPainter Flat{Design, Elements, Layer};
		if (IsPortraitCanvas())
		{
			// Upright: the same navy field, the blue slab across the top-left corner and the red across the bottom-right,
			// the white streaks running down between them.
			for (int32 Band = 0; Band < 32; ++Band)
			{
				const float T = Band / 31.0f;
				Flat.Box(-1400.0f, Band * 50.0f, 3700.0f, 51.0f, FMath::Lerp(
					FLinearColor(0.022f, 0.03f, 0.06f, 1.0f), FLinearColor(0.003f, 0.004f, 0.01f, 1.0f), T));
			}
			const FGeometry Upright = MakeSkewed(Design, 0.0f, 0.0f, 900.0f, 1600.0f, -0.12f);
			const FMenuPainter S{Upright, Elements, Layer};
			S.Box(-2000.0f, -40.0f, 2090.0f, 1680.0f, FLinearColor(0.0f, 0.10f, 0.40f, 0.62f));
			S.Box(90.0f, -40.0f, 9.0f, 1680.0f, WithAlpha(Ice, 0.9f));
			S.Box(111.0f, -40.0f, 3.0f, 1680.0f, WithAlpha(Ice, 0.35f));
			S.Box(800.0f, -40.0f, 2000.0f, 1680.0f, FLinearColor(0.40f, 0.0f, 0.03f, 0.62f));
			S.Box(791.0f, -40.0f, 9.0f, 1680.0f, WithAlpha(Fire, 0.9f));
			S.Box(776.0f, -40.0f, 3.0f, 1680.0f, WithAlpha(Fire, 0.35f));
			for (int32 Stripe = 0; Stripe < 16; ++Stripe)
			{
				const float X = FMath::Fmod(Stripe * 283.0f + Time * (70.0f + Stripe * 11.0f), 2400.0f) - 700.0f;
				S.Box(X, -40.0f, 1.5f + Stripe % 3, 1680.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.016f + (Stripe % 4) * 0.007f));
			}
			Flat.Box(-1400.0f, 0.0f, 3700.0f, 54.0f, WithAlpha(Ink, 0.55f));
			Flat.Box(-1400.0f, 1546.0f, 3700.0f, 54.0f, WithAlpha(Ink, 0.65f));
			return;
		}
		for (int32 Band = 0; Band < 18; ++Band)
		{
			const float T = Band / 17.0f;
			Flat.Box(-1400.0f, Band * 50.0f, 4400.0f, 51.0f, FMath::Lerp(
				FLinearColor(0.022f, 0.03f, 0.06f, 1.0f), FLinearColor(0.003f, 0.004f, 0.01f, 1.0f), T));
		}
		if (Demo && DemoAlpha > 0.0f)
		{
			// The title demo shows through the dark middle only: between the blue and red slabs, inside the top and
			// bottom bars, colourless and dimmed into the backdrop's own navy.
			const FGeometry Middle = MakeSkewed(Design, 291.0f, 54.0f, 1038.0f, 792.0f, -0.36f);
			Elements.PushClip(FSlateClippingZone(Middle));
			FSlateDrawElement::MakeBox(Elements, Layer,
				Design.ToPaintGeometry(FVector2f(1324.0f, 792.0f), FSlateLayoutTransform(FVector2f(148.0f, 54.0f))),
				Demo, ESlateDrawEffect::None, FLinearColor(0.36f, 0.47f, 0.88f, 0.34f * DemoAlpha));
			Elements.PopClip();
		}

		const FGeometry Slant = MakeSkewed(Design, 0.0f, 0.0f, 1600.0f, 900.0f, -0.36f);
		// (2026-11-26, the title's arrival: Open below 1 the dark is still parting from the middle, and the slabs are running
		// in from the sides over it. The dark a layer over the demo and the slabs one more over the dark: in one layer the
		// pictures and the boxes are not drawn in a sure order.)
		const FMenuPainter S{Slant, Elements, Open < 1.0f ? Layer + 2 : Layer};
		if (Open < 1.0f)
		{
			const FMenuPainter Dark{Slant, Elements, Layer + 1};
			const float Part = Open * 1100.0f;
			Dark.Box(-2400.0f, -40.0f, 2400.0f + 810.0f - Part, 980.0f, Ink);
			Dark.Box(810.0f + Part, -40.0f, 3200.0f, 980.0f, Ink);
			// Their parting edges lit, blue and red (only once they part).
			if (Open > 0.0f)
			{
				Dark.Box(810.0f - Part - 6.0f, -40.0f, 6.0f, 980.0f, WithAlpha(Ice, 0.9f * (1.0f - Open)));
				Dark.Box(810.0f + Part, -40.0f, 6.0f, 980.0f, WithAlpha(Fire, 0.9f * (1.0f - Open)));
			}
		}
		const float BlueIn = -(1.0f - Open) * 1500.0f;
		const float RedIn = (1.0f - Open) * 1500.0f;
		S.Box(-2000.0f + BlueIn, -40.0f, 2280.0f, 980.0f, FLinearColor(0.0f, 0.10f, 0.40f, 0.62f));
		S.Box(280.0f + BlueIn, -40.0f, 11.0f, 980.0f, WithAlpha(Ice, 0.9f));
		S.Box(305.0f + BlueIn, -40.0f, 3.0f, 980.0f, WithAlpha(Ice, 0.35f));
		S.Box(1340.0f + RedIn, -40.0f, 2000.0f, 980.0f, FLinearColor(0.40f, 0.0f, 0.03f, 0.62f));
		S.Box(1329.0f + RedIn, -40.0f, 11.0f, 980.0f, WithAlpha(Fire, 0.9f));
		S.Box(1312.0f + RedIn, -40.0f, 3.0f, 980.0f, WithAlpha(Fire, 0.35f));
		for (int32 Stripe = 0; Stripe < 24; ++Stripe)
		{
			const float X = FMath::Fmod(Stripe * 283.0f + Time * (70.0f + Stripe * 11.0f), 3800.0f) - 1100.0f;
			// (Not over the dark of the title's arrival: they come with the slabs.)
			S.Box(X, -40.0f, 1.5f + Stripe % 3, 980.0f,
				FLinearColor(1.0f, 1.0f, 1.0f, (0.016f + (Stripe % 4) * 0.007f) * Open));
		}
		Flat.Box(-1400.0f, 0.0f, 4400.0f, 54.0f, WithAlpha(Ink, 0.55f));
		Flat.Box(-1400.0f, 846.0f, 4400.0f, 54.0f, WithAlpha(Ink, 0.65f));
	}

	/** Red/blue bars that cross the screen once when a menu page opens. */
	void PaintEnterWipe(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const float Time)
	{
		if (Time >= 0.5f)
		{
			return;
		}
		const float E = EaseOut(Time / 0.45f);
		const FGeometry Slant = MakeSkewed(Design, 0.0f, 0.0f, static_cast<float>(GMenuCanvas.X), static_cast<float>(GMenuCanvas.Y),
			IsPortraitCanvas() ? -0.12f : -0.36f);
		const FMenuPainter S{Slant, Elements, Layer, 1.0f - E};
		S.Box(FMath::Lerp(1750.0f, -900.0f, E), -40.0f, 300.0f, 980.0f, Fire);
		S.Box(FMath::Lerp(2120.0f, -560.0f, E), -40.0f, 90.0f, 980.0f, Ice);
	}

	void PaintHeader(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FString& Label, const float Time)
	{
		const float E = EaseOut((Time - 0.06f) / 0.4f);
		// (Upright: lower and a little smaller, under the back button, kept inside the narrow screen.)
		const bool bUpright = IsPortraitCanvas();
		const FGeometry Header = MakeSkewed(Design, (bUpright ? 70.0f : 110.0f) - (1.0f - E) * 90.0f, bUpright ? 110.0f : 66.0f,
			bUpright ? 760.0f : 900.0f, 120.0f, -0.2f);
		const FMenuPainter P{Header, Elements, Layer, E};
		P.Text(Label, 0.0f, 0.0f, bUpright ? ChaosImpactPaint::HudFit(Label, 60.0f, 720.0f) : 60.0f, Paper, ETextAlign::Left, TEXT("Black"));
		// The short blue tick sits before the red bar so it never crosses the backdrop's blue edge.
		P.Box(4.0f, 100.0f, 44.0f * E, 10.0f, Ice);
		P.Box(60.0f, 100.0f, 230.0f * E, 10.0f, Fire);
	}

	void PaintBar(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const FString& Label, const FLinearColor& Accent, const float Blend,
		const bool bPressed, const bool bDisabled, const float Alpha, const float Time)
	{
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const FGeometry Bar = MakeSkewed(Design, Rect.Left + 14.0f * Blend, Rect.Top, W, H, -0.3f,
			bPressed ? 0.96f : 1.0f);
		const FMenuPainter P{Bar, Elements, Layer, Alpha};
		const bool bNeutral = Accent.Equals(Muted);
		const FLinearColor Fill = bNeutral ? Paper : Accent;
		const bool bInkText = bNeutral || Accent.Equals(Gold);
		const float Fold = bDisabled ? 0.0f : EaseOut(Blend);

		P.Box(8.0f, 9.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		P.Box(0.0f, 0.0f, W, H, bDisabled
			? FLinearColor(0.02f, 0.024f, 0.034f, 0.9f) : FLinearColor(0.018f, 0.024f, 0.04f, 0.97f));
		P.Box(0.0f, 0.0f, W * Fold, H, Fill);
		P.Box(0.0f, 0.0f, 9.0f, H, bDisabled ? WithAlpha(Muted, 0.35f) : Accent);

		const FLinearColor Resting = bDisabled ? WithAlpha(Muted, 0.55f) : Paper;
		const FLinearColor TextColor = FMath::Lerp(Resting, bInkText ? Ink : Paper, Fold);
		// (Smaller when the label would run past the bar's chevron.)
		const float Size = ChaosImpactPaint::HudFit(Label, H >= 80.0f ? 32.0f : 27.0f, W - 38.0f - 60.0f);
		P.Text(Label, 38.0f, H * 0.5f - Size * 0.8f, Size, TextColor);
		if (Fold > 0.05f)
		{
			const float CX = W - 40.0f;
			P.Line(FVector2D(CX - 12.0f, H * 0.5f - 12.0f), FVector2D(CX, H * 0.5f), WithAlpha(TextColor, Fold), 4.0f);
			P.Line(FVector2D(CX, H * 0.5f), FVector2D(CX - 12.0f, H * 0.5f + 12.0f), WithAlpha(TextColor, Fold), 4.0f);
			P.Outline(-6.0f, -6.0f, W + 12.0f, H + 12.0f,
				WithAlpha(Paper, Fold * (0.3f + 0.3f * FMath::Sin(Time * 6.0f))), 2.0f);
		}
	}

	/**
	 * The pause menu's item: a slanted row down its panel, numbered; the one chosen fills with its colour, slides out
	 * and carries a chevron.
	 */
	void PaintPauseItem(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const FString& Label, const FLinearColor& Accent, const float Blend,
		const bool bPressed, const bool bDisabled, const float Alpha, const float Time, const int32 Number)
	{
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const float B = bDisabled ? 0.0f : EaseOut(Blend);
		const FGeometry Row = MakeSkewed(Design, Rect.Left + 22.0f * B, Rect.Top, W, H, -0.22f, bPressed ? 0.97f : 1.0f);
		const ChaosImpactPaint::FPainter P{Row, Elements, Layer, Alpha * (bDisabled ? 0.5f : 1.0f)};
		const ChaosImpactPaint::FPainter Up = ChaosImpactPaint::HudAbove(P, 1);
		const ChaosImpactPaint::FPainter Top = ChaosImpactPaint::HudAbove(P, 2);
		const TArray<FVector2D> Shape{FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)};
		// Resting: a dark glassy row with its colour's tick; chosen: its colour, light at the top.
		P.Box(6.0f, 7.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.35f * (0.4f + 0.6f * B)));
		ChaosImpactPaint::HudPoly(P, Shape, ChaosImpactPaint::MakeFill(FLinearColor(0.05f, 0.07f, 0.12f, 0.78f), FLinearColor(0.012f, 0.018f, 0.035f, 0.82f)));
		if (B > 0.01f)
		{
			FLinearColor Deep = Accent * 0.55f;
			Deep.A = 1.0f;
			ChaosImpactPaint::HudPoly(ChaosImpactPaint::FPainter{Row, Elements, Layer, Alpha * B}, {FVector2D(0.0, 0.0), FVector2D(W * B, 0.0),
				FVector2D(W * B, H), FVector2D(0.0, H)}, ChaosImpactPaint::MakeFill(FMath::Lerp(Accent, Paper, 0.18f), Deep));
			Up.Box(0.0f, 0.0f, W * B, 2.0f, WithAlpha(Paper, 0.6f * B));
		}
		Up.Box(0.0f, 0.0f, 7.0f, H, bDisabled ? WithAlpha(Muted, 0.5f) : Accent);
		Up.Box(0.0f, H - 1.0f, W, 1.0f, WithAlpha(Paper, 0.08f));
		// The number, then the label.
		Top.Text(FString::Printf(TEXT("%02d"), Number), 30.0f, H * 0.5f - 13.0f, 18.0f,
			B > 0.5f ? WithAlpha(Paper, 0.85f) : WithAlpha(Accent, 0.9f), ChaosImpactPaint::ETextAlign::Left, TEXT("BlackItalic"));
		const float Size = ChaosImpactPaint::HudFit(Label, H >= 58.0f ? 29.0f : H >= 48.0f ? 25.0f : 21.0f, W - 74.0f - 56.0f);
		if (B > 0.5f)
		{
			ChaosImpactPaint::HudText3D(Top, Label, 74.0f, H * 0.5f - Size * 0.72f, Size, Paper, ChaosImpactPaint::ETextAlign::Left,
				TEXT("Black"), 2.0f);
		}
		else
		{
			Top.Text(Label, 74.0f, H * 0.5f - Size * 0.72f, Size, bDisabled ? Muted : WithAlpha(Paper, 0.92f), ChaosImpactPaint::ETextAlign::Left,
				TEXT("Black"));
		}
		if (B > 0.05f)
		{
			// A chevron nudging the way it goes, and a breathing rim.
			const float CX = W - 34.0f + 5.0f * FMath::Sin(Time * 6.0f) * B;
			const FLinearColor Mark = WithAlpha(Paper, B);
			Top.Line(FVector2D(CX - 11.0f, H * 0.5f - 11.0f), FVector2D(CX, H * 0.5f), Mark, 4.0f);
			Top.Line(FVector2D(CX, H * 0.5f), FVector2D(CX - 11.0f, H * 0.5f + 11.0f), Mark, 4.0f);
			Top.Outline(-4.0f, -4.0f, W + 8.0f, H + 8.0f, WithAlpha(Paper, B * (0.35f + 0.25f * FMath::Sin(Time * 5.0f))), 2.0f);
		}
	}

	/**
	 * A setting on the rules page: its name on the left, its value in a box between ◀ ▶ (they nudge while it is chosen,
	 * to show it changes sideways). A fixed one shows 固定 instead of the arrows.
	 */
	void PaintRuleRow(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const FSlateRect& Rect,
		const FString& Label, const FString& Value, const FLinearColor& Accent, const float Blend, const bool bPressed, const bool bDisabled,
		const bool bFixed, const float Alpha, const float Time)
	{
		namespace CP = ChaosImpactPaint;
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const float B = bDisabled ? 0.0f : EaseOut(Blend);
		const FGeometry Row = MakeSkewed(Design, Rect.Left + 14.0f * B, Rect.Top, W, H, -0.12f, bPressed ? 0.98f : 1.0f);
		const CP::FPainter P{Row, Elements, Layer, Alpha * (bDisabled && !bFixed ? 0.55f : 1.0f)};
		const CP::FPainter Up = CP::HudAbove(P, 1);
		const CP::FPainter Top = CP::HudAbove(P, 2);
		P.Box(8.0f, 9.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		FLinearColor Lit = Accent * (0.16f + 0.2f * B);
		Lit.A = 0.96f;
		CP::HudPoly(P, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
			CP::MakeFill(FMath::Lerp(FLinearColor(0.04f, 0.055f, 0.1f, 0.94f), Lit, B), FLinearColor(0.008f, 0.012f, 0.026f, 0.96f)));
		Up.Box(0.0f, 0.0f, 8.0f, H, bDisabled && !bFixed ? WithAlpha(Muted, 0.5f) : Accent);
		Up.Box(0.0f, 0.0f, W, 1.5f, WithAlpha(Paper, 0.12f + 0.3f * B));
		// The name.
		Top.Text(Label, 32.0f, H * 0.5f - 15.0f, CP::HudFit(Label, 22.0f, W * 0.3f - 40.0f), B > 0.5f ? Paper : WithAlpha(Paper, 0.75f),
			CP::ETextAlign::Left, TEXT("Black"));
		// The value in its box, between the arrows.
		const float BoxL = W * 0.3f;
		const float BoxW = W - BoxL - 24.0f;
		CP::RoundedBox(Up, BoxL, 10.0f, BoxW, H - 20.0f, 10.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.35f));
		const float Mid = BoxL + BoxW * 0.5f;
		const float ValueRoom = BoxW - 140.0f;
		const float ValueSize = CP::HudFit(Value, 30.0f, ValueRoom, TEXT("Black"));
		CP::HudText3D(Top, Value, Mid, H * 0.5f - ValueSize * 0.72f, ValueSize, bDisabled && !bFixed ? Muted : Paper, CP::ETextAlign::Center,
			TEXT("Black"), 2.0f);
		if (bFixed)
		{
			const float TagW = CP::HudMeasure(TEXT("固定"), 14.0f, TEXT("Black")) + 20.0f;
			CP::RoundedBox(Top, BoxL + BoxW - TagW - 12.0f, H * 0.5f - 12.0f, TagW, 24.0f, 12.0f, WithAlpha(Paper, 0.16f));
			CP::HudAbove(Top, 1).Text(TEXT("固定"), BoxL + BoxW - TagW * 0.5f - 12.0f, H * 0.5f - 10.0f, 14.0f, WithAlpha(Paper, 0.8f),
				CP::ETextAlign::Center, TEXT("Black"));
		}
		else if (!bDisabled)
		{
			const float Nudge = 4.0f * FMath::Sin(Time * 6.0f) * B;
			const FLinearColor Arrow = FMath::Lerp(WithAlpha(Paper, 0.45f), Accent.Equals(Muted) ? Paper : FMath::Lerp(Accent, Paper, 0.3f), B);
			const float Y = H * 0.5f;
			const float LX = BoxL + 30.0f - Nudge;
			const float RX = BoxL + BoxW - 30.0f + Nudge;
			Top.Line(FVector2D(LX + 9.0f, Y - 13.0f), FVector2D(LX - 4.0f, Y), Arrow, 5.0f);
			Top.Line(FVector2D(LX - 4.0f, Y), FVector2D(LX + 9.0f, Y + 13.0f), Arrow, 5.0f);
			Top.Line(FVector2D(RX - 9.0f, Y - 13.0f), FVector2D(RX + 4.0f, Y), Arrow, 5.0f);
			Top.Line(FVector2D(RX + 4.0f, Y), FVector2D(RX - 9.0f, Y + 13.0f), Arrow, 5.0f);
		}
		if (B > 0.01f)
		{
			CP::HudAbove(P, 3).Outline(-4.0f, -4.0f, W + 8.0f, H + 8.0f, WithAlpha(Paper, B * (0.45f + 0.3f * FMath::Sin(Time * 5.0f))), 2.0f);
		}
	}

	/** A kind of match in the rules screen's list: its emblem, its name, a line on how it is won; the one in use marked. */
	void PaintModeEmblem(const ChaosImpactPaint::FPainter& Icon, const FChaosImpactMatchRules& Rules, const FVector2D& At, const float Unit,
		const FLinearColor& Mark, const float Time);

	void PaintModeTile(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const FSlateRect& Rect, const int32 Mode,
		const FString& Name, const FLinearColor& Accent, const float Blend, const bool bPressed, const bool bDisabled, const bool bCurrent,
		const FString& Blocker, const float Alpha, const float Time)
	{
		namespace CP = ChaosImpactPaint;
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const float B = bDisabled ? 0.0f : EaseOut(Blend);
		const FGeometry Card = MakeSkewed(Design, Rect.Left, Rect.Top - 8.0f * B, W, H, -0.1f, (1.0f + 0.03f * B) * (bPressed ? 0.97f : 1.0f));
		const CP::FPainter P{Card, Elements, Layer, Alpha * (bDisabled ? 0.45f : 1.0f)};
		const CP::FPainter Up = CP::HudAbove(P, 1);
		const CP::FPainter Top = CP::HudAbove(P, 3);
		FLinearColor Deep = Accent * (0.16f + 0.26f * B);
		Deep.A = 0.97f;
		P.Box(10.0f, 12.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(P, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
			CP::MakeFill(Deep, FLinearColor(0.008f, 0.01f, 0.025f, 0.97f)));
		CP::HudPoly(Up, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, 5.0), FVector2D(0.0, 5.0)}, CP::MakeFill(FMath::Lerp(Accent, Paper, 0.35f), Accent));
		Up.Outline(0.0f, 0.0f, W, H, WithAlpha(Paper, 0.1f), 1.0f);
		FChaosImpactMatchRules Kind;
		AChaosImpactPlayerController::ApplyMatchChoice(Kind, Mode);
		PaintModeEmblem(CP::HudAbove(P, 2), Kind, FVector2D(W - 62.0f, H * 0.5f), 42.0f, WithAlpha(FMath::Lerp(Accent, Paper, 0.3f), 0.45f + 0.5f * B),
			Time * (0.4f + 0.6f * B));
		// (The tiles are shorter since the list has five rows: the name and its line kept apart, the tag over them.)
		const float NameMax = FMath::Min(34.0f, H * 0.29f);
		const float NameSize = CP::HudFit(Name, NameMax, W - 130.0f);
		CP::HudText3D(Top, Name, 20.0f, H * 0.26f + (NameMax - NameSize) * 0.6f, NameSize, Paper, CP::ETextAlign::Left, TEXT("Black"), 2.0f);
		const FString Line = !Blocker.IsEmpty() ? Blocker
			: Mode == 0 ? TEXT("ポイントを一番かせいだ人の勝ち")
			: Mode <= 3 ? TEXT("チームの合計ポイントで勝負")
			: Mode == 4 ? TEXT("巨大球を相手のゴールへ押し込め")
			: Mode == 5 ? TEXT("3回当てて倒す・2本先取")
			: Mode == 6 ? TEXT("最後の1人になれば勝ち")
			: Mode <= 9 ? TEXT("最後まで生き残ったチームの勝ち")
			: Mode == 11 ? TEXT("ルビーを一番多く集めた人の勝ち")
			: Mode == 12 ? TEXT("王冠を合計30カウント持てば勝ち")
			: Mode == 13 ? TEXT("人間 対 ゾンビ・体力0でゾンビに")
			: Mode == 14 ? TEXT("爆弾を投げて押しつけろ・爆発したら脱落")
			: Mode == AChaosImpactPlayerController::TournamentAllAtOnceChoice ? TEXT("全試合いっしょに・待ち時間は練習や観戦")
			: Mode == AChaosImpactPlayerController::LeagueOneAtATimeChoice ? TEXT("全員と総当たり・1試合ずつみんなで観戦")
			: Mode == AChaosImpactPlayerController::LeagueAllAtOnceChoice ? TEXT("全員と総当たり・同じ節は全試合いっしょに")
			: TEXT("1試合ずつ順番に・みんなで観戦");
		Top.Text(Line, 21.0f, H - 33.0f, CP::HudFit(Line, 15.0f, W - 42.0f, TEXT("Bold")), Blocker.IsEmpty() ? WithAlpha(Paper, 0.75f) : Fire,
			CP::ETextAlign::Left, TEXT("Bold"));
		if (bCurrent)
		{
			const float TagW = CP::HudMeasure(TEXT("いまのルール"), 12.0f, TEXT("Black")) + 18.0f;
			CP::RoundedBox(Top, 18.0f, 6.0f, TagW, 18.0f, 9.0f, Gold);
			CP::HudAbove(Top, 1).Text(TEXT("いまのルール"), 18.0f + TagW * 0.5f, 6.0f, 12.0f, Ink, CP::ETextAlign::Center, TEXT("Black"));
		}
		if (B > 0.01f)
		{
			CP::HudAbove(P, 4).Outline(-5.0f, -5.0f, W + 10.0f, H + 10.0f, WithAlpha(Paper, B * (0.6f + 0.3f * FMath::Sin(Time * 5.0f))), 3.0f);
		}
	}

	/** The rules page's emblem for a kind of match (ChaosImpactRuleCard::PaintEmblem). */
	void PaintModeEmblem(const ChaosImpactPaint::FPainter& Icon, const FChaosImpactMatchRules& Rules, const FVector2D& At, const float Unit,
		const FLinearColor& Mark, const float Time)
	{
		ChaosImpactRuleCard::PaintEmblem(Icon, Rules, At, Unit, Mark, Time);
	}

	/**
	 * The online menu's tile: a leaning card in its colour, an emblem for what it is (eight players round a ball, two
	 * facing, a bracket, a key, rising bars, signal bars), its name big in English and in Japanese, and a line on what
	 * it does. The one chosen lifts and lights.
	 */
	void PaintOnlineTile(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const FSlateRect& Rect,
		const FString& Big, const FString& Name, const FString& Kind, const FLinearColor& Accent, const float Blend, const bool bPressed,
		const bool bDisabled, const float Alpha, const float Time)
	{
		namespace CP = ChaosImpactPaint;
		// (Rounded: a tile sliding in measured a hair under its size now and then, and its words changed size.)
		const float W = FMath::RoundToFloat(Rect.Right - Rect.Left);
		const float H = FMath::RoundToFloat(Rect.Bottom - Rect.Top);
		const float B = EaseOut(Blend);
		const FGeometry Card = MakeSkewed(Design, Rect.Left, Rect.Top - 10.0f * B, W, H, -0.12f, (1.0f + 0.02f * B) * (bPressed ? 0.97f : 1.0f));
		const float Fade = Alpha * (bDisabled ? 0.5f : 1.0f);
		const CP::FPainter P{Card, Elements, Layer, Fade};
		const CP::FPainter Up = CP::HudAbove(P, 1);
		// (The words over every picture: the card is drawn many layers deep.)
		const CP::FPainter Top = CP::HudAbove(P, 80);
		FLinearColor Deep = Accent * (0.18f + 0.22f * B);
		Deep.A = 0.97f;
		P.Box(14.0f, 16.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		CP::HudPoly(P, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
			CP::MakeFill(Deep, FLinearColor(0.008f, 0.01f, 0.025f, 0.97f)));
		// Speed streaks leaning with it, brighter once chosen.
		for (int32 Band = 0; Band < 3; ++Band)
		{
			Up.Box(W * 0.56f + Band * 52.0f, 0.0f, 20.0f - Band * 5.0f, H, WithAlpha(Accent, 0.05f + 0.1f * B));
		}
		CP::HudPoly(Up, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, 6.0), FVector2D(0.0, 6.0)},
			CP::MakeFill(FMath::Lerp(Accent, Paper, 0.35f), Accent));
		Up.Box(0.0f, H - 10.0f, W, 10.0f, Accent);
		Up.Outline(0.0f, 0.0f, W, H, WithAlpha(Paper, 0.1f), 1.0f);

		// The emblem, toward the right.
		float Unit = FMath::Min(H * 0.36f, 96.0f);
		// A narrow tile keeps its words wide: its emblem sits faintly behind them, low on the right.
		const bool bNarrow = W < 440.0f;
		FVector2D At(W - Unit * 1.25f, bNarrow ? H * 0.56f : H * 0.42f);
		if (bNarrow)
		{
			// (2026-11-26, the user: the card sat over プロフィール.) Fitted clear of the words: under the name or beside it, above
			// the tagline, whichever leaves it bigger (each sign's reach round At, in Units: left, right, up, down).
			const FVector4f Reach = Kind == TEXT("profile") ? FVector4f(-0.87f, 1.07f, -0.45f, 0.55f)
				: Kind == TEXT("record") ? FVector4f(-0.92f, 0.68f, -0.62f, 0.72f)
				: Kind == TEXT("ranking") ? FVector4f(-0.86f, 0.84f, -0.62f, 0.64f)
				: Kind == TEXT("linecheck") ? FVector4f(-0.82f, 1.32f, -0.62f, 0.62f) : FVector4f(-1.0f, 1.0f, -1.0f, 1.0f);
			const float SpanX = Reach.Y - Reach.X, SpanY = Reach.W - Reach.Z;
			const float FitW = W - 70.0f;
			const float BigS = CP::HudFit(Big, H >= 240.0f ? 52.0f : 40.0f, FitW, TEXT("BlackItalic"));
			const float NameS = CP::HudFit(Name, H >= 240.0f ? 30.0f : 26.0f, FitW);
			const float NameTop = 30.0f + BigS * 1.25f;
			const float NameBottom = NameTop + NameS * 1.3f;
			const float NameRight = 36.0f + CP::HudMeasure(Name, NameS);
			const float LineS = H >= 150.0f ? (UChaosImpactMenuWidget::IsPhoneBuild() ? 23.0f : 18.0f) : 0.0f;
			const float Lower = (LineS > 0.0f ? H - 26.0f - LineS * 1.3f : H - 14.0f) - 6.0f;
			const float Right = W - 26.0f;
			const FVector2D Tries[] = {FVector2D(W * 0.5f, NameBottom + 4.0f), FVector2D(FMath::Max(W * 0.5f, NameRight + 12.0f), NameTop - 4.0f)};
			float Best = -1.0f;
			FVector2D BestAt = At;
			for (const FVector2D& Try : Tries)
			{
				const float BoxW = Right - static_cast<float>(Try.X), BoxH = Lower - static_cast<float>(Try.Y);
				if (BoxW <= 0.0f || BoxH <= 0.0f)
				{
					continue;
				}
				const float Fitted = FMath::Min(Unit, FMath::Min(BoxW / SpanX, BoxH / SpanY));
				if (Fitted > Best)
				{
					Best = Fitted;
					BestAt = FVector2D((static_cast<float>(Try.X) + Right) * 0.5f - Fitted * (Reach.X + Reach.Y) * 0.5f,
						(static_cast<float>(Try.Y) + Lower) * 0.5f - Fitted * (Reach.Z + Reach.W) * 0.5f);
				}
			}
			if (Best >= Unit * 0.4f)
			{
				Unit = Best;
				At = BestAt;
			}
		}
		const FLinearColor Mark = WithAlpha(FMath::Lerp(Accent, Paper, 0.35f), bNarrow ? 0.18f + 0.22f * B : 0.35f + 0.55f * B);
		const CP::FPainter Icon = CP::HudAbove(P, 2);
		const float Spin = Time * (0.4f + 0.8f * B);
		if (Kind == TEXT("random"))
		{
			Icon.Disc(At, Unit * 0.28f, Mark);
			for (int32 Seat = 0; Seat < 8; ++Seat)
			{
				const float Angle = Spin + Seat * UE_TWO_PI / 8.0f;
				Icon.Disc(At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Unit * 0.78f, Unit * 0.12f, Mark);
			}
		}
		else if (Kind == TEXT("duel"))
		{
			const float Bob = FMath::Sin(Time * 4.0f) * 4.0f * B;
			Icon.Disc(At + FVector2D(-Unit * 0.62f, Bob), Unit * 0.34f, Mark);
			Icon.Disc(At + FVector2D(Unit * 0.62f, -Bob), Unit * 0.34f, Mark);
			Icon.Line(At + FVector2D(-Unit * 0.14f, -Unit * 0.42f), At + FVector2D(Unit * 0.1f, -Unit * 0.02f), Mark, 6.0f);
			Icon.Line(At + FVector2D(Unit * 0.1f, -Unit * 0.02f), At + FVector2D(-Unit * 0.1f, Unit * 0.06f), Mark, 6.0f);
			Icon.Line(At + FVector2D(-Unit * 0.1f, Unit * 0.06f), At + FVector2D(Unit * 0.14f, Unit * 0.46f), Mark, 6.0f);
		}
		else if (Kind == TEXT("tourney"))
		{
			// Four leaves to one: the bracket, its winner's line lit.
			const float L = At.X - Unit * 0.9f;
			const float M = At.X - Unit * 0.2f;
			const float R = At.X + Unit * 0.5f;
			for (int32 Leaf = 0; Leaf < 4; ++Leaf)
			{
				const float Y = At.Y - Unit * 0.75f + Leaf * Unit * 0.5f;
				Icon.Line(FVector2D(L, Y), FVector2D(M, Y), Mark, 4.0f);
			}
			for (int32 Pair = 0; Pair < 2; ++Pair)
			{
				const float Y0 = At.Y - Unit * 0.75f + Pair * Unit;
				Icon.Line(FVector2D(M, Y0), FVector2D(M, Y0 + Unit * 0.5f), Mark, 4.0f);
				Icon.Line(FVector2D(M, Y0 + Unit * 0.25f), FVector2D(R, Y0 + Unit * 0.25f), Mark, 4.0f);
			}
			Icon.Line(FVector2D(R, At.Y - Unit * 0.5f), FVector2D(R, At.Y + Unit * 0.5f), Mark, 4.0f);
			Icon.Line(FVector2D(R, At.Y), FVector2D(R + Unit * 0.5f, At.Y), WithAlpha(Gold, 0.5f + 0.5f * B), 5.0f);
			Icon.Disc(FVector2D(R + Unit * 0.62f, At.Y), Unit * 0.16f, WithAlpha(Gold, 0.5f + 0.5f * B));
		}
		else if (Kind == TEXT("private"))
		{
			// A key.
			Icon.Ring(At + FVector2D(-Unit * 0.5f, 0.0), Unit * 0.34f, Mark, 8.0f, 40);
			Icon.Line(At + FVector2D(-Unit * 0.16f, 0.0), At + FVector2D(Unit * 0.9f, 0.0), Mark, 9.0f);
			Icon.Line(At + FVector2D(Unit * 0.58f, 0.0), At + FVector2D(Unit * 0.58f, Unit * 0.3f), Mark, 8.0f);
			Icon.Line(At + FVector2D(Unit * 0.82f, 0.0), At + FVector2D(Unit * 0.82f, Unit * 0.22f), Mark, 8.0f);
		}
		else if (Kind == TEXT("record"))
		{
			// Rising bars and the line over them.
			for (int32 Bar = 0; Bar < 4; ++Bar)
			{
				const float BarH = Unit * (0.4f + Bar * 0.3f) * (0.85f + 0.15f * FMath::Sin(Time * 3.0f + Bar) * B);
				CP::RoundedBox(Icon, At.X - Unit * 0.9f + Bar * Unit * 0.48f, At.Y + Unit * 0.7f - BarH, Unit * 0.3f, BarH, 3.0f, Mark);
			}
		}
		else if (Kind == TEXT("profile"))
		{
			// The player's own card, small.
			const FVector2D Mid = At + FVector2D(Unit * 0.1f, Unit * 0.05f);
			ChaosImpactProfileCard::Paint(CP::FPainter{Icon.Geometry, Icon.Elements, Icon.Layer, Icon.Alpha * FMath::Clamp(Mark.A * 1.4f, 0.35f, 1.0f)},
				FBox2D(Mid - FVector2D(Unit * 0.95f, Unit * 0.48f), Mid + FVector2D(Unit * 0.95f, Unit * 0.48f)), ChaosImpactProfileCard::MakeOwn(FString()), Time);
		}
		else if (Kind == TEXT("gallery"))
		{
			// Three cards fanned out, the front one turning a little, each its own colours.
			const FLinearColor Fan[3] = {WithAlpha(FLinearColor(0.3f, 0.75f, 1.0f, 1.0f), Mark.A), WithAlpha(Gold, Mark.A), WithAlpha(FLinearColor(1.0f, 0.42f, 0.72f, 1.0f), Mark.A)};
			for (int32 Leaf = 0; Leaf < 3; ++Leaf)
			{
				const float Angle = (Leaf - 1) * 0.32f + (Leaf == 2 ? FMath::Sin(Time * 2.0f) * 0.06f * B : 0.0f);
				const FVector2D Centre = At + FVector2D((Leaf - 1) * Unit * 0.42f, (Leaf == 1 ? -Unit * 0.08f : 0.0f));
				const FVector2D Across(FMath::Cos(Angle) * Unit * 0.36f, FMath::Sin(Angle) * Unit * 0.36f);
				const FVector2D Along(-FMath::Sin(Angle) * Unit * 0.5f, FMath::Cos(Angle) * Unit * 0.5f);
				CP::HudPoly(Icon, {Centre - Across - Along, Centre + Across - Along, Centre + Across + Along, Centre - Across + Along},
					CP::MakeFill(Fan[Leaf], Fan[Leaf] * 0.7f));
			}
			Icon.Disc(At + FVector2D(Unit * 0.42f, Unit * 0.1f), Unit * 0.12f, WithAlpha(Paper, Mark.A));
		}
		else if (Kind == TEXT("ranking"))
		{
			// The podium: 2nd, 1st, 3rd, a crown over the middle.
			const float Heights[] = {0.55f, 0.85f, 0.4f};
			const int32 Order[] = {1, 0, 2};
			for (int32 Step = 0; Step < 3; ++Step)
			{
				const float BarH = Unit * Heights[Order[Step] == 0 ? 1 : Order[Step] == 1 ? 0 : 2] * (0.9f + 0.1f * FMath::Sin(Time * 3.0f + Step) * B);
				CP::RoundedBox(Icon, At.X - Unit * 0.84f + Step * Unit * 0.58f, At.Y + Unit * 0.62f - BarH, Unit * 0.5f, BarH, 3.0f, Mark);
			}
			const FVector2D Crown(At.X - Unit * 0.84f + Unit * 0.58f + Unit * 0.25f, At.Y + Unit * 0.62f - Unit * 0.85f - Unit * 0.32f);
			CP::HudPoly(Icon, {Crown + FVector2D(-Unit * 0.26f, Unit * 0.14f), Crown + FVector2D(-Unit * 0.3f, -Unit * 0.16f),
				Crown + FVector2D(-Unit * 0.1f, 0.0f), Crown + FVector2D(0.0f, -Unit * 0.22f), Crown + FVector2D(Unit * 0.1f, 0.0f),
				Crown + FVector2D(Unit * 0.3f, -Unit * 0.16f), Crown + FVector2D(Unit * 0.26f, Unit * 0.14f)},
				CP::SolidFill(WithAlpha(Gold, Mark.A)));
		}
		else if (Kind == TEXT("linecheck"))
		{
			// Signal bars, and waves going out from them.
			for (int32 Bar = 0; Bar < 4; ++Bar)
			{
				const float BarH = Unit * (0.3f + Bar * 0.25f);
				CP::RoundedBox(Icon, At.X - Unit * 0.8f + Bar * Unit * 0.42f, At.Y + Unit * 0.6f - BarH, Unit * 0.26f, BarH, 3.0f, Mark);
			}
			const float Wave = FMath::Frac(Time * 0.9f);
			Icon.Arc(At + FVector2D(Unit * 0.7f, -Unit * 0.3f), Unit * (0.2f + 0.4f * Wave), -60.0f, 60.0f, WithAlpha(Mark, Mark.A * (1.0f - Wave)), 4.0f);
		}

		// Its name, big in English, then in Japanese, then what it does.
		const float TextW = bNarrow ? W - 70.0f : W - Unit * 2.4f - 30.0f;
		const float BigSize = CP::HudFit(Big, H >= 240.0f ? 52.0f : 40.0f, TextW, TEXT("BlackItalic"));
		CP::HudText3D(Top, Big, 34.0f, 22.0f, BigSize, FMath::Lerp(WithAlpha(Paper, 0.85f), Paper, B), CP::ETextAlign::Left, TEXT("BlackItalic"), 3.0f);
		const float NameSize = CP::HudFit(Name, H >= 240.0f ? 30.0f : 26.0f, TextW);
		Top.Text(Name, 36.0f, 30.0f + BigSize * 1.25f, NameSize, Paper, CP::ETextAlign::Left, TEXT("Black"));
		const FString Line = Kind == TEXT("random") ? TEXT("最大8人・3分。ルールは3種から抽選・CPUなし")
			: Kind == TEXT("duel") ? (bDisabled ? TEXT("1v1は1人で参加してください") : TEXT("1対1・2本先取のデュエル"))
			: Kind == TEXT("tourney") ? TEXT("大会にエントリー・大会をひらく")
			: Kind == TEXT("private") ? TEXT("あいことばで友だちと部屋をつくる・入る")
			: Kind == TEXT("record") ? TEXT("これまでの成績")
			: Kind == TEXT("ranking") ? TEXT("ランダムマッチのレート順")
			: Kind == TEXT("linecheck") ? TEXT("中継サーバーまでの回線をはかる")
			: Kind == TEXT("gallery") ? TEXT("カラーを投稿・みんなの作品を保存")
			: Kind == TEXT("profile") ? TEXT("相手に見えるカードを編集") : TEXT("");
		if (!Line.IsEmpty() && H >= 150.0f)
		{
			// (スマホ版: bigger, to read on a phone; fitted to the tile.)
			const float LineSize = CP::HudFit(Line, UChaosImpactMenuWidget::IsPhoneBuild() ? 23.0f : 18.0f, W - 60.0f, TEXT("Bold"));
			Top.Text(Line, 37.0f, H - 26.0f - LineSize * 1.3f, LineSize, WithAlpha(Paper, 0.6f + 0.3f * B), CP::ETextAlign::Left, TEXT("Bold"));
		}
		if (B > 0.01f)
		{
			CP::HudAbove(P, 4).Outline(-6.0f, -6.0f, W + 12.0f, H + 12.0f, WithAlpha(Paper, B * (0.6f + 0.3f * FMath::Sin(Time * 5.0f))), 3.0f);
		}
	}

	/**
	 * The online menu's bottom row (戻る, カラーエディット, 回線チェック, なまえ), as the title menu's タイトルへ: a slim leaning bar,
	 * its colour down the left edge, filling white once chosen (戻る with its arrow).
	 */
	void PaintOnlineBar(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const FSlateRect& Rect,
		const FString& Kind, const FString& Name, const FLinearColor& Accent, const float Blend, const bool bPressed, const float Alpha)
	{
		namespace CP = ChaosImpactPaint;
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const float B = EaseOut(Blend);
		const FGeometry Bar = MakeSkewed(Design, Rect.Left + 10.0f * B, Rect.Top, W, H, -0.12f, bPressed ? 0.96f : 1.0f);
		const CP::FPainter P{Bar, Elements, Layer, Alpha};
		P.Box(8.0f, 9.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(P, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
			CP::MakeFill(FLinearColor(0.05f, 0.07f, 0.12f, 0.97f), FLinearColor(0.012f, 0.016f, 0.03f, 0.97f)));
		CP::HudAbove(P, 1).Box(0.0f, 0.0f, W * B, H, WithAlpha(Paper, 0.95f));
		CP::HudAbove(P, 2).Box(0.0f, 0.0f, 8.0f, H, B > 0.5f ? Ink : Accent);
		const FLinearColor Ink2 = FMath::Lerp(Paper, Ink, B);
		const CP::FPainter Top = CP::HudAbove(P, 3);
		float TextX = 30.0f;
		if (Kind == TEXT("back"))
		{
			const FVector2D Arrow(34.0f, H * 0.5f);
			Top.Line(Arrow + FVector2D(12.0, -12.0), Arrow, Ink2, 5.0f);
			Top.Line(Arrow, Arrow + FVector2D(12.0, 12.0), Ink2, 5.0f);
			TextX = 60.0f;
		}
		const float Size = CP::HudFit(Name, UChaosImpactMenuWidget::IsPhoneBuild() && H >= 80.0f ? 30.0f : 24.0f, W - TextX - 20.0f);
		Top.Text(Name, TextX, (H - Size * 1.38f) * 0.5f, Size, Ink2, CP::ETextAlign::Left, TEXT("Black"));
	}

	void PaintCard(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const FString& Big, const FString& Sub, const FLinearColor& Accent,
		const float Blend, const bool bPressed, const float Alpha, const float Time, const float BigSize,
		const int32 Pips)
	{
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const float B = EaseOut(Blend);
		const FGeometry Card = MakeSkewed(Design, Rect.Left, Rect.Top - 12.0f * B, W, H, -0.14f,
			(1.0f + 0.025f * B) * (bPressed ? 0.97f : 1.0f));
		const FMenuPainter P{Card, Elements, Layer, Alpha};
		FLinearColor Deep = Accent * 0.4f;
		Deep.A = 1.0f;

		P.Box(14.0f, 16.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
		P.Box(0.0f, 0.0f, W, H, FLinearColor(0.02f, 0.027f, 0.047f, 0.97f));
		P.Box(0.0f, 0.0f, W, H, WithAlpha(Deep, 0.25f + 0.75f * B));
		// Vertical bands lean with the card and read as speed streaks once it is selected.
		for (int32 Band = 0; Band < 3; ++Band)
		{
			P.Box(W * 0.52f + Band * 64.0f, 0.0f, 26.0f - Band * 7.0f, H, WithAlpha(Accent, 0.08f + 0.16f * B));
		}
		P.Box(0.0f, 0.0f, W, 6.0f, WithAlpha(Accent, 0.45f + 0.55f * B));
		P.Box(0.0f, H - 14.0f, W, 14.0f, Accent);

		// (Both fit across the card.)
		const float BigFit = ChaosImpactPaint::HudFit(Big, BigSize, W - 80.0f);
		P.Text(Big, 40.0f, H - BigSize * 1.3f - 110.0f + (BigSize - BigFit) * 0.6f, BigFit, WithAlpha(Paper, 0.7f + 0.3f * B),
			ETextAlign::Left, TEXT("Black"), 3.0f * B, Ink);
		P.Text(Sub, 46.0f, H - 84.0f, ChaosImpactPaint::HudFit(Sub, 30.0f, W - 92.0f), WithAlpha(Paper, 0.55f + 0.45f * B));
		for (int32 Pip = 0; Pip < Pips; ++Pip)
		{
			P.Box(W - 34.0f - (Pips - Pip) * 26.0f, 30.0f, 16.0f, 34.0f, WithAlpha(Paper, 0.5f + 0.5f * B));
		}
		if (B > 0.01f)
		{
			P.Outline(-7.0f, -7.0f, W + 14.0f, H + 14.0f,
				WithAlpha(Paper, B * (0.7f + 0.3f * FMath::Sin(Time * 5.0f))), 4.0f);
		}
	}

	/**
	 * Stage select: a card like PaintCard's with an in-game picture of the stage across its top and the stage's
	 * number below. The picture stays upright over the leaning card, lit up when the card is selected.
	 */
	/**
	 * Stage select's places (2026-12-01): the large picture, the small cards three to a row (up to twelve), the button
	 * that chooses, the way back.
	 */
	namespace StageSelectLayout
	{
		constexpr int32 Columns = 3;
		FSlateRect Preview(const bool bUpright) { return bUpright ? FSlateRect(60.0f, 236.0f, 840.0f, 675.0f) : FSlateRect(110.0f, 186.0f, 1010.0f, 716.0f); }
		FSlateRect Thumb(const int32 Index, const bool bUpright)
		{
			if (bUpright)
			{
				const float Left = 60.0f + (Index % Columns) * 265.0f;
				const float Top = 700.0f + (Index / Columns) * 188.0f;
				return FSlateRect(Left, Top, Left + 250.0f, Top + 176.0f);
			}
			const float Left = 1040.0f + (Index % Columns) * 154.0f;
			const float Top = 186.0f + (Index / Columns) * 108.0f;
			return FSlateRect(Left, Top, Left + 142.0f, Top + 100.0f);
		}
		FSlateRect Confirm(const bool bUpright) { return bUpright ? FSlateRect(400.0f, 1500.0f, 840.0f, 1564.0f) : FSlateRect(1040.0f, 636.0f, 1490.0f, 716.0f); }
		FSlateRect Back(const bool bUpright) { return bUpright ? FSlateRect(60.0f, 1500.0f, 380.0f, 1564.0f) : FSlateRect(146.0f, 736.0f, 470.0f, 800.0f); }
		FSlateRect Bar(const bool bUpright) { return bUpright ? FSlateRect(0.0f, 0.0f, 0.0f, 0.0f) : FSlateRect(500.0f, 736.0f, 1490.0f, 800.0f); }
	}

	void PaintStageShotCard(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const FSlateBrush& Shot, const FString& Big, const FString& Sub, const FLinearColor& Accent,
		const float Blend, const bool bPressed, const float Alpha, const float Time)
	{
		// The card itself: background, streaks, accent bars and the selection outline, without its text.
		PaintCard(Design, Elements, Layer, Rect, FString(), FString(), Accent, Blend, bPressed, Alpha, Time, 0.0f, 0);
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const float B = EaseOut(Blend);
		const bool bCompact = H < 320.0f;
		// (Four to a row: too narrow for the picture beside the words. The picture across the top, the words under it.)
		const bool bNarrow = bCompact && W < 400.0f;
		const FGeometry Card = MakeSkewed(Design, Rect.Left, Rect.Top - 12.0f * B, W, H, -0.14f,
			(1.0f + 0.025f * B) * (bPressed ? 0.97f : 1.0f));
		const FMenuPainter Words{Card, Elements, Layer + 2, Alpha};
		if (bNarrow)
		{
			Words.Text(Sub, 26.0f, H - 76.0f, ChaosImpactPaint::HudFit(Sub, 27.0f, W - 56.0f, TEXT("Black")),
				WithAlpha(Paper, 0.7f + 0.3f * B), ETextAlign::Left, TEXT("Black"), 3.0f * B, Ink);
			Words.Text(Big, 28.0f, H - 38.0f, ChaosImpactPaint::HudFit(Big, 16.0f, W - 60.0f), WithAlpha(Paper, 0.5f + 0.4f * B));
		}
		else
		{
			Words.Text(Big, bCompact ? 28.0f : 40.0f, bCompact ? H - 150.0f : H - 184.0f, bCompact ? 40.0f : 60.0f,
				WithAlpha(Paper, 0.7f + 0.3f * B), ETextAlign::Left, TEXT("Black"), 3.0f * B, Ink);
			Words.Text(Sub, bCompact ? 32.0f : 46.0f, bCompact ? H - 74.0f : H - 96.0f, bCompact ? 26.0f : 30.0f,
				WithAlpha(Paper, 0.55f + 0.45f * B));
		}

		// 16:9 preview: across the top on tall cards (and narrow ones), or on the right half on compact two-row cards.
		const float ShotW = bNarrow ? W - 64.0f : bCompact ? 224.0f : W - 80.0f;
		const float ShotH = ShotW * 9.0f / 16.0f;
		const float LocalTop = bNarrow ? 16.0f : bCompact ? (H - ShotH) * 0.5f : 26.0f;
		const float ShotY = Rect.Top + LocalTop - 12.0f * B;
		const float Lean = 0.14f * (H * 0.5f - (LocalTop + ShotH * 0.5f));
		const float ShotX = (bNarrow ? Rect.Left + 32.0f : bCompact ? Rect.Right - ShotW - 24.0f : Rect.Left + 40.0f) + Lean;
		const FMenuPainter Frame{Design, Elements, Layer + 1, Alpha};
		Frame.Box(ShotX + 8.0f, ShotY + 10.0f, ShotW, ShotH, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		const float Light = 0.5f + 0.5f * B;
		FSlateDrawElement::MakeBox(Elements, Layer + 1,
			Design.ToPaintGeometry(FVector2f(ShotW, ShotH), FSlateLayoutTransform(FVector2f(ShotX, ShotY))),
			&Shot, ESlateDrawEffect::None, FLinearColor(Light, Light, Light, Alpha));
		const FMenuPainter Edge{Design, Elements, Layer + 2, Alpha};
		Edge.Outline(ShotX, ShotY, ShotW, ShotH, WithAlpha(B > 0.01f ? Paper : Accent, 0.5f + 0.5f * B), 3.0f);
	}

	/**
	 * Stage select: a small top-down sketch of the stage over the upper part of its card (see PaintCard).
	 * Used while the stage has no picture in Content/UI/StageSelect.
	 * 0 is the square arena (AChaosImpactVersusStage), 1 the terraced harbour (AChaosImpactSplashStage, layout units).
	 */
	void PaintStageMap(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const int32 StageIndex, const float Blend, const float Alpha)
	{
		const float B = EaseOut(Blend);
		const float CardH = Rect.Bottom - Rect.Top;
		const bool bCompact = CardH < 320.0f;
		const float Half = bCompact ? 82.0f : 112.0f;
		// Follows the card's lean at this height and its lift when selected.
		const FVector2D Center(bCompact ? Rect.Right - 114.0f : (Rect.Left + Rect.Right) * 0.5f + 12.0f,
			bCompact ? (Rect.Top + Rect.Bottom) * 0.5f - 12.0f * B : Rect.Top + 150.0f - 12.0f * B);
		const FMenuPainter P{Design, Elements, Layer, Alpha};
		const float MaxExtent = (StageIndex == 1 || StageIndex == 3) ? 3400.0f
			: (StageIndex == 2 || StageIndex == 5) ? 3500.0f
			: StageIndex == 4 ? 3300.0f : 3000.0f;
		const float S = Half / MaxExtent;
		// World X is up the map and world Y to the right.
		const auto ToMap = [&Center, S](const float X, const float Y) { return Center + FVector2D(Y, -X) * S; };
		const auto Block = [&P, &ToMap, S](const float X, const float Y, const float SizeX, const float SizeY, const FLinearColor& Color)
		{
			const FVector2D TopLeft = ToMap(X + SizeX * 0.5f, Y - SizeY * 0.5f);
			P.Box(TopLeft.X, TopLeft.Y, SizeY * S, SizeX * S, Color);
		};
		const FLinearColor Ground(0.1f, 0.13f, 0.21f, 0.96f);
		const FLinearColor Edge = WithAlpha(Paper, 0.55f + 0.4f * B);
		P.Box(Center.X - Half - 16.0f, Center.Y - Half - 16.0f, Half * 2.0f + 32.0f, Half * 2.0f + 32.0f,
			FLinearColor(0.0f, 0.0f, 0.0f, 0.35f));

		if (StageIndex == 2)
		{
			// Sky temple: nine islands on bridges; the altar in the middle, a seal on each side island, a portal gate on
			// each corner island (the two pairs in their colours).
			const auto Disc = [&](const float X, const float Y, const float Radius, const FLinearColor& Color)
			{
				constexpr int32 Strips = 14;
				for (int32 Strip = 0; Strip < Strips; ++Strip)
				{
					const float Middle = -Radius + (Strip + 0.5f) * 2.0f * Radius / Strips;
					Block(X + Middle, Y, 2.0f * Radius / Strips, 2.0f * FMath::Sqrt(FMath::Max(0.0f, Radius * Radius - Middle * Middle)), Color);
				}
			};
			const FVector2D Sides[] = {{2700.0f, 0.0f}, {0.0f, 2700.0f}, {-2700.0f, 0.0f}, {0.0f, -2700.0f}};
			const FVector2D Corners[] = {{2350.0f, 2350.0f}, {-2350.0f, 2350.0f}, {-2350.0f, -2350.0f}, {2350.0f, -2350.0f}};
			for (int32 Index = 0; Index < 4; ++Index)
			{
				P.Line(ToMap(0.0f, 0.0f), ToMap(Sides[Index].X, Sides[Index].Y), Ground, 700.0f * S);
				P.Line(ToMap(Sides[Index].X, Sides[Index].Y), ToMap(Corners[Index].X, Corners[Index].Y), Ground, 420.0f * S);
				P.Line(ToMap(Sides[(Index + 1) % 4].X, Sides[(Index + 1) % 4].Y), ToMap(Corners[Index].X, Corners[Index].Y), Ground, 420.0f * S);
			}
			Disc(0.0f, 0.0f, 1550.0f, Ground);
			for (int32 Index = 0; Index < 4; ++Index)
			{
				Disc(Sides[Index].X, Sides[Index].Y, 800.0f, Ground);
				Disc(Corners[Index].X, Corners[Index].Y, 620.0f, Ground);
				Disc(Sides[Index].X, Sides[Index].Y, 380.0f, WithAlpha(Ice, 0.75f));
				const FVector2D Facing = -Corners[Index].GetSafeNormal();
				const FVector2D Gate = Corners[Index] - Facing * 200.0f;
				const FVector2D Across(-Facing.Y, Facing.X);
				P.Line(ToMap(Gate.X - Across.X * 290.0f, Gate.Y - Across.Y * 290.0f), ToMap(Gate.X + Across.X * 290.0f, Gate.Y + Across.Y * 290.0f),
					Index % 2 ? Fire : Ice, 4.0f);
			}
			Disc(0.0f, 0.0f, 700.0f, WithAlpha(Gold, 0.85f));
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const float Angle = FMath::DegreesToRadians(22.5f + Index * 45.0f);
				Block(FMath::Cos(Angle) * 1200.0f, FMath::Sin(Angle) * 1200.0f, 180.0f, 180.0f, Paper);
			}
			return;
		}
		if (StageIndex == 3)
		{
			// Stage 4: Neon Cyber Highway Junction (octagonal asphalt + 4 overpasses + central holo court + 4 pulse gates).
			constexpr float Reach = 3400.0f;
			constexpr float Bevel = 5200.0f;
			for (int32 Strip = 0; Strip < 34; ++Strip)
			{
				const float X = -Reach + 100.0f + Strip * 200.0f;
				Block(X, 0.0f, 200.0f, 2.0f * FMath::Min(Reach, Bevel - FMath::Abs(X)), Ground);
			}
			Block(0.0f, 0.0f, 1520.0f, 1520.0f, WithAlpha(Ice, 0.45f));
			P.Ring(Center, 520.0f * S, Ice, 2.5f, 28);
			P.Ring(Center, 240.0f * S, Gold, 2.5f, 20);
			for (int32 Quarter = 0; Quarter < 4; ++Quarter)
			{
				const FLinearColor Neon = PlayerAccents[Quarter];
				const bool bSide = Quarter % 2 == 1;
				FVector2D Overpass(2950.0f, 0.0f);
				FVector2D Gate(1160.0f, 1160.0f);
				FVector2D Bank(1620.0f, 1620.0f);
				for (int32 Turn = 0; Turn < Quarter; ++Turn)
				{
					Overpass = FVector2D(-Overpass.Y, Overpass.X);
					Gate = FVector2D(-Gate.Y, Gate.X);
					Bank = FVector2D(-Bank.Y, Bank.X);
				}
				Block(Overpass.X, Overpass.Y, bSide ? 2500.0f : 860.0f, bSide ? 860.0f : 2500.0f, WithAlpha(Neon, 0.7f));
				const FVector2D Tangent = FVector2D(-Gate.Y, Gate.X).GetSafeNormal() * 300.0f;
				P.Line(ToMap(Gate.X - Tangent.X, Gate.Y - Tangent.Y), ToMap(Gate.X + Tangent.X, Gate.Y + Tangent.Y),
					Quarter % 2 == 0 ? Ice : Gold, 3.5f);
				P.Line(ToMap(Bank.X - Tangent.X, Bank.Y - Tangent.Y), ToMap(Bank.X + Tangent.X, Bank.Y + Tangent.Y), Paper, 3.0f);
			}
			return;
		}
		if (StageIndex == 4)
		{
			// Stage 5: Frozen Yukimi Sanctuary & Ice Pond (outer wooden veranda + central ice pond + 4 Taiko bridges).
			constexpr float Reach = 3300.0f;
			constexpr float Bevel = 5000.0f;
			for (int32 Strip = 0; Strip < 33; ++Strip)
			{
				const float X = -Reach + 100.0f + Strip * 200.0f;
				Block(X, 0.0f, 200.0f, 2.0f * FMath::Min(Reach, Bevel - FMath::Abs(X)), FLinearColor(0.26f, 0.17f, 0.12f, 0.96f));
			}
			Block(0.0f, 0.0f, 3500.0f, 3500.0f, FLinearColor(0.28f, 0.62f, 0.88f, 0.88f));
			P.Ring(Center, 470.0f * S, Paper, 3.0f, 24);
			P.Ring(Center, 220.0f * S, Gold, 2.5f, 20);
			for (int32 Quarter = 0; Quarter < 4; ++Quarter)
			{
				const bool bSide = Quarter % 2 == 1;
				FVector2D Bridge(1560.0f, 0.0f);
				FVector2D Pillar(1020.0f, 1020.0f);
				for (int32 Turn = 0; Turn < Quarter; ++Turn)
				{
					Bridge = FVector2D(-Bridge.Y, Bridge.X);
					Pillar = FVector2D(-Pillar.Y, Pillar.X);
				}
				Block(Bridge.X, Bridge.Y, bSide ? 460.0f : 620.0f, bSide ? 620.0f : 460.0f, Fire);
				Block(Pillar.X, Pillar.Y, 220.0f, 220.0f, Paper);
			}
			return;
		}
		if (StageIndex == 5)
		{
			// Stage 6: Molten Core Foundry (central circular core + 4 thermal vents + 4 bays + 4 corner chambers).
			const auto Disc = [&](const float X, const float Y, const float Radius, const FLinearColor& Color)
			{
				constexpr int32 Strips = 12;
				for (int32 Strip = 0; Strip < Strips; ++Strip)
				{
					const float Middle = -Radius + (Strip + 0.5f) * 2.0f * Radius / Strips;
					Block(X + Middle, Y, 2.0f * Radius / Strips, 2.0f * FMath::Sqrt(FMath::Max(0.0f, Radius * Radius - Middle * Middle)), Color);
				}
			};
			const FVector2D Bays[] = {{2600.0f, 0.0f}, {0.0f, 2600.0f}, {-2600.0f, 0.0f}, {0.0f, -2600.0f}};
			const FVector2D Corners[] = {{2450.0f, 2450.0f}, {-2450.0f, 2450.0f}, {-2450.0f, -2450.0f}, {2450.0f, -2450.0f}};
			const FVector2D Vents[] = {{920.0f, 0.0f}, {0.0f, 920.0f}, {-920.0f, 0.0f}, {0.0f, -920.0f}};
			for (int32 Index = 0; Index < 4; ++Index)
			{
				P.Line(ToMap(0.0f, 0.0f), ToMap(Bays[Index].X, Bays[Index].Y), Ground, 620.0f * S);
				P.Line(ToMap(0.0f, 0.0f), ToMap(Corners[Index].X, Corners[Index].Y), Ground, 360.0f * S);
				P.Line(ToMap(Bays[Index].X, Bays[Index].Y), ToMap(Corners[Index].X, Corners[Index].Y), Ground, 420.0f * S);
				P.Line(ToMap(Bays[(Index + 1) % 4].X, Bays[(Index + 1) % 4].Y), ToMap(Corners[Index].X, Corners[Index].Y), Ground, 420.0f * S);
			}
			Disc(0.0f, 0.0f, 1520.0f, Ground);
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const bool bSide = Index % 2 == 1;
				Block(Bays[Index].X, Bays[Index].Y, bSide ? 1700.0f : 1260.0f, bSide ? 1260.0f : 1700.0f, Ground);
				Block(Bays[Index].X, Bays[Index].Y, bSide ? 540.0f : 230.0f, bSide ? 230.0f : 540.0f, Paper);
				Disc(Corners[Index].X, Corners[Index].Y, 640.0f, Ground);
				Disc(Corners[Index].X, Corners[Index].Y, 300.0f, WithAlpha(Ice, 0.65f));
				Disc(Vents[Index].X, Vents[Index].Y, 330.0f, WithAlpha(Fire, 0.85f));
			}
			Disc(0.0f, 0.0f, 460.0f, WithAlpha(Gold, 0.9f));
			return;
		}
		if (StageIndex != 1)
		{
			// Square arena: a low centre deck, bank walls round it, pillars, L-shelters and low cover.
			Block(0.0f, 0.0f, 6000.0f, 6000.0f, Ground);
			P.Outline(Center.X - Half, Center.Y - Half, Half * 2.0f, Half * 2.0f, Edge, 3.0f);
			Block(0.0f, 0.0f, 1000.0f, 1000.0f, WithAlpha(Gold, 0.85f));
			for (const float Sign : {1.0f, -1.0f})
			{
				Block(Sign * 620.0f, 0.0f, 240.0f, 500.0f, WithAlpha(Gold, 0.5f));
				Block(0.0f, Sign * 620.0f, 500.0f, 240.0f, WithAlpha(Gold, 0.5f));
				Block(Sign * 1750.0f, 0.0f, 240.0f, 240.0f, Paper);
				Block(0.0f, Sign * 1750.0f, 240.0f, 240.0f, Paper);
			}
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const float SX = Side == 0 || Side == 3 ? 1.0f : -1.0f;
				const float SY = Side < 2 ? 1.0f : -1.0f;
				Block(SX * 1830.0f, SY * 1550.0f, 620.0f, 60.0f, Ice);
				Block(SX * 1550.0f, SY * 1830.0f, 60.0f, 620.0f, Ice);
				const FVector2D Along = FVector2D(-SY, SX).GetSafeNormal() * 310.0f;
				P.Line(ToMap(SX * 1080.0f - Along.X, SY * 1080.0f - Along.Y), ToMap(SX * 1080.0f + Along.X, SY * 1080.0f + Along.Y),
					Fire, 3.0f);
			}
			Block(2300.0f, -750.0f, 380.0f, 80.0f, Muted);
			Block(-2300.0f, 750.0f, 380.0f, 80.0f, Muted);
			Block(750.0f, 2300.0f, 80.0f, 380.0f, Muted);
			Block(-750.0f, -2300.0f, 80.0f, 380.0f, Muted);
			return;
		}

		// Terraced harbour: an octagon (|X|, |Y| <= 3400, |X| + |Y| <= 4900), filled in strips.
		constexpr float Reach = 3400.0f;
		constexpr float Bevel = 4900.0f;
		for (int32 Strip = 0; Strip < 34; ++Strip)
		{
			const float X = -Reach + 100.0f + Strip * 200.0f;
			Block(X, 0.0f, 200.0f, 2.0f * FMath::Min(Reach, Bevel - FMath::Abs(X)), Ground);
		}
		const FVector2D Corners[] = {{Reach, Bevel - Reach}, {Bevel - Reach, Reach}, {Reach - Bevel, Reach}, {-Reach, Bevel - Reach},
			{-Reach, Reach - Bevel}, {Reach - Bevel, -Reach}, {Bevel - Reach, -Reach}, {Reach, Reach - Bevel}};
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector2D& From = Corners[Index];
			const FVector2D& To = Corners[(Index + 1) % 8];
			P.Line(ToMap(From.X, From.Y), ToMap(To.X, To.Y), Edge, 3.0f);
		}
		// Each quarter: a balcony with a high terrace behind it, a container in front and a corner warehouse.
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			const FLinearColor InkColor = PlayerAccents[Quarter];
			FLinearColor Dark = InkColor * 0.45f;
			Dark.A = 1.0f;
			const auto QuarterBlock = [&Block, Quarter](const float X, const float Y, const float SizeX, const float SizeY,
				const FLinearColor& Color)
			{
				FVector2D At(X, Y);
				for (int32 Turn = 0; Turn < Quarter; ++Turn)
				{
					At = FVector2D(-At.Y, At.X);
				}
				const bool bSideways = Quarter % 2 == 1;
				Block(At.X, At.Y, bSideways ? SizeY : SizeX, bSideways ? SizeX : SizeY, Color);
			};
			QuarterBlock(2250.0f, 0.0f, 700.0f, 1900.0f, Dark);
			QuarterBlock(3000.0f, 0.0f, 800.0f, 1300.0f, InkColor);
			QuarterBlock(1500.0f, 0.0f, 240.0f, 560.0f, Paper);
			QuarterBlock(2270.0f, 2270.0f, 420.0f, 420.0f, Muted);
		}
		P.Ring(Center, 430.0f * S, Ice, 3.0f, 32);
		P.Ring(Center, 200.0f * S, WithAlpha(Paper, 0.8f), 2.0f, 24);
	}

	void PaintPadGlyph(const FMenuPainter& P, const float CX, const float CY, const float S,
		const FLinearColor& Accent)
	{
		const auto Part = [&](float X, float Y, float W, float H, const FLinearColor& Color)
		{
			P.Box(CX + X * S, CY + Y * S, W * S, H * S, Color);
		};
		Part(-78.0f, -30.0f, 156.0f, 56.0f, Paper);
		Part(-94.0f, -12.0f, 50.0f, 70.0f, Paper);
		Part(44.0f, -12.0f, 50.0f, 70.0f, Paper);
		Part(-64.0f, -18.0f, 10.0f, 30.0f, Ink);
		Part(-74.0f, -8.0f, 30.0f, 10.0f, Ink);
		Part(46.0f, -22.0f, 12.0f, 12.0f, Accent);
		Part(60.0f, -9.0f, 12.0f, 12.0f, Accent);
		Part(32.0f, -9.0f, 12.0f, 12.0f, Accent);
		Part(46.0f, 4.0f, 12.0f, 12.0f, Accent);
		Part(-28.0f, 6.0f, 18.0f, 18.0f, Ink);
		Part(10.0f, 6.0f, 18.0f, 18.0f, Ink);
	}

	void PaintKeyboardGlyph(const FMenuPainter& P, const float CX, const float CY, const float S,
		const FLinearColor& Accent)
	{
		P.Outline(CX - 96.0f * S, CY - 42.0f * S, 192.0f * S, 84.0f * S, Paper, 6.0f * S);
		for (int32 Row = 0; Row < 2; ++Row)
		{
			for (int32 Key = 0; Key < 7; ++Key)
			{
				P.Box(CX + (-76.0f + Key * 22.0f) * S, CY + (-26.0f + Row * 20.0f) * S,
					16.0f * S, 14.0f * S, Row == 0 && Key == 1 ? Accent : Paper);
			}
		}
		P.Box(CX - 46.0f * S, CY + 16.0f * S, 92.0f * S, 12.0f * S, Paper);
	}

	void PaintJoinSlot(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const int32 PlayerIndex, const bool bRequired, const bool bNext,
		const bool bJoined, const bool bKeyboard, const float JoinAge, const float Time, const float Alpha, const bool bPhone = false)
	{
		const float W = Rect.Right - Rect.Left;
		const float H = Rect.Bottom - Rect.Top;
		const FLinearColor Accent = PlayerAccents[PlayerIndex];
		const FString Label = FString::Printf(TEXT("P%d"), PlayerIndex + 1);
		// Damped spring: the card lands small, overshoots, then settles like a console join.
		const float Pop = bJoined
			? 1.0f - 0.2f * FMath::Exp(-7.5f * JoinAge) * FMath::Cos(19.0f * JoinAge) : 1.0f;
		const FGeometry Card = MakeSkewed(Design, Rect.Left, Rect.Top, W, H, -0.1f, Pop);
		const FMenuPainter P{Card, Elements, Layer, Alpha};
		const FVector2D Center(W * 0.5f, H * 0.53f);

		P.Box(12.0f, 14.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		if (!bRequired)
		{
			P.Box(0.0f, 0.0f, W, H, FLinearColor(0.012f, 0.016f, 0.026f, 0.72f));
			P.Outline(0.0f, 0.0f, W, H, FLinearColor(0.11f, 0.13f, 0.17f, 0.8f), 2.0f);
			P.Text(Label, W * 0.5f, H * 0.5f - 62.0f, 88.0f, FLinearColor(0.13f, 0.15f, 0.2f, 1.0f),
				ETextAlign::Center);
			return;
		}

		P.Box(0.0f, 0.0f, W, H, FLinearColor(0.02f, 0.026f, 0.045f, 0.98f));
		if (bJoined)
		{
			FLinearColor Deep = Accent * 0.5f;
			Deep.A = 1.0f;
			const float Flood = EaseOut(JoinAge / 0.3f);
			P.Box(0.0f, H * (1.0f - Flood), W, H * Flood, Deep);
			for (int32 Band = 0; Band < 3; ++Band)
			{
				P.Box(W * 0.18f + Band * 74.0f, H * (1.0f - Flood), 24.0f - Band * 6.0f, H * Flood,
					WithAlpha(Accent, 0.25f));
			}
			P.Box(0.0f, 0.0f, W, 10.0f, Accent);
			P.Box(0.0f, H - 10.0f, W, 10.0f, Accent);
			P.Outline(0.0f, 0.0f, W, H, Accent, 3.0f);

			const float Drop = -110.0f * FMath::Exp(-9.0f * JoinAge) * FMath::Cos(15.0f * JoinAge);
			P.Text(Label, W * 0.5f, 30.0f + Drop, 100.0f, Paper, ETextAlign::Center, TEXT("Black"), 4.0f, Ink);

			const float GlyphAge = FMath::Max(0.0f, JoinAge - 0.06f);
			const float GlyphScale = 1.0f + 0.9f * FMath::Exp(-13.0f * GlyphAge);
			FMenuPainter Glyph = P;
			Glyph.Alpha = Alpha * FMath::Clamp(GlyphAge / 0.08f, 0.0f, 1.0f);
			if (bKeyboard)
			{
				PaintKeyboardGlyph(Glyph, Center.X, Center.Y, GlyphScale, Accent);
			}
			else if (bPhone)
			{
				// (2026-11-23) A phone held sideways: its body, its screen, the thumbs' two spots.
				const float GW = 150.0f * GlyphScale, GH = 82.0f * GlyphScale;
				Glyph.Box(Center.X - GW * 0.5f, Center.Y - GH * 0.5f, GW, GH, Paper);
				Glyph.Box(Center.X - GW * 0.5f + 12.0f * GlyphScale, Center.Y - GH * 0.5f + 8.0f * GlyphScale, GW - 24.0f * GlyphScale, GH - 16.0f * GlyphScale, Ink);
				Glyph.Box(Center.X - GW * 0.34f, Center.Y - 8.0f * GlyphScale, 22.0f * GlyphScale, 22.0f * GlyphScale, Accent);
				Glyph.Box(Center.X + GW * 0.2f, Center.Y - 14.0f * GlyphScale, 16.0f * GlyphScale, 16.0f * GlyphScale, Accent);
				Glyph.Box(Center.X + GW * 0.2f + 18.0f * GlyphScale, Center.Y + 2.0f * GlyphScale, 16.0f * GlyphScale, 16.0f * GlyphScale, Accent);
			}
			else
			{
				PaintPadGlyph(Glyph, Center.X, Center.Y, GlyphScale, Accent);
			}

			const float TagIn = EaseOut((JoinAge - 0.22f) / 0.25f);
			FMenuPainter Tag = P;
			Tag.Alpha = Alpha * TagIn;
			Tag.Text(bKeyboard ? TEXT("キーボード") : bPhone ? TEXT("スマートフォン") : TEXT("コントローラー"),
				W * 0.5f, H - 136.0f, 26.0f, Paper, ETextAlign::Center);
			Tag.Box(W * 0.5f - 94.0f + (1.0f - TagIn) * 70.0f, H - 84.0f, 188.0f, 48.0f, Paper);
			Tag.Text(TEXT("READY"), W * 0.5f + (1.0f - TagIn) * 70.0f, H - 82.0f, 32.0f, Ink,
				ETextAlign::Center, TEXT("BlackItalic"));

			const float Flash = FMath::Max(0.0f, 1.0f - JoinAge / 0.2f);
			P.Box(-6.0f, -6.0f, W + 12.0f, H + 12.0f, WithAlpha(Paper, 0.9f * Flash));
		}
		else
		{
			const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * 5.0f);
			const FLinearColor Idle(0.2f, 0.24f, 0.32f, 1.0f);
			P.Outline(0.0f, 0.0f, W, H, bNext ? WithAlpha(Accent, 0.45f + 0.55f * Pulse) : Idle,
				bNext ? 5.0f : 2.0f);
			P.Text(Label, W * 0.5f, 30.0f, 100.0f, bNext ? WithAlpha(Accent, 0.9f) : Idle, ETextAlign::Center);
			if (bNext)
			{
				P.Box(8.0f, FMath::Fmod(Time * 240.0f, H - 40.0f) + 20.0f, W - 16.0f, 3.0f, WithAlpha(Accent, 0.35f));
				P.Ring(Center, 48.0f + 7.0f * Pulse, WithAlpha(Accent, 0.85f), 4.0f);
				P.Box(Center.X - 21.0f, Center.Y - 3.0f, 42.0f, 6.0f, Paper);
				P.Box(Center.X - 3.0f, Center.Y - 21.0f, 6.0f, 42.0f, Paper);
				P.Text(TEXT("PRESS ANY BUTTON"), W * 0.5f, H - 96.0f, 22.0f,
					WithAlpha(Paper, 0.5f + 0.5f * Pulse), ETextAlign::Center, TEXT("BoldCondensed"));
			}
			else
			{
				P.Ring(Center, 48.0f, Idle, 3.0f);
			}
		}
	}

	/** Shockwave and sparks drawn unskewed over the slot while a join lands. */
	void PaintJoinBurst(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
		const FSlateRect& Rect, const int32 PlayerIndex, const float JoinAge)
	{
		if (JoinAge < 0.0f || JoinAge >= 0.7f)
		{
			return;
		}
		const float E = EaseOut(JoinAge / 0.7f);
		const FMenuPainter P{Design, Elements, Layer, 1.0f - JoinAge / 0.7f};
		const FLinearColor Accent = PlayerAccents[PlayerIndex];
		const FVector2D Center((Rect.Left + Rect.Right) * 0.5f, (Rect.Top + Rect.Bottom) * 0.5f);
		P.Ring(Center, 90.0f + 360.0f * E, Accent, 2.0f + 10.0f * (1.0f - E), 72);
		P.Ring(Center, 40.0f + 250.0f * E, Paper, 4.0f, 72);
		for (int32 Spark = 0; Spark < 12; ++Spark)
		{
			const float Angle = FMath::DegreesToRadians(Spark * 30.0f + PlayerIndex * 11.0f);
			const FVector2D Direction(FMath::Cos(Angle), FMath::Sin(Angle));
			const float Inner = 130.0f + 300.0f * E;
			P.Line(Center + Direction * Inner, Center + Direction * (Inner + 20.0f + 70.0f * (1.0f - E)),
				Spark % 2 == 0 ? Accent : Paper, 5.0f);
		}
	}

	FSlateRect JoinSlotRect(const int32 PlayerIndex)
	{
		const float Width = 300.0f;
		const float Gap = 36.0f;
		const float X = (1600.0f - (Width * 4.0f + Gap * 3.0f)) * 0.5f + PlayerIndex * (Width + Gap);
		return FSlateRect(X, 212.0f, X + Width, 642.0f);
	}

	FSlateRect PasswordDigitRect(const int32 Index)
	{
		if (IsPortraitCanvas())
		{
			// Upright: across the middle, a thumb's width each.
			const float X = 75.0f + Index * 190.0f;
			return FSlateRect(X, 600.0f, X + 160.0f, 830.0f);
		}
		const float X = 455.0f + Index * 180.0f;
		return FSlateRect(X, 300.0f, X + 150.0f, 510.0f);
	}

	/** スマホ版: every menu (not the title) has a back button at its top left, a tap doing what Esc does. */
	const FBox2D TouchBackRect(FVector2D(14.0, 12.0), FVector2D(164.0, 64.0));

	FVector2D ToDesignPoint(const FGeometry& Geometry, const FVector2D& ScreenPosition)
	{
		const float Scale = DesignScale(Geometry);
		const FVector2D Offset = (Geometry.GetLocalSize() - GMenuCanvas * Scale) * 0.5f;
		return (Geometry.AbsoluteToLocal(ScreenPosition) - Offset) / Scale;
	}
}

void UChaosImpactMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	ForceVolatile(true);
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>();
	}
	if (UCanvasPanel* Canvas = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr)
	{
		// A real text field so user names can be typed with IME (Japanese) input.
		NameInput = WidgetTree->ConstructWidget<UEditableText>(UEditableText::StaticClass(), TEXT("OnlineNameInput"));
		// UUserWidget paints its children before NativePaint, so the menu backdrop would cover this
		// field. It stays invisible and only handles typing/IME; NativePaint draws the text on top.
		NameInput->WidgetStyle.SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.0f)));
		NameInput->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Black"), 44.0f));
		NameInput->SetJustification(ETextJustify::Center);
		NameInput->OnTextCommitted.AddDynamic(this, &UChaosImpactMenuWidget::HandleNameCommitted);
		NameInput->OnTextChanged.AddDynamic(this, &UChaosImpactMenuWidget::HandleNameChanged);
		NameInput->SetVisibility(ESlateVisibility::Collapsed);
		Canvas->AddChildToCanvas(NameInput);
	}

	CharacterSelect = NewObject<UChaosImpactCharacterSelect>(this);
	ColourEdit = NewObject<UChaosImpactColourEdit>(this);
	MyCharaMaker = NewObject<UChaosImpactMyCharaMaker>(this);
	Gallery = NewObject<UChaosImpactGallery>(this);
	RecordBoards = NewObject<UChaosImpactRecordBoards>(this);
	CollectionBoard = NewObject<UChaosImpactCollectionBoard>(this);
	DojoMenu = NewObject<UChaosImpactDojoMenu>(this);
	TourneyEntry = NewObject<UChaosImpactTourneyEntry>(this);
	SettingsScreen = NewObject<UChaosImpactSettingsScreen>(this);

	if (FSlateApplication::IsInitialized() && !JoinInputProcessor.IsValid())
	{
		JoinInputProcessor = MakeShared<FControllerJoinProcessor>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(JoinInputProcessor);
	}

	LogoTexture = FImageUtils::ImportFileAsTexture2D(
		FPaths::Combine(FPaths::ProjectContentDir(), TEXT("UI/TitleLogoTransparent.png")));
	if (LogoTexture)
	{
		LogoBrush.SetResourceObject(LogoTexture);
		LogoBrush.ImageSize = FVector2D(LogoTexture->GetSizeX(), LogoTexture->GetSizeY());
		LogoBrush.DrawAs = ESlateBrushDrawType::Image;
	}
	// (The title's arrival: the logo's white shape and its glow, made from it by Scripts/Title, read as pictures.)
	LogoWhiteTexture = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("UI/TitleLogoWhite.png")));
	LogoGlowTexture = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("UI/TitleLogoGlow.png")));
	for (const TPair<UTexture2D*, FSlateBrush*>& Pair : {TPair<UTexture2D*, FSlateBrush*>(LogoWhiteTexture, &LogoWhiteBrush),
		TPair<UTexture2D*, FSlateBrush*>(LogoGlowTexture, &LogoGlowBrush)})
	{
		if (Pair.Key)
		{
			Pair.Value->SetResourceObject(Pair.Key);
			Pair.Value->ImageSize = FVector2D(Pair.Key->GetSizeX(), Pair.Key->GetSizeY());
			Pair.Value->DrawAs = ESlateBrushDrawType::Image;
		}
	}

	// A stage without a picture yet keeps the drawn sketch (PaintStageMap).
	StageShots.SetNum(ChaosImpactMatch::StageCount);
	StageShotBrushes.SetNum(ChaosImpactMatch::StageCount);
	for (int32 Index = 0; Index < ChaosImpactMatch::StageCount; ++Index)
	{
		const FString File = FPaths::Combine(FPaths::ProjectContentDir(),
			FString::Printf(TEXT("UI/StageSelect/Stage%d.png"), Index + 1));
		StageShots[Index] = FPaths::FileExists(File) ? FImageUtils::ImportFileAsTexture2D(File) : nullptr;
		if (StageShots[Index])
		{
			StageShotBrushes[Index].SetResourceObject(StageShots[Index]);
			StageShotBrushes[Index].ImageSize = FVector2D(StageShots[Index]->GetSizeX(), StageShots[Index]->GetSizeY());
			StageShotBrushes[Index].DrawAs = ESlateBrushDrawType::Image;
		}
	}
	DuelShots.SetNum(ChaosImpactMatch::DuelStageCount);
	DuelShotBrushes.SetNum(ChaosImpactMatch::DuelStageCount);
	for (int32 Index = 0; Index < ChaosImpactMatch::DuelStageCount; ++Index)
	{
		const FString File = FPaths::Combine(FPaths::ProjectContentDir(), FString::Printf(TEXT("UI/StageSelect/Duel%d.png"), Index + 1));
		DuelShots[Index] = FPaths::FileExists(File) ? FImageUtils::ImportFileAsTexture2D(File) : nullptr;
		if (DuelShots[Index])
		{
			DuelShotBrushes[Index].SetResourceObject(DuelShots[Index]);
			DuelShotBrushes[Index].ImageSize = FVector2D(DuelShots[Index]->GetSizeX(), DuelShots[Index]->GetSizeY());
			DuelShotBrushes[Index].DrawAs = ESlateBrushDrawType::Image;
		}
	}
}

bool UChaosImpactMenuWidget::IsDuelStageSelect() const
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	// (By the rules, not by the number of cards: the two lists may be as long as each other.)
	return Controller && (Controller->GetPendingMatchRules().bDuel || Controller->GetPendingMatchRules().bTournament);
}

void UChaosImpactMenuWidget::NativeDestruct()
{
	if (UGameViewportClient* Viewport = bLevelHiddenByMenu && GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		Viewport->bDisableWorldRendering = false;
		bLevelHiddenByMenu = false;
	}
	if (CharacterSelect)
	{
		CharacterSelect->Close();
	}
	if (Gallery)
	{
		Gallery->Close();
	}
	if (RecordBoards)
	{
		RecordBoards->Close();
	}
	if (CollectionBoard)
	{
		CollectionBoard->Close();
	}
	if (ColourEdit)
	{
		ColourEdit->Close();
	}
	if (MyCharaMaker)
	{
		MyCharaMaker->Close();
	}
	if (DojoMenu)
	{
		DojoMenu->Close();
	}
	if (TourneyEntry)
	{
		TourneyEntry->Close();
	}
	if (SettingsScreen)
	{
		SettingsScreen->Close();
	}
	if (JoinInputProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(JoinInputProcessor);
	}
	JoinInputProcessor.Reset();
	Super::NativeDestruct();
}

bool UChaosImpactMenuWidget::HandleAnyUserKeyDown(const FKeyEvent& InKeyEvent)
{
	// F11 / Alt+Enter in menus and in play alike (this sees every key first), kept the same as the settings screen.
	if (!GIsEditor
		&& (InKeyEvent.GetKey() == EKeys::F11 || (InKeyEvent.GetKey() == EKeys::Enter && InKeyEvent.IsAltDown())))
	{
		if (!InKeyEvent.IsRepeat())
		{
			ChaosImpactSettings::ToggleFullscreen();
		}
		// Consume repeats too: never let the engine's own fullscreen shortcut run after ours.
		return true;
	}
	if (IsTouchLayoutEditorOpen())
	{
		// ボタン・画面の配置 takes every key while it is open.
		if (!InKeyEvent.IsRepeat())
		{
			TouchLayoutEditor->HandleKey(InKeyEvent);
		}
		return true;
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect && CharacterSelect->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return CharacterSelect->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return ColourEdit->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return MyCharaMaker->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return Gallery->HandleKeyDown(InKeyEvent);
	}
	if (IsBoardScreen() && RecordBoards && RecordBoards->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return RecordBoards->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard && CollectionBoard->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return CollectionBoard->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::MemberCards && GetVisibility() != ESlateVisibility::Collapsed && HandleMemberCardsKey(InKeyEvent))
	{
		return true;
	}
	if (Screen == EChaosImpactScreen::ModeSelect && bDojoInvite && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return HandleDojoInviteKey(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu && DojoMenu->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return DojoMenu->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry && TourneyEntry->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return TourneyEntry->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::TourneySeat && GetVisibility() != ESlateVisibility::Collapsed)
	{
		// Every device's button takes (or gives back) a place; Escape, before the tournament begins, goes back.
		if (!InKeyEvent.IsRepeat() && !InKeyEvent.GetKey().IsMouseButton() && !InKeyEvent.GetKey().IsAnalog())
		{
			if (AChaosImpactPlayerController* Seats = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
			{
				if (InKeyEvent.GetKey() == EKeys::Escape)
				{
					Seats->CancelTourneySeats();
				}
				else
				{
					Seats->PressTourneySeat(!InKeyEvent.GetKey().IsGamepadKey(), InKeyEvent.GetInputDeviceId().GetId());
				}
			}
		}
		return true;
	}
	if (IsSettingsActive())
	{
		return SettingsScreen->HandleKeyDown(InKeyEvent);
	}
	if (Screen == EChaosImpactScreen::MatchEnd && Entries.IsEmpty() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		if (!InKeyEvent.IsRepeat())
		{
			GoOnFromPodium();
		}
		return true;
	}
	return TryJoinControllerFromAnyUser(InKeyEvent);
}

void UChaosImpactMenuWidget::GoOnFromPodium()
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	UChaosImpactResultsView* Results = Controller ? Controller->GetResultsView() : nullptr;
	if (Results && Results->GetPage() == 0 && Results->CanAdvance())
	{
		Results->ShowStats();
		// The menu comes in fresh under the numbers.
		ShowScreen(EChaosImpactScreen::MatchEnd);
	}
}

bool UChaosImpactMenuWidget::HandleAnyUserKeyUp(const FKeyEvent& InKeyEvent)
{
	// (ペイント draws while a controller's button is held: it hears the button let go.)
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return MyCharaMaker->HandleKeyUp(InKeyEvent);
	}
	return Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed
		&& ColourEdit->HandleKeyUp(InKeyEvent);
}

bool UChaosImpactMenuWidget::IsSettingsActive() const
{
	return Screen == EChaosImpactScreen::Settings && SettingsScreen && SettingsScreen->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed;
}

bool UChaosImpactMenuWidget::HandleAnyUserAnalog(const FAnalogInputEvent& InAnalogEvent)
{
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect && CharacterSelect->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return CharacterSelect->HandleAnalog(InAnalogEvent);
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return ColourEdit->HandleAnalog(InAnalogEvent);
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return MyCharaMaker->HandleAnalog(InAnalogEvent);
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return Gallery->HandleAnalog(InAnalogEvent);
	}
	if (IsBoardScreen() && RecordBoards && RecordBoards->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return RecordBoards->HandleAnalog(InAnalogEvent);
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard && CollectionBoard->IsOpen() && GetVisibility() != ESlateVisibility::Collapsed)
	{
		return CollectionBoard->HandleAnalog(InAnalogEvent);
	}
	// (The 訓練場 invitation over the mode select: the stick moves nothing under it.)
	if (Screen == EChaosImpactScreen::ModeSelect && bDojoInvite)
	{
		return true;
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu && DojoMenu->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return DojoMenu->HandleAnalog(InAnalogEvent);
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry && TourneyEntry->IsOpen()
		&& GetVisibility() != ESlateVisibility::Collapsed)
	{
		return TourneyEntry->HandleAnalog(InAnalogEvent);
	}
	if (Screen == EChaosImpactScreen::TourneySeat)
	{
		return true;
	}
	if (IsSettingsActive())
	{
		return SettingsScreen->HandleAnalog(InAnalogEvent);
	}
	return false;
}

bool UChaosImpactMenuWidget::TryJoinControllerFromAnyUser(const FKeyEvent& InKeyEvent)
{
	if (Screen != EChaosImpactScreen::ControllerAssignment || !InKeyEvent.GetKey().IsGamepadKey()
		|| InKeyEvent.IsRepeat() || GetVisibility() == ESlateVisibility::Collapsed)
	{
		return false;
	}
	AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const int32 InputDeviceId = InKeyEvent.GetInputDeviceId().GetId();
	if (!Controller || Controller->IsControllerJoined(InputDeviceId))
	{
		return false;
	}
	Controller->RegisterControllerJoin(InputDeviceId, static_cast<int32>(InKeyEvent.GetUserIndex()));
	return Controller->IsControllerJoined(InputDeviceId);
}

void UChaosImpactMenuWidget::ShowScreen(const EChaosImpactScreen NewScreen)
{
	const EChaosImpactScreen PreviousScreen = Screen;
	LastLiveEntriesKey.Reset();
	// (The スマホをつなぐ panel belongs to the screen it was opened on.)
	bPhonePanel = bPhonePanel && NewScreen == PreviousScreen;
	if (CharacterSelect && NewScreen != EChaosImpactScreen::CharacterSelect)
	{
		CharacterSelect->Close();
	}
	if (ColourEdit && NewScreen != EChaosImpactScreen::ColourEdit)
	{
		ColourEdit->Close();
	}
	if (MyCharaMaker && NewScreen != EChaosImpactScreen::MyCharaMaker)
	{
		MyCharaMaker->Close();
	}
	if (Gallery && NewScreen != EChaosImpactScreen::Gallery)
	{
		Gallery->Close();
	}
	if (RecordBoards && NewScreen != EChaosImpactScreen::OnlineHistory && NewScreen != EChaosImpactScreen::OnlineRanking)
	{
		RecordBoards->Close();
	}
	if (CollectionBoard && NewScreen != EChaosImpactScreen::Collection)
	{
		CollectionBoard->Close();
	}
	if (DojoMenu && NewScreen != EChaosImpactScreen::DojoSelect)
	{
		DojoMenu->Close();
	}
	if (TourneyEntry && NewScreen != EChaosImpactScreen::TourneyEntry)
	{
		TourneyEntry->Close();
	}
	if (NewScreen != EChaosImpactScreen::DuelFound && NewScreen != EChaosImpactScreen::TourneySeat)
	{
		CloseDuelPreviews();
	}
	// The line check measures as its page comes up.
	if (NewScreen == EChaosImpactScreen::LineCheck && PreviousScreen != EChaosImpactScreen::LineCheck)
	{
		if (UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this); Sessions && !Sessions->GetLineCheck().bRunning)
		{
			Sessions->StartLineCheck();
		}
	}
	// Leaving the select screen: the level is drawn again at once (this widget may stop ticking when hidden).
	if (UGameViewportClient* Viewport = bLevelHiddenByMenu && NewScreen != EChaosImpactScreen::CharacterSelect && GetWorld()
		? GetWorld()->GetGameViewport() : nullptr)
	{
		Viewport->bDisableWorldRendering = false;
		bLevelHiddenByMenu = false;
	}
	if (SettingsScreen && NewScreen != EChaosImpactScreen::Settings)
	{
		SettingsScreen->Close();
	}
	Screen = NewScreen;
	bTrainingBallPickerOpen = false;
	bTrainingTeamsOpen = false;
	if (Screen == EChaosImpactScreen::Pause && PreviousScreen != EChaosImpactScreen::Pause)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiOpen);
	}
	if (Screen == EChaosImpactScreen::Settings && SettingsScreen && !SettingsScreen->IsOpen())
	{
		SettingsScreen->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect
		&& (PreviousScreen != EChaosImpactScreen::CharacterSelect || !CharacterSelect->IsOpen()))
	{
		CharacterSelect->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && !ColourEdit->IsOpen())
	{
		ColourEdit->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && !MyCharaMaker->IsOpen())
	{
		MyCharaMaker->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && !Gallery->IsOpen())
	{
		Gallery->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	if (IsBoardScreen() && RecordBoards)
	{
		AChaosImpactPlayerController* BoardOwner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const UChaosImpactRecordBoards::EBoard Wanted = Screen == EChaosImpactScreen::OnlineHistory
			? UChaosImpactRecordBoards::EBoard::History : UChaosImpactRecordBoards::EBoard::Ranking;
		if (!RecordBoards->IsOpen() || RecordBoards->GetBoard() != Wanted)
		{
			RecordBoards->Open(BoardOwner, Wanted, !BoardOwner || BoardOwner->IsBoardDuel());
		}
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard && !CollectionBoard->IsOpen())
	{
		CollectionBoard->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()),
			static_cast<UChaosImpactCollectionBoard::ETab>(FMath::Clamp(PendingCollectionTab, 0, static_cast<int32>(UChaosImpactCollectionBoard::ETab::Count) - 1)));
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu && !DojoMenu->IsOpen())
	{
		DojoMenu->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry && !TourneyEntry->IsOpen())
	{
		TourneyEntry->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()));
	}
	SelectedIndex = 0;
	PressedIndex = INDEX_NONE;
	ArmedIndex = INDEX_NONE;
	PauseConfirm.Reset();
	bModePicker = false;
	bBallSwitch = false;
	ScreenStartedAt = FPlatformTime::Seconds();
	AnimationSeconds = 0.0f;
	if (Screen == EChaosImpactScreen::ReplayList)
	{
		OpenReplayList();
	}
	BuildEntries();
	SelectBlend.Init(0.0f, Entries.Num());

	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	// 「訓練場」で あそんでみよう！: the first mode select of a run, while some lesson is still not cleared.
	{
		static bool bInvitedThisRun = false;
		bDojoInvite = false;
		if (Screen == EChaosImpactScreen::ModeSelect && !bInvitedThisRun && Controller && !Controller->IsOnlineRoom()
			&& !FParse::Param(FCommandLine::Get(), TEXT("CINoDojoInvite")))
		{
			int32 Lessons = 0;
			int32 Cleared = 0;
			const TArray<FChaosImpactDojoCategory>& Groups = ChaosImpactDojo::GetCategories();
			for (int32 Group = 0; Group < Groups.Num(); ++Group)
			{
				Lessons += Groups[Group].Lessons.Num();
				Cleared += ChaosImpactDojo::CountCleared(Group);
			}
			if (Cleared < Lessons)
			{
				bInvitedThisRun = true;
				bDojoInvite = true;
				DojoInviteAt = FPlatformTime::Seconds();
				DojoInviteChoice = 0;
				if (!DojoInviteVideo)
				{
					DojoInviteVideo = NewObject<UChaosImpactDojoVideo>(this);
				}
				if (!DojoInviteMenu)
				{
					DojoInviteMenu = NewObject<UChaosImpactDojoMenu>(this);
				}
				DojoInviteMenu->SetDemo(DojoInviteVideo);
				DojoInviteMenu->Open(const_cast<AChaosImpactPlayerController*>(Controller));
				DojoInviteMenu->SetTab(0);
				DojoInviteStepAt = FPlatformTime::Seconds() + 1.6;
				DojoInviteSteps = 0;
			}
		}
	}
	if (Screen == EChaosImpactScreen::StageSelect && Controller)
	{
		// The stage chosen last time is picked again by just pressing 決定.
		SelectedIndex = Controller->GetStageCardChosen();
		StagePreview = SelectedIndex;
		StagePreviewAt = FPlatformTime::Seconds();
	}
	else if (Screen == EChaosImpactScreen::MatchRules && PreviousScreen == EChaosImpactScreen::StageSelect)
	{
		// Back from stage select lands on 決定 again.
		SelectedIndex = 4;
	}
	else if (Screen == EChaosImpactScreen::MatchRules && Entries.IsValidIndex(0) && Entries[0].bDisabled)
	{
		// クラッシュボール: the fixed time row is passed over, straight to the rule.
		SelectedIndex = 1;
	}
	else if (Screen == EChaosImpactScreen::ModeSelect && (PreviousScreen == EChaosImpactScreen::MyCharaMaker
		|| PreviousScreen == EChaosImpactScreen::ColourEdit || PreviousScreen == EChaosImpactScreen::Settings
		|| PreviousScreen == EChaosImpactScreen::DojoSelect || PreviousScreen == EChaosImpactScreen::PracticeSelect
		|| PreviousScreen == EChaosImpactScreen::MyRoom || PreviousScreen == EChaosImpactScreen::VSSelect || PreviousScreen == EChaosImpactScreen::Collection
		|| PreviousScreen == EChaosImpactScreen::TrainingSetup))
	{
		// Back from a tile's screen: the cursor on that tile again.
		const TCHAR* Came = PreviousScreen == EChaosImpactScreen::Settings ? TEXT("settingsbar")
			: PreviousScreen == EChaosImpactScreen::VSSelect ? TEXT("vs")
			: PreviousScreen == EChaosImpactScreen::DojoSelect || PreviousScreen == EChaosImpactScreen::PracticeSelect
				|| PreviousScreen == EChaosImpactScreen::TrainingSetup ? TEXT("practice") : TEXT("myroom");
		SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([Came](const FMenuEntry& Entry) { return Entry.Detail == Came; }));
	}
	else if (Screen == EChaosImpactScreen::ModeSelect)
	{
		// Arriving from the title: VS, the one this menu puts first.
		SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([](const FMenuEntry& Entry) { return Entry.Detail == TEXT("vs"); }));
	}
	else if (Screen == EChaosImpactScreen::MultiReady && PreviousScreen == EChaosImpactScreen::Collection && Entries.IsValidIndex(11))
	{
		SelectedIndex = 11;
	}
	else if (Screen == EChaosImpactScreen::MyRoom && PreviousScreen == EChaosImpactScreen::MovieRoom)
	{
		SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([](const FMenuEntry& Entry) { return Entry.Detail == TEXT("movie"); }));
	}
	else if (Screen == EChaosImpactScreen::MyRoom && (PreviousScreen == EChaosImpactScreen::Collection || PreviousScreen == EChaosImpactScreen::ColourEdit
		|| PreviousScreen == EChaosImpactScreen::MyCharaMaker))
	{
		SelectedIndex = Entries.IsValidIndex(MyRoomReturnTile) ? MyRoomReturnTile : 0;
	}
	else if (Screen == EChaosImpactScreen::PracticeSelect)
	{
		// Back from the 訓練場's lesson list: on 訓練場 again; otherwise トレーニング.
		SelectedIndex = PreviousScreen == EChaosImpactScreen::DojoSelect ? 1 : 0;
	}
	else if (Screen == EChaosImpactScreen::VSSelect && PreviousScreen == EChaosImpactScreen::ReplayList && Entries.IsValidIndex(4))
	{
		SelectedIndex = 4;
	}
	else if (Screen == EChaosImpactScreen::ReplayList)
	{
		// On the chosen row (the one watched last, back from it); with none, on VSモードへ.
		SelectedIndex = ReplayRows.IsEmpty() ? FMath::Max(0, ReplayEntryOf(TEXT("back"))) : FMath::Max(0, ReplayPick - ReplayTop);
	}
	else if (Screen == EChaosImpactScreen::MatchEnd)
	{
		// Under the numbers the cursor starts on the first choice (もう一度 / ロビーへもどる).
		ResultsRowCursor = 0;
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			if (IsResultsChoice(Index))
			{
				SelectedIndex = Index;
				break;
			}
		}
	}

	// Slots that are already filled when the page opens (the reserved keyboard, or a
	// return visit) still play their join animation, staggered after the page wipe.
	for (int32 PlayerIndex = 0; PlayerIndex < 4; ++PlayerIndex)
	{
		bSlotJoined[PlayerIndex] = Controller && Screen == EChaosImpactScreen::ControllerAssignment
			&& Controller->IsInputAssignedToPlayer(PlayerIndex);
		SlotJoinedAt[PlayerIndex] = bSlotJoined[PlayerIndex]
			? ScreenStartedAt + 0.32 + 0.12 * PlayerIndex : -1000.0;
	}

	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	if (NameInput)
	{
		const bool bNameScreen = Screen == EChaosImpactScreen::OnlineName || Screen == EChaosImpactScreen::OnlineRoomName;
		NameInput->SetVisibility(bNameScreen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (Screen == EChaosImpactScreen::OnlineName && Sessions)
		{
			NameInput->SetText(FText::FromString(Sessions->GetPlayerName()));
		}
		else if (Screen == EChaosImpactScreen::OnlineRoomName)
		{
			// Renaming starts from the current name; a new room from "<player>のへや".
			const AChaosImpactPlayerController* RoomController = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
			const AChaosImpactGameState* Room = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
			NameInput->SetText(FText::FromString(RoomController && RoomController->IsEditingTourneyTitle() ? RoomController->GetPendingTourney().Title
				: RoomController && RoomController->IsRenamingRoom() && Room ? Room->RoomName : Sessions ? Sessions->GetDefaultRoomName() : FString()));
		}
		bNameFocusPending = bNameScreen;
	}
	if (Screen == EChaosImpactScreen::OnlinePassword)
	{
		PasswordCursor = 0;
		const FString Previous = Sessions ? Sessions->GetPassword() : FString();
		for (int32 Digit = 0; Digit < 4 && Previous.Len() == 4; ++Digit)
		{
			PasswordDigits[Digit] = FMath::Clamp(Previous[Digit] - TEXT('0'), 0, 9);
		}
	}
	LastCreateError = Sessions ? Sessions->GetCreateError() : FString();

	SetVisibility(Screen == EChaosImpactScreen::Playing
		? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
}

void UChaosImpactMenuWidget::HandleNameCommitted(const FText& Text, const ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter && Screen == EChaosImpactScreen::OnlineName)
	{
		SubmitName();
	}
	else if (CommitMethod == ETextCommit::OnEnter && Screen == EChaosImpactScreen::OnlineRoomName)
	{
		SubmitRoomNameEntry();
	}
}

void UChaosImpactMenuWidget::SubmitRoomNameEntry()
{
	if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		Controller && NameInput)
	{
		Controller->SubmitRoomName(NameInput->GetText().ToString());
	}
}

void UChaosImpactMenuWidget::HandleNameChanged(const FText& Text)
{
	const FString Value = Text.ToString();
	const int32 MaxLength = Screen == EChaosImpactScreen::OnlineRoomName
		? UChaosImpactSessionSubsystem::MaxRoomNameLength : UChaosImpactSessionSubsystem::MaxNameLength;
	if (NameInput && Value.Len() > MaxLength)
	{
		NameInput->SetText(FText::FromString(Value.Left(MaxLength)));
	}
}

void UChaosImpactMenuWidget::SubmitName()
{
	if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		Controller && NameInput)
	{
		Controller->SubmitOnlineName(NameInput->GetText().ToString());
	}
}

FString UChaosImpactMenuWidget::GetLiveEntriesKey() const
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	if (Screen == EChaosImpactScreen::DuelFound && Sessions)
	{
		return FString::Printf(TEXT("%d%d%d"), Sessions->IsDuelOffered(), Sessions->GetDuelOffer().bAccepted, Sessions->IsQueueMatched());
	}
	if (Screen == EChaosImpactScreen::LineCheck && Sessions)
	{
		return Sessions->GetLineCheck().bRunning ? TEXT("run") : TEXT("done");
	}
	const AChaosImpactGameState* Room = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	if (Screen == EChaosImpactScreen::MatchEnd && Controller && Room && Room->Matchmade == EChaosImpactMatchmade::Duel)
	{
		bool bAsked = false;
		const bool bHere = Controller->IsRematchOpponentHere(bAsked);
		return FString::Printf(TEXT("%d%d%d"), bHere, bAsked, Controller->HasRequestedRematch());
	}
	return TEXT("-");
}

namespace
{
	/** ○ × △ for the last results ("W" / "L" / "D"), oldest first, in a row of small tiles. */
	void PaintDuelRecent(const FMenuPainter& P, const TArray<FString>& Recent, const float X, const float Y, const float Tile)
	{
		for (int32 Index = 0; Index < Recent.Num(); ++Index)
		{
			const bool bWin = Recent[Index] == TEXT("W");
			const bool bDraw = Recent[Index] == TEXT("D");
			const float Left = X + Index * (Tile + 6.0f);
			P.Box(Left, Y, Tile, Tile, bWin ? WithAlpha(Gold, 0.9f) : bDraw ? WithAlpha(Ice, 0.55f) : FLinearColor(0.12f, 0.14f, 0.2f, 1.0f));
			P.Text(bWin ? TEXT("○") : bDraw ? TEXT("△") : TEXT("×"), Left + Tile * 0.5f, Y + Tile * 0.08f, Tile * 0.62f,
				bWin ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
		}
	}

	FString DescribeDuelRecord(const FChaosImpactDuelRecord& Record)
	{
		return Record.Draws > 0 ? FString::Printf(TEXT("%d勝 %d敗 %d分"), Record.Wins, Record.Losses, Record.Draws)
			: FString::Printf(TEXT("%d勝 %d敗"), Record.Wins, Record.Losses);
	}

	/** Connection bars (as the room list's): 4 at 40 ms or less, then 80, 150, worse. */
	void PaintSignal(const FMenuPainter& P, const int32 PingMs, const float X, const float Bottom, const float Scale)
	{
		const int32 Level = PingMs <= 40 ? 4 : PingMs <= 80 ? 3 : PingMs <= 150 ? 2 : 1;
		const FLinearColor SignalColor = Level == 4 ? FLinearColor(0.2f, 0.95f, 0.45f)
			: Level == 3 ? FLinearColor(0.65f, 0.95f, 0.3f) : Level == 2 ? Gold : Fire;
		for (int32 Bar = 0; Bar < 4; ++Bar)
		{
			const float BarHeight = (12.0f + Bar * 11.0f) * Scale;
			P.Box(X + Bar * 16.0f * Scale, Bottom - BarHeight, 11.0f * Scale, BarHeight, Bar < Level ? SignalColor : WithAlpha(Paper, 0.16f));
		}
	}
}

void UChaosImpactMenuWidget::PaintOnlineRecord(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
	const float Time) const
{
	namespace CP = ChaosImpactPaint;
	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	if (!Sessions)
	{
		return;
	}
	const FChaosImpactRecords& Records = Sessions->GetRecords();
	const float ChipIn = EaseOut((Time - 0.1f) / 0.3f);
	const bool bUpright = IsPortraitCanvas();
	const FGeometry ChipSide = bUpright ? MoveDesign(Design, FVector2D(1070.0, 96.0), FVector2D(480.0, 150.0), 1.0f) : Design;
	const FMenuPainter Chip{MakeSkewed(ChipSide, 1070.0f + (1.0f - ChipIn) * 80.0f, 96.0f, 360.0f, 70.0f, -0.3f), Elements, Layer, ChipIn};
	Chip.Box(0.0f, 0.0f, 360.0f, 70.0f, Violet);
	{
		const FString NameLine = FString::Printf(TEXT("なまえ  %s"), *Sessions->GetPlayerName());
		Chip.Text(NameLine, 180.0f, 14.0f, CP::HudFit(NameLine, 30.0f, 320.0f), Paper, ETextAlign::Center);
	}
	if (!Records.bKnown)
	{
		const float In = EaseOut((Time - 0.2f) / 0.3f);
		const FMenuPainter Card{MakeSkewed(bUpright ? MoveDesign(Design, FVector2D(380.0, 320.0), FVector2D(30.0, 500.0), 1.0f) : Design,
			380.0f, 320.0f, 840.0f, 200.0f, -0.08f), Elements, Layer + 1, In};
		Card.Box(0.0f, 0.0f, 840.0f, 200.0f, FLinearColor(0.015f, 0.02f, 0.04f, 0.94f));
		Card.Box(0.0f, 0.0f, 840.0f, 6.0f, Violet);
		Card.Text(Sessions->IsRecordsPending() ? TEXT("戦績を読みこんでいます") : TEXT("中継サーバーにつながりません"), 420.0f, 70.0f, 36.0f,
			Paper, ETextAlign::Center, TEXT("Black"));
		return;
	}
	constexpr float PW = 620.0f;
	constexpr float PH = 470.0f;
	struct FPanel
	{
		float X;
		const TCHAR* Title;
		FLinearColor Accent;
	};
	const FPanel Panels[] = {{150.0f, TEXT("ランダムマッチ 1v1"), Gold}, {830.0f, TEXT("ランダムマッチ 8人"), Fire}};
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const bool bDuel = Index == 0;
		const FLinearColor Accent = Panels[Index].Accent;
		const FChaosImpactRating& Rating = bDuel ? Records.Duel.Rating : Records.FfaRating;
		const int32 Games = bDuel ? Records.Duel.GetGames() : Records.FfaGames;
		const float In = EaseOut((Time - 0.14f - 0.06f * Index) / 0.35f);
		// (Upright: one above the other, each with its 最近50戦 under it.)
		const float PanelX = bUpright ? 140.0f : Panels[Index].X;
		const float PanelY = bUpright ? (Index == 0 ? 280.0f : 860.0f) : 212.0f;
		const FGeometry Space = MakeSkewed(Design, PanelX + (1.0f - In) * 100.0f, PanelY, PW, PH, -0.08f);
		const CP::FPainter Back{Space, Elements, Layer + 1, In};
		const CP::FPainter P = CP::HudAbove(Back, 1);
		const CP::FPainter Top = CP::HudAbove(Back, 2);
		// The panel: a shadow, night shading from the mode's colour, its band on top.
		Back.Box(12.0f, 14.0f, PW, PH, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		FLinearColor Deep = Accent * 0.12f;
		Deep.A = 0.96f;
		CP::HudPoly(Back, {FVector2D(0.0, 0.0), FVector2D(PW, 0.0), FVector2D(PW, PH), FVector2D(0.0, PH)},
			CP::MakeFill(Deep, FLinearColor(0.008f, 0.011f, 0.024f, 0.96f)));
		CP::HudPoly(P, {FVector2D(0.0, 0.0), FVector2D(PW, 0.0), FVector2D(PW, 8.0), FVector2D(0.0, 8.0)},
			CP::MakeFill(FMath::Lerp(Accent, Paper, 0.35f), Accent));
		P.Outline(0.0f, 0.0f, PW, PH, WithAlpha(Paper, 0.12f), 1.5f);
		Top.Text(Panels[Index].Title, 30.0f, 22.0f, 30.0f, Paper, CP::ETextAlign::Left, TEXT("Black"));

		// The rating, top right: the number (gold or red), the best under it; 計測中 with its five pips before that.
		Top.Text(TEXT("レート"), PW - 30.0f, 18.0f, 15.0f, Muted, CP::ETextAlign::Right, TEXT("Bold"));
		if (!Rating.bKnown)
		{
			Top.Text(TEXT("―"), PW - 30.0f, 36.0f, 44.0f, Muted, CP::ETextAlign::Right, TEXT("BlackItalic"));
		}
		else if (!Rating.bMeasured)
		{
			Top.Text(TEXT("計測中…"), PW - 30.0f, 38.0f, 30.0f, Paper, CP::ETextAlign::Right, TEXT("BlackItalic"));
			const int32 Played = FChaosImpactRating::MeasuringGames - Rating.MeasuringLeft;
			for (int32 Pip = 0; Pip < FChaosImpactRating::MeasuringGames; ++Pip)
			{
				const FVector2D C(PW - 30.0f - 10.0f - (FChaosImpactRating::MeasuringGames - 1 - Pip) * 26.0f, 92.0f);
				Top.Ring(C, 9.0f, WithAlpha(Paper, 0.35f), 2.0f, 24);
				if (Pip < Played)
				{
					Top.Disc(C, 7.0f, Accent);
				}
			}
		}
		else
		{
			const FString RateText = FString::FromInt(Rating.Rate);
			CP::HudText3D(CP::HudAbove(Top, 1), RateText, PW - 40.0f, 34.0f, CP::HudFit(RateText, 46.0f, 200.0f, TEXT("BlackItalic")), Accent,
				CP::ETextAlign::Right, TEXT("BlackItalic"), 3.0f);
			Top.Text(FString::Printf(TEXT("最高 %d"), Rating.Best), PW - 40.0f, 98.0f, 15.0f, Muted, CP::ETextAlign::Right, TEXT("Bold"));
		}

		if (Games == 0)
		{
			Top.Text(TEXT("まだ対戦していません"), PW * 0.5f, 210.0f, 30.0f, Muted, CP::ETextAlign::Center, TEXT("Bold"));
			const FString Hint = FString::Printf(TEXT("%d試合遊ぶと、レートが決まります"), FChaosImpactRating::MeasuringGames);
			Top.Text(Hint, PW * 0.5f, 258.0f, CP::HudFit(Hint, 18.0f, PW - 80.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), CP::ETextAlign::Center, TEXT("Bold"));
			continue;
		}

		// Three tiles: the record, the rate (a ring), the run.
		constexpr float TileTop = 124.0f;
		constexpr float TileW = 176.0f;
		constexpr float TileH = 112.0f;
		const auto TileBox = [&Back, &P](const float X)
		{
			CP::RoundedBox(Back, X, TileTop, TileW, TileH, 12.0f, FLinearColor(0.03f, 0.04f, 0.08f, 0.9f));
			P.Outline(X, TileTop, TileW, TileH, WithAlpha(Paper, 0.08f), 1.0f);
		};
		for (int32 Tile = 0; Tile < 3; ++Tile)
		{
			TileBox(30.0f + Tile * (TileW + 12.0f));
		}
		// 1: the record (1v1 W-L, 8人 1st places), the games under it.
		{
			const float X = 30.0f;
			const FString Head = bDuel ? TEXT("戦績") : TEXT("1位");
			Top.Text(Head, X + 14.0f, TileTop + 10.0f, 14.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
			const FString Main = bDuel ? DescribeDuelRecord(Records.Duel) : FString::Printf(TEXT("%d回"), Records.FfaWins);
			Top.Text(Main, X + TileW * 0.5f, TileTop + 34.0f, CP::HudFit(Main, 28.0f, TileW - 24.0f, TEXT("Black")), Paper, CP::ETextAlign::Center, TEXT("Black"));
			Top.Text(FString::Printf(TEXT("%d試合"), Games), X + TileW * 0.5f, TileTop + 82.0f, 15.0f, Muted, CP::ETextAlign::Center, TEXT("Bold"));
		}
		// 2: a ring of the win rate (8人: the share of top-3 finishes), the average place under it.
		{
			const float X = 30.0f + TileW + 12.0f;
			const float Share = bDuel ? static_cast<float>(Records.Duel.Wins) / FMath::Max(1, Games)
				: static_cast<float>(Records.FfaTop3) / FMath::Max(1, Games);
			const FVector2D C(X + 46.0f, TileTop + TileH * 0.5f);
			Top.Ring(C, 30.0f, WithAlpha(Paper, 0.12f), 8.0f, 64);
			if (Share > 0.0f)
			{
				CP::HudAbove(Top, 1).Arc(C, 30.0f, -90.0f, -90.0f + 360.0f * FMath::Clamp(Share, 0.0f, 1.0f), Accent, 8.0f);
			}
			const FString Percent = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Share * 100.0f));
			Top.Text(Percent, C.X, C.Y - 10.0f, CP::HudFit(Percent, 16.0f, 44.0f, TEXT("Black")), Paper, CP::ETextAlign::Center, TEXT("Black"));
			const FString Label = bDuel ? TEXT("勝率") : TEXT("3位以内");
			Top.Text(Label, X + 124.0f, TileTop + 24.0f, CP::HudFit(Label, 15.0f, 84.0f, TEXT("Bold")), Muted, CP::ETextAlign::Center, TEXT("Bold"));
			const FString Sub = bDuel ? FString::Printf(TEXT("%d勝"), Records.Duel.Wins) : FString::Printf(TEXT("平均%.1f位"), Records.FfaAverage);
			Top.Text(Sub, X + 124.0f, TileTop + 54.0f, CP::HudFit(Sub, 18.0f, 84.0f, TEXT("Black")), Paper, CP::ETextAlign::Center, TEXT("Black"));
		}
		// 3: the run now (1v1 wins in a row, 8人 1st places in a row), the best ever under it.
		{
			const float X = 30.0f + 2.0f * (TileW + 12.0f);
			const int32 Streak = bDuel ? Records.Duel.Streak : Records.FfaStreak;
			const int32 BestStreak = bDuel ? Records.Duel.BestStreak : Records.FfaBestStreak;
			Top.Text(bDuel ? TEXT("連勝") : TEXT("連続1位"), X + 14.0f, TileTop + 10.0f, 14.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
			const FString Now = Streak > 0 ? FString::Printf(TEXT("%d"), Streak) : FString(TEXT("0"));
			CP::HudText3D(CP::HudAbove(Top, 1), Now, X + TileW * 0.5f - 12.0f, TileTop + 28.0f, 36.0f, Streak >= 2 ? Gold : Paper,
				CP::ETextAlign::Center, TEXT("BlackItalic"), 2.0f);
			Top.Text(Streak >= 2 ? TEXT("中") : TEXT(""), X + TileW * 0.5f + 18.0f, TileTop + 42.0f, 17.0f, Streak >= 2 ? Gold : Muted,
				CP::ETextAlign::Left, TEXT("Black"));
			const FString Best = FString::Printf(TEXT("最高 %d"), BestStreak);
			Top.Text(Best, X + TileW * 0.5f, TileTop + 84.0f, 15.0f, Muted, CP::ETextAlign::Center, TEXT("Bold"));
		}

		// The rating's way so far (a line of the last ratings), or the measuring still to go.
		constexpr float GraphTop = 256.0f;
		constexpr float GraphH = 96.0f;
		constexpr float GraphL = 30.0f;
		constexpr float GraphW = PW - 60.0f;
		CP::RoundedBox(Back, GraphL, GraphTop, GraphW, GraphH, 12.0f, FLinearColor(0.02f, 0.028f, 0.055f, 0.9f));
		if (Rating.bMeasured && Rating.History.Num() >= 2)
		{
			int32 Low = Rating.History[0], High = Rating.History[0];
			for (const int32 Value : Rating.History)
			{
				Low = FMath::Min(Low, Value);
				High = FMath::Max(High, Value);
			}
			const float Span = FMath::Max(40.0f, static_cast<float>(High - Low));
			const float Mid = (High + Low) * 0.5f;
			const auto PointAt = [&](const int32 Step) -> FVector2D
			{
				const float X = GraphL + 60.0f + (GraphW - 90.0f) * Step / FMath::Max(1, Rating.History.Num() - 1);
				const float Y = GraphTop + GraphH * 0.5f - (Rating.History[Step] - Mid) / Span * (GraphH - 30.0f);
				return FVector2D(X, Y);
			};
			Top.Text(FString::FromInt(High), GraphL + 12.0f, GraphTop + 8.0f, 13.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
			Top.Text(FString::FromInt(Low), GraphL + 12.0f, GraphTop + GraphH - 24.0f, 13.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
			for (int32 Step = 1; Step < Rating.History.Num(); ++Step)
			{
				P.Line(PointAt(Step - 1), PointAt(Step), WithAlpha(Accent, 0.9f), 3.0f);
			}
			for (int32 Step = 0; Step < Rating.History.Num(); ++Step)
			{
				Top.Disc(PointAt(Step), Step == Rating.History.Num() - 1 ? 6.0f : 3.5f, Step == Rating.History.Num() - 1 ? Paper : Accent);
			}
		}
		else
		{
			const FString Line = Rating.bMeasured ? FString(TEXT("レートの流れは、これから記録されます"))
				: FString::Printf(TEXT("計測中…  あと%d戦でレートが決まります"), Rating.MeasuringLeft);
			Top.Text(Line, GraphL + GraphW * 0.5f, GraphTop + GraphH * 0.5f - 13.0f, CP::HudFit(Line, 20.0f, GraphW - 40.0f, TEXT("Bold")),
				WithAlpha(Paper, 0.75f), CP::ETextAlign::Center, TEXT("Bold"));
		}

		// The last ten: ○ × △ (1v1) or the places (8人), each with the rating it moved under it.
		constexpr float RecentTop = 370.0f;
		Top.Text(TEXT("最近の10試合"), 30.0f, RecentTop, 15.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
		constexpr float TileSize = 40.0f;
		const int32 Count = bDuel ? Records.Duel.Recent.Num() : Records.FfaRecent.Num();
		for (int32 Game = 0; Game < Count; ++Game)
		{
			const float Left = 30.0f + Game * (TileSize + 16.0f);
			const float Y = RecentTop + 24.0f;
			if (bDuel)
			{
				const FString& Result = Records.Duel.Recent[Game];
				const bool bWin = Result == TEXT("W");
				const bool bDraw = Result == TEXT("D");
				CP::RoundedBox(P, Left, Y, TileSize, TileSize, 8.0f, bWin ? WithAlpha(Gold, 0.92f) : bDraw ? WithAlpha(Ice, 0.55f) : FLinearColor(0.12f, 0.14f, 0.2f, 1.0f));
				Top.Text(bWin ? TEXT("○") : bDraw ? TEXT("△") : TEXT("×"), Left + TileSize * 0.5f, Y + 4.0f, 24.0f, bWin ? Ink : Paper, CP::ETextAlign::Center, TEXT("Black"));
			}
			else
			{
				const int32 Place = Records.FfaRecent[Game].X;
				const FLinearColor Medal = Place == 1 ? Gold : Place == 2 ? FLinearColor(0.78f, 0.84f, 0.94f)
					: Place == 3 ? FLinearColor(0.86f, 0.52f, 0.26f) : FLinearColor(0.12f, 0.14f, 0.2f, 1.0f);
				CP::RoundedBox(P, Left, Y, TileSize, TileSize, 8.0f, Medal);
				Top.Text(FString::FromInt(Place), Left + TileSize * 0.5f, Y + 4.0f, 24.0f, Place <= 3 ? Ink : Paper, CP::ETextAlign::Center, TEXT("Black"));
			}
			// (The changes line up from the newest back.)
			const int32 FromEnd = Count - 1 - Game;
			if (Rating.Deltas.IsValidIndex(Rating.Deltas.Num() - 1 - FromEnd))
			{
				const int32 Delta = Rating.Deltas[Rating.Deltas.Num() - 1 - FromEnd];
				const FString DeltaText = Delta > 0 ? FString::Printf(TEXT("+%d"), Delta) : Delta < 0 ? FString::FromInt(Delta) : FString(TEXT("±0"));
				Top.Text(DeltaText, Left + TileSize * 0.5f, Y + TileSize + 3.0f, CP::HudFit(DeltaText, 13.0f, TileSize + 12.0f, TEXT("Bold")),
					Delta > 0 ? Ice : Delta < 0 ? Fire : Muted, CP::ETextAlign::Center, TEXT("Bold"));
			}
		}
	}
}

void UChaosImpactMenuWidget::UpdateDuelPreviews(const float DeltaSeconds)
{
	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	UWorld* World = GetWorld();
	if (!Sessions || !World || !Sessions->IsDuelOffered())
	{
		return;
	}
	const FChaosImpactDuelOffer& Offer = Sessions->GetDuelOffer();
	const FString For = FString::Printf(TEXT("%s/%d/%d"), *Offer.MatchId, Offer.Character, Offer.Colour);
	if (DuelPreviewFor != For)
	{
		// This player (as their loadout and カスタムカラー show them) and the opponent, each on a stage of their own.
		CloseDuelPreviews();
		DuelPreviewFor = For;
		const UChaosImpactLoadoutSubsystem* Loadouts = UChaosImpactLoadoutSubsystem::Get(this);
		const FChaosImpactLoadout Own = Loadouts ? Loadouts->GetLoadout(0) : FChaosImpactLoadout();
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			AChaosImpactCharacterPreview* Preview = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
				FVector(Side * 1600.0f, -126000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
			if (!Preview)
			{
				continue;
			}
			if (Side == 0)
			{
				Preview->ShowLoadout(Own.Character, FMath::Max(Own.Colour, 0), Ice);
				if (const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(this))
				{
					Preview->ShowCustomColours(Colours->GetPresetParts(Own.Character, Own.ColourPreset));
				}
				Preview->ShowPresetPaint(Own.Character, Own.ColourPreset);
			}
			else
			{
				Preview->ShowLoadout(Offer.Character, FMath::Max(Offer.Colour, 0), Fire);
			}
			// Turned a little toward each other.
			Preview->SetFacing(Side == 0 ? -24.0f : 24.0f, 0.0f);
			FSlateBrush Brush;
			Brush.SetResourceObject(Preview->GetPicture());
			Brush.ImageSize = FVector2D(AChaosImpactCharacterPreview::PictureWidth, AChaosImpactCharacterPreview::PictureHeight);
			Brush.DrawAs = ESlateBrushDrawType::Image;
			DuelPreviews.Add(Preview);
			DuelPreviewBrushes.Add(Brush);
		}
	}
	// The training is paused under the card: the previews move and are filmed from here.
	for (AChaosImpactCharacterPreview* Preview : DuelPreviews)
	{
		if (IsValid(Preview))
		{
			Preview->Animate(DeltaSeconds);
			Preview->FilmNow();
		}
	}
}

void UChaosImpactMenuWidget::CloseDuelPreviews()
{
	for (AChaosImpactCharacterPreview* Preview : DuelPreviews)
	{
		if (IsValid(Preview))
		{
			Preview->Destroy();
		}
	}
	DuelPreviews.Reset();
	DuelPreviewBrushes.Reset();
	DuelPreviewFor.Reset();
}

void UChaosImpactMenuWidget::PaintDuelFound(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
	const float Time) const
{
	namespace CP = ChaosImpactPaint;
	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	if (!Sessions)
	{
		return;
	}
	const FChaosImpactDuelOffer& Offer = Sessions->GetDuelOffer();
	const bool bStarting = Sessions->IsQueueMatched();
	// This player: their name, character, pad or keyboard, and 1v1 record.
	const UChaosImpactLoadoutSubsystem* Loadouts = UChaosImpactLoadoutSubsystem::Get(this);
	const FChaosImpactLoadout Own = Loadouts ? Loadouts->GetLoadout(0) : FChaosImpactLoadout();
	int32 KeyboardPlayer = INDEX_NONE;
	FParse::Value(*(TEXT("?") + Sessions->GetLocalSetupOptions()), TEXT("CIKeyboardPlayer="), KeyboardPlayer);
	struct FSide
	{
		const TCHAR* Label;
		FString Name;
		int32 Character;
		int32 Colour;
		bool bKeyboard;
		/** How they play ("key", "pad", "touch") and on what. */
		FString Device;
		bool bPhone;
		bool bKnownRecord;
		FChaosImpactDuelRecord Record;
		bool bAccepted;
		FLinearColor Tone;
		/** (2026-11-25) Their プロフィールカード (the icon and 称号 on the card). */
		FChaosImpactProfileCard Card;
	};
	const FSide Sides[] = {
		{TEXT("あなた"), Sessions->GetPlayerName(), Own.Character, FMath::Max(0, Own.Colour), KeyboardPlayer == 0,
			IsPhoneBuild() ? Sessions->GetLocalDeviceKey() : FString(KeyboardPlayer == 0 ? TEXT("key") : TEXT("pad")), IsPhoneBuild(),
			Sessions->GetRecords().bKnown, Sessions->GetRecords().Duel, Offer.bAccepted || bStarting, Ice,
			ChaosImpactProfileCard::MakeOwn(Sessions->GetPlayerName())},
		{TEXT("相手"), Offer.Name, Offer.Character, Offer.Colour, Offer.bKeyboard, Offer.Device, Offer.bPhone, true, Offer.Record,
			Offer.bOpponentAccepted || bStarting, Fire, Offer.Card}};

	// The title: MATCH FOUND, slammed in, and what it means under it.
	{
		const float In = EaseOut(Time / 0.28f);
		const float Scale = FMath::Lerp(1.6f, 1.0f, In);
		// (Upright: the title over the two cards, in the middle of the narrow screen.)
		const float TitleX = IsPortraitCanvas() ? 450.0f : 800.0f;
		const CP::FPainter Title{CP::MakeAnchor(Design, TitleX, IsPortraitCanvas() ? 104.0f : 92.0f, Scale), Elements, Layer + 2, In};
		CP::HudText3D(Title, TEXT("MATCH FOUND"), 0.0f, -62.0f, CP::HudFit(TEXT("MATCH FOUND"), 74.0f, 820.0f, TEXT("BlackItalic")), Gold, CP::ETextAlign::Center, TEXT("BlackItalic"), 5.0f);
		// Under it, on a ribbon of its own (both sides' colours at its ends): what it means, large and clear.
		const float RibbonIn = EaseOut((Time - 0.2f) / 0.3f);
		constexpr float RibbonW = 580.0f;
		constexpr float RibbonH = 40.0f;
		const CP::FPainter Ribbon{MakeSkewed(Design, TitleX - RibbonW * 0.5f, (IsPortraitCanvas() ? 152.0f : 140.0f) + (1.0f - RibbonIn) * 12.0f, RibbonW, RibbonH, -0.25f),
			Elements, Layer + 2, RibbonIn};
		Ribbon.Box(6.0f, 6.0f, RibbonW, RibbonH, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		CP::HudPoly(Ribbon, {FVector2D(0.0, 0.0), FVector2D(RibbonW, 0.0), FVector2D(RibbonW, RibbonH), FVector2D(0.0, RibbonH)},
			CP::MakeFill(FLinearColor(0.03f, 0.045f, 0.09f, 0.96f), FLinearColor(0.008f, 0.01f, 0.024f, 0.96f)));
		const CP::FPainter RibbonTop = CP::HudAbove(Ribbon, 1);
		RibbonTop.Box(0.0f, 0.0f, 8.0f, RibbonH, Ice);
		RibbonTop.Box(RibbonW - 8.0f, 0.0f, 8.0f, RibbonH, Fire);
		RibbonTop.Box(8.0f, RibbonH - 3.0f, RibbonW - 16.0f, 3.0f, WithAlpha(Gold, 0.85f));
		const FString Found = TEXT("対戦相手が見つかりました");
		CP::HudText3D(CP::HudAbove(RibbonTop, 1), Found, RibbonW * 0.5f, 4.0f, CP::HudFit(Found, 25.0f, RibbonW - 60.0f, TEXT("Black")), Paper,
			CP::ETextAlign::Center, TEXT("Black"), 2.0f);
	}

	constexpr float CardW = 620.0f;
	constexpr float CardH = 540.0f;
	constexpr float CardTop = 184.0f;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FSide& Side = Sides[Index];
		const bool bRight = Index == 1;
		const float In = EaseOut((Time - 0.1f - 0.08f * Index) / 0.38f);
		const float Slide = (1.0f - In) * (bRight ? 160.0f : -160.0f);
		// (Upright: one above the other, VS between them.)
		const bool bUprightCards = IsPortraitCanvas();
		const float Left = (bUprightCards ? 140.0f : bRight ? 1600.0f - 70.0f - CardW : 70.0f) + Slide;
		const FGeometry CardSpace = MakeSkewed(Design, Left, bUprightCards ? (bRight ? 880.0f : 214.0f) : CardTop, CardW, CardH, -0.08f);
		const CP::FPainter Card{CardSpace, Elements, Layer, In};
		const CP::FPainter Up = CP::HudAbove(Card, 1);
		const CP::FPainter Top = CP::HudAbove(Card, 3);
		FLinearColor Deep = Side.Tone * 0.16f;
		Deep.A = 0.97f;
		// The card: a shadow, a body shading from the side's colour down to night, bands top and bottom.
		Card.Box(14.0f, 16.0f, CardW, CardH, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(Card, {FVector2D(0.0, 0.0), FVector2D(CardW, 0.0), FVector2D(CardW, CardH), FVector2D(0.0, CardH)},
			CP::MakeFill(Deep, FLinearColor(0.006f, 0.008f, 0.02f, 0.97f)));
		CP::HudPoly(Up, {FVector2D(0.0, 0.0), FVector2D(CardW, 0.0), FVector2D(CardW, 8.0), FVector2D(0.0, 8.0)},
			CP::MakeFill(FMath::Lerp(Side.Tone, Paper, 0.35f), Side.Tone));
		Up.Box(0.0f, CardH - 6.0f, CardW, 6.0f, Side.Tone);
		Up.Outline(0.0f, 0.0f, CardW, CardH, WithAlpha(Paper, 0.14f), 1.5f);
		// Light streaks behind the character.
		const float PicX = bRight ? CardW - 330.0f : 10.0f;
		for (int32 Band = 0; Band < 3; ++Band)
		{
			Up.Box(PicX + 60.0f + Band * 80.0f, 8.0f, 24.0f - Band * 6.0f, CardH - 14.0f, WithAlpha(Side.Tone, 0.07f));
		}
		// The character, standing in its half of the card: cut to the card's shape, its stage's edges faded into the card.
		if (DuelPreviewBrushes.IsValidIndex(Index) && DuelPreviewBrushes[Index].GetResourceObject())
		{
			const float PicW = 420.0f;
			const float PicH = PicW * AChaosImpactCharacterPreview::PictureHeight / AChaosImpactCharacterPreview::PictureWidth;
			const float PicLeft = bRight ? CardW - PicW + 40.0f : -40.0f;
			const float PicTop = CardH - PicH + 40.0f;
			Elements.PushClip(FSlateClippingZone(CardSpace));
			FSlateDrawElement::MakeBox(Elements, Layer + 2, CardSpace.ToPaintGeometry(FVector2f(PicW, PicH), FSlateLayoutTransform(FVector2f(PicLeft, PicTop))),
				&DuelPreviewBrushes[Index], ESlateDrawEffect::None, WithAlpha(FLinearColor::White, In));
			const CP::FPainter Fade{CardSpace, Elements, Layer + 2, In};
			const FLinearColor Night(0.006f, 0.008f, 0.02f, 1.0f);
			constexpr int32 Steps = 14;
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const float A = FMath::Square(1.0f - static_cast<float>(Step) / Steps);
				// The inner edge (toward the words) and the floor.
				const float InnerX = bRight ? PicLeft + Step * 8.0f : PicLeft + PicW - (Step + 1) * 8.0f;
				Fade.Box(InnerX, 0.0f, 8.0f, CardH, WithAlpha(Night, A));
				Fade.Box(0.0f, CardH - (Step + 1) * 7.0f, CardW, 7.0f, WithAlpha(Night, 0.85f * A));
				Fade.Box(0.0f, Step * 6.0f, CardW, 6.0f, WithAlpha(Night, 0.6f * A));
			}
			// A breath of the side's colour over it, so it sits in the card.
			Fade.Box(PicLeft, PicTop, PicW, PicH, WithAlpha(Side.Tone, 0.07f));
			Elements.PopClip();
		}
		// The card's bands and rim over the character.
		const CP::FPainter Rim = CP::HudAbove(Card, 3);
		CP::HudPoly(Rim, {FVector2D(0.0, 0.0), FVector2D(CardW, 0.0), FVector2D(CardW, 8.0), FVector2D(0.0, 8.0)},
			CP::MakeFill(FMath::Lerp(Side.Tone, Paper, 0.35f), Side.Tone));
		Rim.Box(0.0f, CardH - 6.0f, CardW, 6.0f, Side.Tone);
		Rim.Outline(0.0f, 0.0f, CardW, CardH, WithAlpha(Paper, 0.16f), 1.5f);
		// The words on the other half.
		const float TX = bRight ? 30.0f : 330.0f;
		const float TW = CardW - 330.0f - 30.0f;
		CP::RoundedBox(Top, TX, 30.0f, 120.0f, 36.0f, 18.0f, Side.Tone);
		Top.Text(Side.Label, TX + 60.0f, 33.0f, 22.0f, Paper, CP::ETextAlign::Center, TEXT("Black"));
		const float NameSize = FMath::Clamp(50.0f * TW / FMath::Max(CP::HudMeasure(Side.Name, 50.0f, TEXT("Black")), 1.0f), 24.0f, 50.0f);
		CP::HudText3D(CP::HudAbove(Top, 1), Side.Name, TX, 84.0f + (50.0f - NameSize) * 0.5f, NameSize, Paper, CP::ETextAlign::Left, TEXT("Black"), 3.0f);
		if (Side.Card.bValid)
		{
			// Their icon at the top right of the words, their 称号 under the name.
			ChaosImpactCollectionPaint::PaintIcon(CP::HudAbove(Top, 2), FBox2D(FVector2D(TX + TW - 62.0f, 18.0), FVector2D(TX + TW, 80.0)),
				ChaosImpactCollectionPaint::FIcon::Unpack(Side.Card.Icon), Time);
			if (const FString SideTitle = ChaosImpactRecords::GetTitleText(Side.Card.Title); !SideTitle.IsEmpty())
			{
				Top.Text(SideTitle, TX, 136.0f, CP::HudFit(SideTitle, 17.0f, TW, TEXT("Black")), Gold, CP::ETextAlign::Left, TEXT("Black"));
			}
		}
		const FLinearColor Swatch = ChaosImpactRoster::GetColourSwatch(Side.Colour);
		CP::RoundedBox(Top, TX, 164.0f, 26.0f, 26.0f, 6.0f, Swatch);
		const FString CharacterName = ChaosImpactRoster::Get(Side.Character).Name;
		Top.Text(CharacterName, TX + 38.0f, 160.0f, CP::HudFit(CharacterName, 24.0f, TW - 38.0f), Paper, CP::ETextAlign::Left, TEXT("Black"));
		// On what (a PC or a phone) and how (keyboard, pad or touch), on a small tag.
		const FString Device = FString(Side.bPhone ? TEXT("スマホ・") : TEXT("PC・")) + CP::DeviceWord(Side.Device);
		const float DeviceW = CP::HudMeasure(Device, 15.0f, TEXT("Black")) + 54.0f;
		CP::RoundedBox(Top, TX, 206.0f, DeviceW, 26.0f, 13.0f, WithAlpha(Paper, 0.14f));
		const float MarkW = CP::PaintPlatformMark(CP::HudAbove(Top, 1), TX + 12.0f, 211.0f, 16.0f, Side.bPhone, WithAlpha(Paper, 0.85f));
		Top.Text(Device, TX + 12.0f + MarkW + 6.0f, 209.0f, 15.0f, WithAlpha(Paper, 0.85f), CP::ETextAlign::Left, TEXT("Black"));
		Top.Box(TX, 254.0f, TW, 1.0f, WithAlpha(Paper, 0.16f));
		Top.Text(TEXT("1v1の戦績"), TX, 268.0f, 18.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
		const FMenuPainter Words{CardSpace, Elements, Layer + 3, In};
		if (Side.bKnownRecord && Side.Record.GetGames() > 0)
		{
			const FString RecordText = DescribeDuelRecord(Side.Record);
			CP::HudText3D(CP::HudAbove(Top, 1), RecordText, TX, 296.0f, CP::HudFit(RecordText, 34.0f, TW - 6.0f), Paper, CP::ETextAlign::Left, TEXT("Black"), 2.0f);
			const int32 Games = Side.Record.GetGames();
			const float Rate = Games > 0 ? static_cast<float>(Side.Record.Wins) / Games : 0.0f;
			Top.Text(FString::Printf(TEXT("勝率 %d%%"), FMath::RoundToInt(Rate * 100.0f)), TX, 346.0f, 18.0f, Gold, CP::ETextAlign::Left, TEXT("Black"));
			if (Side.Record.Streak >= 2)
			{
				// Wins in a row, on a gold tag at the right of the line.
				const FString Streak = FString::Printf(TEXT("%d連勝中"), Side.Record.Streak);
				const float StreakSize = CP::HudFit(Streak, 17.0f, TW - 110.0f, TEXT("Black"));
				const float TagW = CP::HudMeasure(Streak, StreakSize, TEXT("Black")) + 22.0f;
				CP::RoundedBox(Top, TX + TW - TagW, 342.0f, TagW, 26.0f, 13.0f, Gold);
				CP::HudAbove(Top, 1).Text(Streak, TX + TW - TagW * 0.5f, 345.0f, StreakSize, Ink, CP::ETextAlign::Center, TEXT("Black"));
			}
			CP::RoundedBox(Top, TX, 374.0f, TW, 6.0f, 3.0f, WithAlpha(Paper, 0.12f));
			CP::RoundedBox(CP::HudAbove(Top, 1), TX, 374.0f, TW * Rate, 6.0f, 3.0f, Gold);
			const int32 RecentCount = FMath::Max(1, Side.Record.Recent.Num());
			PaintDuelRecent(Words, Side.Record.Recent, TX, 398.0f, FMath::Min(30.0f, (TW - 6.0f * (RecentCount - 1)) / RecentCount));
		}
		else
		{
			Top.Text(Side.bKnownRecord ? TEXT("はじめての1v1") : TEXT("―"), TX, 298.0f, 28.0f, Paper, CP::ETextAlign::Left, TEXT("Black"));
		}
		// The 1v1 rating (計測中 for the first games), under the record.
		Top.Box(TX, 444.0f, TW, 1.0f, WithAlpha(Paper, 0.16f));
		Top.Text(TEXT("1v1 レート"), TX, 458.0f, 18.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
		{
			const FChaosImpactRating& Rating = Side.Record.Rating;
			if (!Side.bKnownRecord || !Rating.bKnown)
			{
				Top.Text(TEXT("―"), TX + TW, 450.0f, 34.0f, Muted, CP::ETextAlign::Right, TEXT("BlackItalic"));
			}
			else if (!Rating.bMeasured)
			{
				const FString Measuring = FString::Printf(TEXT("計測中… あと%d戦"), Rating.MeasuringLeft);
				Top.Text(Measuring, TX + TW, 456.0f, CP::HudFit(Measuring, 20.0f, TW - 110.0f, TEXT("Black")), Paper, CP::ETextAlign::Right, TEXT("Black"));
			}
			else
			{
				const FString RateText = FString::FromInt(Rating.Rate);
				CP::HudText3D(CP::HudAbove(Top, 1), RateText, TX + TW, 446.0f, CP::HudFit(RateText, 38.0f, TW - 110.0f, TEXT("BlackItalic")), Gold,
					CP::ETextAlign::Right, TEXT("BlackItalic"), 2.0f);
			}
		}
		if (Side.bAccepted)
		{
			// Said yes: a stamp over the character.
			const float Pop = 1.0f + 0.25f * FMath::Exp(-8.0f * FMath::Max(0.0f, Time - 0.2f));
			const float StampX = bRight ? CardW - 180.0f : 170.0f;
			const CP::FPainter Stamp{CP::MakeAnchor(CardSpace, StampX, 60.0f, Pop), Elements, Layer + 6, In};
			CP::RoundedBox(Stamp, -66.0f, -30.0f, 132.0f, 60.0f, 12.0f, Gold);
			Stamp.Outline(-66.0f, -30.0f, 132.0f, 60.0f, WithAlpha(Paper, 0.8f), 2.0f);
			CP::HudText3D(CP::HudAbove(Stamp, 1), TEXT("OK!"), 0.0f, -27.0f, 42.0f, Paper, CP::ETextAlign::Center, TEXT("BlackItalic"), 2.0f);
		}
	}

	// Between them: VS inside the clock's ring, the connection under it.
	const float MidIn = EaseOut((Time - 0.25f) / 0.3f);
	const CP::FPainter Mid{Design, Elements, Layer + 4, MidIn};
	// (Upright: between the two cards; the line beside it.)
	const bool bUprightHub = IsPortraitCanvas();
	const FVector2D Hub = bUprightHub ? FVector2D(450.0, 820.0) : FVector2D(800.0, 420.0);
	const float TimeLeft = bStarting ? 0.0f : FMath::Max(0.0f, static_cast<float>(Offer.EndsAt - FPlatformTime::Seconds()));
	const float Fill = bStarting ? 1.0f : FMath::Clamp(TimeLeft / 15.0f, 0.0f, 1.0f);
	const bool bHurry = !bStarting && TimeLeft < 5.0f;
	Mid.Disc(Hub, 92.0f, FLinearColor(0.008f, 0.012f, 0.03f, 0.95f));
	Mid.Ring(Hub, 92.0f, WithAlpha(Paper, 0.12f), 10.0f, 72);
	CP::HudAbove(Mid, 1).Arc(Hub, 92.0f, -90.0f, -90.0f + 360.0f * Fill, bStarting ? Gold : bHurry ? Fire : Ice, 10.0f);
	CP::HudText3D(CP::HudAbove(Mid, 2), TEXT("VS"), static_cast<float>(Hub.X), static_cast<float>(Hub.Y) - 68.0f, 76.0f, Paper, CP::ETextAlign::Center, TEXT("BlackItalic"), 4.0f);
	if (bStarting)
	{
		const CP::FPainter Banner{bUprightHub ? MoveDesign(Design, FVector2D(800.0, 540.0), FVector2D(450.0, 1446.0), 1.0f) : Design, Elements, Layer + 7, MidIn};
		CP::HudPoly(Banner, {FVector2D(480.0, 540.0), FVector2D(1140.0, 540.0), FVector2D(1120.0, 610.0), FVector2D(460.0, 610.0)},
			CP::MakeFill(FMath::Lerp(Gold, Paper, 0.3f), Gold));
		CP::HudText3D(CP::HudAbove(Banner, 1), TEXT("対戦開始！"), 800.0f, 546.0f, 46.0f, Paper, CP::ETextAlign::Center, TEXT("Black"), 3.0f);
		return;
	}
	CP::HudAbove(Mid, 2).Text(FString::Printf(TEXT("%d"), FMath::CeilToInt(TimeLeft)), static_cast<float>(Hub.X), static_cast<float>(Hub.Y) + 28.0f, 28.0f,
		bHurry ? Fire : Paper, CP::ETextAlign::Center, TEXT("BlackItalic"));
	// The line: under the ring (upright: beside it, right).
	const float LineX = bUprightHub ? 700.0f : 800.0f;
	const float LineY = bUprightHub ? 770.0f : 530.0f;
	const FMenuPainter Signal{Design, Elements, Layer + 4, MidIn};
	Mid.Text(TEXT("回線"), LineX, LineY, IsPhoneLayout() ? 22.0f : 18.0f, Muted, CP::ETextAlign::Center, TEXT("Bold"));
	PaintSignal(Signal, Offer.PingMs, LineX - 32.0f, LineY + 70.0f, 1.0f);
	Mid.Text(Offer.PingMs > 0 && Offer.PingMs < 999 ? FString::Printf(TEXT("約%dms"), Offer.PingMs) : FString(TEXT("―")), LineX, LineY + 78.0f,
		22.0f, Paper, CP::ETextAlign::Center, TEXT("Black"));
}

namespace
{
	/** What a line check came to: its numbers and a word on them. */
	struct FOlLineVerdict
	{
		int32 Valid = 0;
		int32 Lost = 0;
		int32 Average = 0;
		int32 Low = 0;
		int32 High = 0;
		int32 Jitter = 0;
		int32 LossPercent = 0;
		FString Word;
		FString Advice;
		FLinearColor Color = FLinearColor::White;
	};

	FLinearColor OlLineColor(const int32 Rtt)
	{
		return Rtt <= 60 ? FLinearColor(0.2f, 0.92f, 0.45f, 1.0f) : Rtt <= 120 ? FLinearColor(0.65f, 0.95f, 0.3f, 1.0f)
			: Rtt <= 200 ? Gold : Fire;
	}

	FOlLineVerdict OlJudgeLine(const TArray<int32>& Rtts)
	{
		FOlLineVerdict V;
		int32 Sum = 0;
		int32 Steps = 0;
		int32 StepSum = 0;
		int32 Previous = -1;
		V.Low = MAX_int32;
		for (const int32 Rtt : Rtts)
		{
			if (Rtt == -1)
			{
				++V.Lost;
			}
			if (Rtt < 0)
			{
				continue;
			}
			++V.Valid;
			Sum += Rtt;
			V.Low = FMath::Min(V.Low, Rtt);
			V.High = FMath::Max(V.High, Rtt);
			if (Previous >= 0)
			{
				StepSum += FMath::Abs(Rtt - Previous);
				++Steps;
			}
			Previous = Rtt;
		}
		V.Low = V.Valid > 0 ? V.Low : 0;
		V.Average = V.Valid > 0 ? FMath::RoundToInt(static_cast<float>(Sum) / V.Valid) : 0;
		V.Jitter = Steps > 0 ? FMath::RoundToInt(static_cast<float>(StepSum) / Steps) : 0;
		const int32 Counted = V.Valid + V.Lost;
		V.LossPercent = Counted > 0 ? FMath::RoundToInt(100.0f * V.Lost / Counted) : 0;
		if (V.Valid == 0)
		{
			V.Word = TEXT("つながりません");
			V.Advice = TEXT("中継サーバーに届きませんでした。ネットワークの設定を確認してください");
			V.Color = Fire;
		}
		else if (V.Average <= 60 && V.LossPercent == 0 && V.Jitter <= 15)
		{
			V.Word = TEXT("とても良好");
			V.Advice = TEXT("快適にオンライン対戦できます");
			V.Color = FLinearColor(0.2f, 0.92f, 0.45f, 1.0f);
		}
		else if (V.Average <= 120 && V.LossPercent <= 6 && V.Jitter <= 30)
		{
			V.Word = TEXT("良好");
			V.Advice = TEXT("問題なく遊べます");
			V.Color = FLinearColor(0.65f, 0.95f, 0.3f, 1.0f);
		}
		else if (V.Average <= 200 && V.LossPercent <= 12)
		{
			V.Word = TEXT("ふつう");
			V.Advice = TEXT("少し遅れを感じることがあります。有線LANがおすすめです");
			V.Color = Gold;
		}
		else
		{
			V.Word = TEXT("不安定");
			V.Advice = TEXT("遅れや切断が起きやすい状態です。有線LANやルーターの再起動をためしてください");
			V.Color = Fire;
		}
		return V;
	}

	void OlPageCard(const ChaosImpactPaint::FPainter& C, const float W, const float H, const FLinearColor& Accent)
	{
		namespace CP = ChaosImpactPaint;
		C.Box(14.0f, 16.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(C, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
			CP::MakeFill(FLinearColor(0.045f, 0.065f, 0.12f, 0.96f), FLinearColor(0.006f, 0.008f, 0.02f, 0.97f)));
		const CP::FPainter Up = CP::HudAbove(C, 1);
		CP::HudPoly(Up, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, 6.0), FVector2D(0.0, 6.0)},
			CP::MakeFill(FMath::Lerp(Accent, Paper, 0.35f), Accent));
		Up.Outline(0.0f, 0.0f, W, H, WithAlpha(Paper, 0.12f), 1.0f);
	}
}

void UChaosImpactMenuWidget::PaintOnlinePlayerCard(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
	const float Time) const
{
	namespace CP = ChaosImpactPaint;
	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	if (!Sessions)
	{
		return;
	}
	// Top right: who plays, their ランダムマッチ ratings (1v1, 8人), and the line to the relay as last measured.
	const float In = EaseOut((Time - 0.1f) / 0.35f);
	constexpr float W = 720.0f;
	constexpr float H = 96.0f;
	// (Upright: across the screen under the header.)
	const FGeometry CardSide = IsPortraitCanvas() ? MoveDesign(Design, FVector2D(770.0, 66.0), FVector2D(90.0, 254.0), 1.0f) : Design;
	const CP::FPainter P{MakeSkewed(CardSide, 770.0f + (1.0f - In) * 80.0f, 66.0f, W, H, -0.12f), Elements, Layer, In};
	OlPageCard(P, W, H, Gold);
	const CP::FPainter T = CP::HudAbove(P, 2);
	T.Text(TEXT("PLAYER"), 24.0f, 14.0f, 14.0f, Gold, CP::ETextAlign::Left, TEXT("BlackItalic"));
	const FString Name = Sessions->GetPlayerName();
	CP::HudText3D(CP::HudAbove(T, 1), Name, 24.0f, 34.0f, CP::HudFit(Name, 32.0f, 200.0f), Paper, CP::ETextAlign::Left, TEXT("Black"), 2.0f);
	const FChaosImpactRecords& Records = Sessions->GetRecords();
	const auto RateBlock = [&T](const float X, const TCHAR* Label, const FLinearColor Tone, const bool bKnown, const FChaosImpactRating& Rating)
	{
		constexpr float BlockW = 128.0f;
		T.Box(X - 14.0f, 16.0f, 1.5f, H - 32.0f, WithAlpha(Paper, 0.14f));
		T.Text(Label, X, 14.0f, 14.0f, Tone, CP::ETextAlign::Left, TEXT("BlackItalic"));
		if (!bKnown || !Rating.bKnown)
		{
			T.Text(TEXT("—"), X, 34.0f, 30.0f, Muted, CP::ETextAlign::Left, TEXT("BlackItalic"));
			return;
		}
		if (!Rating.bMeasured)
		{
			T.Text(TEXT("計測中…"), X, 38.0f, CP::HudFit(TEXT("計測中…"), 24.0f, BlockW, TEXT("Black")), Paper, CP::ETextAlign::Left, TEXT("Black"));
			const FString Left = FString::Printf(TEXT("あと%d戦"), Rating.MeasuringLeft);
			T.Text(Left, X, 70.0f, 13.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
			return;
		}
		const FString Rate = FString::FromInt(Rating.Rate);
		T.Text(Rate, X, 30.0f, CP::HudFit(Rate, 34.0f, BlockW, TEXT("BlackItalic")), Paper, CP::ETextAlign::Left, TEXT("BlackItalic"));
		const FString Best = FString::Printf(TEXT("最高 %d"), Rating.Best);
		T.Text(Best, X, 70.0f, CP::HudFit(Best, 13.0f, BlockW, TEXT("Bold")), Muted, CP::ETextAlign::Left, TEXT("Bold"));
	};
	RateBlock(262.0f, TEXT("1v1 レート"), Gold, Records.bKnown, Records.Duel.Rating);
	RateBlock(404.0f, TEXT("8人 レート"), Fire, Records.bKnown, Records.FfaRating);
	T.Box(534.0f, 16.0f, 1.5f, H - 32.0f, WithAlpha(Paper, 0.14f));
	const int32 Rtt = Sessions->GetLastRelayRtt();
	const FLinearColor Tone = Rtt > 0 ? OlLineColor(Rtt) : Muted;
	const int32 Level = Rtt <= 0 ? 0 : Rtt <= 60 ? 4 : Rtt <= 120 ? 3 : Rtt <= 200 ? 2 : 1;
	for (int32 Bar = 0; Bar < 4; ++Bar)
	{
		const float BarH = 10.0f + Bar * 8.0f;
		CP::RoundedBox(T, 552.0f + Bar * 12.0f, 66.0f - BarH, 8.0f, BarH, 2.0f, Bar < Level ? Tone : WithAlpha(Paper, 0.15f));
	}
	const FString RttText = Rtt > 0 ? FString::Printf(TEXT("%dms"), Rtt) : FString(TEXT("未計測"));
	T.Text(RttText, W - 24.0f, 22.0f, CP::HudFit(RttText, 22.0f, 96.0f, TEXT("BlackItalic")), Tone, CP::ETextAlign::Right, TEXT("BlackItalic"));
	T.Text(TEXT("回線"), W - 24.0f, 58.0f, 15.0f, Muted, CP::ETextAlign::Right, TEXT("Bold"));
}

void UChaosImpactMenuWidget::PaintLineCheck(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	namespace CP = ChaosImpactPaint;
	const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
	if (!Sessions)
	{
		return;
	}
	const UChaosImpactSessionSubsystem::FLineCheck& Check = Sessions->GetLineCheck();
	const FOlLineVerdict V = OlJudgeLine(Check.Rtts);
	int32 Latest = -1;
	for (const int32 Rtt : Check.Rtts)
	{
		Latest = Rtt >= 0 ? Rtt : Latest;
	}
	const bool bShowResult = Check.bDone && !Check.bNoRelay;

	// ---- Left: the meter ----
	const float InL = EaseOut((Time - 0.1f) / 0.35f);
	constexpr float LW = 610.0f;
	constexpr float LH = 500.0f;
	// (Upright: the meter above, the numbers under it.)
	const bool bUprightCheck = IsPortraitCanvas();
	const FGeometry LeftSpace = MakeSkewed(Design, (bUprightCheck ? 145.0f : 110.0f) - (1.0f - InL) * 80.0f, bUprightCheck ? 270.0f : 196.0f, LW, LH, -0.06f);
	const CP::FPainter L{LeftSpace, Elements, Layer, InL};
	OlPageCard(L, LW, LH, bShowResult ? V.Color : Ice);
	const CP::FPainter LT = CP::HudAbove(L, 2);
	LT.Text(TEXT("PING"), 30.0f, 22.0f, 16.0f, Ice, CP::ETextAlign::Left, TEXT("BlackItalic"));
	const FVector2D Hub(LW * 0.5f, 330.0);
	constexpr float Radius = 200.0f;
	constexpr float Scale = 300.0f;
	const auto AngleOf = [](const float Ms) { return 180.0f + 180.0f * FMath::Clamp(Ms / Scale, 0.0f, 1.0f); };
	// The scale's zones: green, light green, gold, red.
	const float Zones[] = {0.0f, 60.0f, 120.0f, 200.0f, 300.0f};
	const FLinearColor ZoneColors[] = {FLinearColor(0.2f, 0.92f, 0.45f, 1.0f), FLinearColor(0.65f, 0.95f, 0.3f, 1.0f), Gold, Fire};
	const CP::FPainter Dial = CP::HudAbove(L, 1);
	Dial.Arc(Hub, Radius, 180.0f, 360.0f, WithAlpha(Paper, 0.08f), 34.0f);
	for (int32 Zone = 0; Zone < 4; ++Zone)
	{
		Dial.Arc(Hub, Radius, AngleOf(Zones[Zone]) + 0.6f, AngleOf(Zones[Zone + 1]) - 0.6f, WithAlpha(ZoneColors[Zone], 0.75f), 22.0f);
		const float Rad = FMath::DegreesToRadians(AngleOf(Zones[Zone]));
		LT.Text(FString::FromInt(FMath::RoundToInt(Zones[Zone])), Hub.X + FMath::Cos(Rad) * (Radius + 34.0f), Hub.Y + FMath::Sin(Rad) * (Radius + 34.0f) - 10.0f,
			15.0f, Muted, CP::ETextAlign::Center, TEXT("Bold"));
	}
	LT.Text(TEXT("300+"), Hub.X + Radius + 34.0f, Hub.Y - 10.0f, 15.0f, Muted, CP::ETextAlign::Center, TEXT("Bold"));
	// The needle: the latest round trip while measuring, the average once done.
	const float Shown = bShowResult ? static_cast<float>(V.Average) : Latest >= 0 ? static_cast<float>(Latest)
		: 150.0f + 140.0f * FMath::Sin(Time * 3.0f);
	const float NeedleRad = FMath::DegreesToRadians(AngleOf(Shown));
	const FVector2D Tip = Hub + FVector2D(FMath::Cos(NeedleRad), FMath::Sin(NeedleRad)) * (Radius - 26.0f);
	CP::HudAbove(LT, 1).Line(Hub, Tip, Paper, 6.0f);
	CP::HudAbove(LT, 1).Disc(Hub, 16.0f, Paper);
	CP::HudAbove(LT, 2).Disc(Hub, 8.0f, bShowResult ? V.Color : Ice);
	// The number under it, and the word.
	if (Check.bNoRelay)
	{
		const FString None = TEXT("中継サーバーが設定されていません");
		LT.Text(None, LW * 0.5f, 380.0f, CP::HudFit(None, 26.0f, LW - 60.0f), Fire, CP::ETextAlign::Center, TEXT("Black"));
	}
	else if (bShowResult)
	{
		CP::HudText3D(CP::HudAbove(LT, 1), V.Valid > 0 ? FString::Printf(TEXT("%dms"), V.Average) : FString(TEXT("---")), LW * 0.5f, 350.0f, 56.0f,
			Paper, CP::ETextAlign::Center, TEXT("BlackItalic"), 3.0f);
		CP::HudText3D(CP::HudAbove(LT, 1), V.Word, LW * 0.5f, 432.0f, CP::HudFit(V.Word, 34.0f, LW - 60.0f), V.Color, CP::ETextAlign::Center,
			TEXT("Black"), 2.0f);
	}
	else
	{
		LT.Text(Latest >= 0 ? FString::Printf(TEXT("%dms"), Latest) : FString(TEXT("…")), LW * 0.5f, 360.0f, 52.0f, Paper, CP::ETextAlign::Center,
			TEXT("BlackItalic"));
		const int32 Back = Check.Rtts.Num() - Check.Rtts.FilterByPredicate([](const int32 Rtt) { return Rtt == -2; }).Num();
		const FString Measuring = FString::Printf(TEXT("はかっています  %d / %d"), Back, UChaosImpactSessionSubsystem::LineCheckSamples);
		LT.Text(Measuring, LW * 0.5f, 432.0f, 24.0f, Ice, CP::ETextAlign::Center, TEXT("Black"));
		CP::RoundedBox(LT, 80.0f, 470.0f, LW - 160.0f, 8.0f, 4.0f, WithAlpha(Paper, 0.12f));
		CP::RoundedBox(CP::HudAbove(LT, 1), 80.0f, 470.0f, (LW - 160.0f) * Back / FMath::Max(1, UChaosImpactSessionSubsystem::LineCheckSamples), 8.0f,
			4.0f, Ice);
	}

	// ---- Right: the numbers, each round trip, how it is connected, and what to do ----
	const float InR = EaseOut((Time - 0.18f) / 0.35f);
	constexpr float RW = 730.0f;
	constexpr float RH = 500.0f;
	const FGeometry RightSpace = MakeSkewed(Design, (bUprightCheck ? 85.0f : 760.0f) + (1.0f - InR) * 80.0f, bUprightCheck ? 810.0f : 196.0f, RW, RH, -0.06f);
	const CP::FPainter R{RightSpace, Elements, Layer, InR};
	OlPageCard(R, RW, RH, bShowResult ? V.Color : Ice);
	const CP::FPainter RT = CP::HudAbove(R, 2);
	struct FTile
	{
		const TCHAR* Label;
		FString Value;
		FLinearColor Color;
	};
	const bool bAny = bShowResult && V.Valid > 0;
	const FTile Tiles[] = {
		{TEXT("平均"), bAny ? FString::Printf(TEXT("%dms"), V.Average) : FString(TEXT("―")), bAny ? OlLineColor(V.Average) : Muted},
		{TEXT("最小 / 最大"), bAny ? FString::Printf(TEXT("%d / %dms"), V.Low, V.High) : FString(TEXT("―")), Paper},
		{TEXT("ゆらぎ"), bAny ? FString::Printf(TEXT("±%dms"), V.Jitter) : FString(TEXT("―")), bAny && V.Jitter > 30 ? Gold : Paper},
		{TEXT("パケットロス"), bShowResult ? FString::Printf(TEXT("%d%%"), V.LossPercent) : FString(TEXT("―")), bShowResult && V.LossPercent > 0 ? Fire : Paper}};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float X = 30.0f + (Index % 2) * 340.0f;
		const float Y = 30.0f + (Index / 2) * 112.0f;
		CP::RoundedBox(CP::HudAbove(R, 1), X, Y, 320.0f, 96.0f, 12.0f, WithAlpha(Paper, 0.06f));
		RT.Text(Tiles[Index].Label, X + 20.0f, Y + 12.0f, 17.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
		CP::HudText3D(CP::HudAbove(RT, 1), Tiles[Index].Value, X + 20.0f, Y + 38.0f, CP::HudFit(Tiles[Index].Value, 36.0f, 280.0f, TEXT("BlackItalic")),
			Tiles[Index].Color, CP::ETextAlign::Left, TEXT("BlackItalic"), 2.0f);
	}
	// Each round trip, a bar (a red cross for one lost).
	RT.Text(FString::Printf(TEXT("%d回の測定"), UChaosImpactSessionSubsystem::LineCheckSamples), 30.0f, 262.0f, 16.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
	const float GraphX = 30.0f;
	const float GraphY = 290.0f;
	const float GraphW = RW - 60.0f;
	constexpr float GraphH = 96.0f;
	CP::RoundedBox(CP::HudAbove(R, 1), GraphX, GraphY, GraphW, GraphH, 8.0f, WithAlpha(Paper, 0.05f));
	const int32 Count = FMath::Max(1, Check.Rtts.Num());
	const float BarSlot = GraphW / Count;
	for (int32 Index = 0; Index < Check.Rtts.Num(); ++Index)
	{
		const int32 Rtt = Check.Rtts[Index];
		const float X = GraphX + Index * BarSlot + BarSlot * 0.2f;
		if (Rtt >= 0)
		{
			const float BarH = FMath::Max(4.0f, (GraphH - 12.0f) * FMath::Clamp(Rtt / Scale, 0.0f, 1.0f));
			CP::RoundedBox(RT, X, GraphY + GraphH - 6.0f - BarH, BarSlot * 0.6f, BarH, 3.0f, OlLineColor(Rtt));
		}
		else if (Rtt == -1)
		{
			const FVector2D C(X + BarSlot * 0.3f, GraphY + GraphH * 0.5f);
			RT.Line(C + FVector2D(-8.0, -8.0), C + FVector2D(8.0, 8.0), Fire, 4.0f);
			RT.Line(C + FVector2D(-8.0, 8.0), C + FVector2D(8.0, -8.0), Fire, 4.0f);
		}
	}
	// How it is connected, and a word on what to do.
	const FString Transport = FString::Printf(TEXT("接続方式  %s"), *Sessions->GetRelayTransportName());
	RT.Text(Transport, 30.0f, 404.0f, CP::HudFit(Transport, 20.0f, RW - 60.0f, TEXT("Bold")), Paper, CP::ETextAlign::Left, TEXT("Bold"));
	const FString Advice = Check.bNoRelay ? FString(TEXT("インターネット対戦の設定がありません"))
		: bShowResult ? V.Advice : FString(TEXT("中継サーバーとのやりとりを16回はかります"));
	RT.Text(Advice, 30.0f, 440.0f, CP::HudFit(Advice, 20.0f, RW - 60.0f, TEXT("Bold")), bShowResult ? V.Color : Muted, CP::ETextAlign::Left, TEXT("Bold"));
}

void UChaosImpactMenuWidget::UpdateSeatPreviews(const float DeltaSeconds)
{
	const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return;
	}
	const TArray<AChaosImpactPlayerController::FTourneySeat>& Seats = Owner->GetTourneySeats();
	FString For = Owner->GetTourneySeatTitle();
	for (const AChaosImpactPlayerController::FTourneySeat& Seat : Seats)
	{
		For += FString::Printf(TEXT("|%s/%d/%d/%d"), *Seat.Name, Seat.Character, Seat.Colour, Seat.CustomColours.Num());
	}
	if (DuelPreviewFor != For)
	{
		// Each place's person (a CPU too), on a stage of their own.
		CloseDuelPreviews();
		DuelPreviewFor = For;
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		for (int32 Index = 0; Index < Seats.Num(); ++Index)
		{
			AChaosImpactCharacterPreview* Preview = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
				FVector(Index * 1600.0f, -136000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
			if (!Preview)
			{
				continue;
			}
			Preview->ShowLoadout(Seats[Index].Character, FMath::Max(Seats[Index].Colour, 0), PlayerAccents[Index % 4]);
			Preview->ShowCustomColours(Seats[Index].CustomColours);
			Preview->SetFacing(Seats.Num() == 2 ? (Index == 0 ? -24.0f : 24.0f) : -14.0f, 0.0f);
			FSlateBrush Brush;
			Brush.SetResourceObject(Preview->GetPicture());
			Brush.ImageSize = FVector2D(AChaosImpactCharacterPreview::PictureWidth, AChaosImpactCharacterPreview::PictureHeight);
			Brush.DrawAs = ESlateBrushDrawType::Image;
			DuelPreviews.Add(Preview);
			DuelPreviewBrushes.Add(Brush);
		}
	}
	for (AChaosImpactCharacterPreview* Preview : DuelPreviews)
	{
		if (IsValid(Preview))
		{
			Preview->Animate(DeltaSeconds);
			Preview->FilmNow();
		}
	}
}

void UChaosImpactMenuWidget::PaintTourneySeat(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	namespace CP = ChaosImpactPaint;
	const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	if (!Owner)
	{
		return;
	}
	const TArray<AChaosImpactPlayerController::FTourneySeat>& Seats = Owner->GetTourneySeats();
	const bool bMatch = Owner->IsTourneySeatForMatch();
	// スマホ版: a tap takes the place (the phone is the one way to play), laid out upright too.
	const bool bTouch = IsPhoneBuild();
	const bool bUpright = IsUprightCanvas();
	const float MidX = bUpright ? 450.0f : 800.0f;
	// The title: which match (or the tournament), and what to do.
	{
		const float In = EaseOut(Time / 0.3f);
		const CP::FPainter Title{CP::MakeAnchor(Design, MidX, bUpright ? 110.0f : 86.0f, FMath::Lerp(1.4f, 1.0f, In)), Elements, Layer + 4, In};
		const FString Name = Owner->GetTourneySeatTitle();
		CP::HudText3D(Title, Name, 0.0f, -46.0f, CP::HudFit(Name, 68.0f, bUpright ? 820.0f : 1300.0f, TEXT("BlackItalic")), Gold, CP::ETextAlign::Center,
			TEXT("BlackItalic"), 4.0f);
		const CP::FPainter Under{Design, Elements, Layer + 4, EaseOut((Time - 0.15f) / 0.3f)};
		const FString Line = bTouch ? FString(TEXT("この試合で遊ぶ人は、画面をタップしてください"))
			: bMatch ? FString(TEXT("この試合で遊ぶ人は、自分のコントローラーのボタンを押してください（キーボードは何かのキー）"))
			: FString(TEXT("それぞれ、自分のコントローラーのボタンを押してください（キーボードは何かのキー）"));
		Under.Text(Line, MidX, bUpright ? 170.0f : 150.0f, CP::HudFit(Line, bTouch ? 30.0f : 22.0f, bUpright ? 820.0f : 1400.0f, TEXT("Black")), Paper,
			CP::ETextAlign::Center, TEXT("Black"));
	}
	// A card per place (upright: one over the other, VS between).
	const int32 Count = FMath::Max(1, Seats.Num());
	const float CardW = bUpright ? (Count <= 2 ? 560.0f : 390.0f) : Count <= 2 ? 420.0f : 330.0f;
	const float Gap = Count <= 2 ? 180.0f : 34.0f;
	const float CardH = bUpright ? 460.0f : 490.0f;
	const float Left = 800.0f - (Count * CardW + (Count - 1) * Gap) * 0.5f;
	const float CardTop = 200.0f;
	const double Now = FPlatformTime::Seconds();
	for (int32 Index = 0; Index < Seats.Num(); ++Index)
	{
		const AChaosImpactPlayerController::FTourneySeat& Seat = Seats[Index];
		const bool bTaken = Seat.Device != -2 || Seat.bCPU;
		const FLinearColor Tone = Seat.bCPU ? Muted : PlayerAccents[Index % 4];
		const float In = EaseOut((Time - 0.1f - 0.07f * Index) / 0.35f);
		float X = Left + Index * (CardW + Gap);
		float Y = CardTop;
		if (bUpright)
		{
			X = Count <= 2 ? 170.0f : 50.0f + (Index % 2) * 410.0f;
			Y = Count <= 2 ? 250.0f + Index * 620.0f : 250.0f + (Index / 2) * 520.0f;
		}
		const FGeometry CardSpace = MakeSkewed(Design, X, Y + (1.0f - In) * 40.0f, CardW, CardH, -0.06f);
		const CP::FPainter C{CardSpace, Elements, Layer, In};
		FLinearColor Deep = Tone * 0.18f;
		Deep.A = 0.97f;
		C.Box(14.0f, 16.0f, CardW, CardH, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(C, {FVector2D(0.0, 0.0), FVector2D(CardW, 0.0), FVector2D(CardW, CardH), FVector2D(0.0, CardH)},
			CP::MakeFill(Deep, FLinearColor(0.006f, 0.008f, 0.02f, 0.97f)));
		// The person, cut to the card.
		if (DuelPreviewBrushes.IsValidIndex(Index) && DuelPreviewBrushes[Index].GetResourceObject())
		{
			// (A card wider than tall, upright: the person by its height, on the right of it, the name on the left.)
			const bool bWide = CardW > CardH;
			const float PicH = bWide ? CardH * 1.2f : (CardW + 40.0f) * AChaosImpactCharacterPreview::PictureHeight / AChaosImpactCharacterPreview::PictureWidth;
			const float PicW = bWide ? PicH * AChaosImpactCharacterPreview::PictureWidth / AChaosImpactCharacterPreview::PictureHeight : CardW + 40.0f;
			const FVector2f PicAt = bWide ? FVector2f(CardW - PicW + 10.0f, CardH - PicH + 30.0f) : FVector2f(-20.0f, CardH - PicH - 40.0f);
			Elements.PushClip(FSlateClippingZone(CardSpace));
			FSlateDrawElement::MakeBox(Elements, Layer + 1, CardSpace.ToPaintGeometry(FVector2f(PicW, PicH),
				FSlateLayoutTransform(PicAt)), &DuelPreviewBrushes[Index], ESlateDrawEffect::None,
				WithAlpha(FLinearColor::White, In * (Seat.bCPU ? 0.7f : 1.0f)));
			const CP::FPainter Fade{CardSpace, Elements, Layer + 1, In};
			for (int32 Step = 0; Step < 14; ++Step)
			{
				const float A = FMath::Square(1.0f - Step / 14.0f);
				Fade.Box(0.0f, CardH - (Step + 1) * 9.0f, CardW, 9.0f, FLinearColor(0.006f, 0.008f, 0.02f, 0.92f * A));
			}
			Elements.PopClip();
		}
		const CP::FPainter Up = CP::HudAbove(C, 2);
		CP::HudPoly(Up, {FVector2D(0.0, 0.0), FVector2D(CardW, 0.0), FVector2D(CardW, 8.0), FVector2D(0.0, 8.0)},
			CP::MakeFill(FMath::Lerp(Tone, Paper, 0.35f), Tone));
		Up.Outline(0.0f, 0.0f, CardW, CardH, WithAlpha(Paper, bTaken ? 0.3f : 0.12f), bTaken ? 2.0f : 1.0f);
		const CP::FPainter T = CP::HudAbove(C, 3);
		const FString Label = Seat.bCPU ? FString(TEXT("CPU")) : bMatch ? FString(Index == 0 ? TEXT("左") : TEXT("右")) : FString::Printf(TEXT("%dP"), Index + 1);
		const float LabelW = CP::HudMeasure(Label, 16.0f, TEXT("Black")) + 24.0f;
		CP::RoundedBox(T, 18.0f, 20.0f, LabelW, 28.0f, 14.0f, Tone);
		CP::HudAbove(T, 1).Text(Label, 18.0f + LabelW * 0.5f, 23.0f, 16.0f, Paper, CP::ETextAlign::Center, TEXT("Black"));
		CP::HudText3D(CP::HudAbove(T, 1), Seat.Name, 18.0f, 58.0f, CP::HudFit(Seat.Name, 40.0f, CardW - 36.0f), Paper, CP::ETextAlign::Left, TEXT("Black"), 3.0f);
		const FString CharacterName = ChaosImpactRoster::Get(Seat.Character).Name;
		T.Text(CharacterName, 20.0f, 114.0f, CP::HudFit(CharacterName, 18.0f, CardW - 40.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), CP::ETextAlign::Left, TEXT("Bold"));
		// Its controller: taken (which), or waiting for a button; a CPU needs none.
		const float BoxY = CardH - 76.0f;
		if (Seat.bCPU)
		{
			const FString Strength = FString::Printf(TEXT("CPU（%s）"), ChaosImpactMatch::GetCPULevelName(Seat.CPULevel));
			CP::RoundedBox(T, 18.0f, BoxY, CardW - 36.0f, 56.0f, 14.0f, WithAlpha(Paper, 0.08f));
			T.Text(Strength, CardW * 0.5f, BoxY + 14.0f, CP::HudFit(Strength, 22.0f, CardW - 60.0f), Muted, CP::ETextAlign::Center, TEXT("Black"));
		}
		else if (Seat.Device != -2)
		{
			const FString Device = Seat.Device == -1 ? FString(bTouch ? TEXT("タッチ") : TEXT("キーボード")) : UChaosImpactPhonePadSubsystem::IsPhoneDevice(this, Seat.Device) ? FString(TEXT("スマートフォン")) : FString::Printf(TEXT("コントローラー %d"), Seat.Device);
			CP::HudPoly(T, {FVector2D(18.0, BoxY), FVector2D(CardW - 18.0f, BoxY), FVector2D(CardW - 18.0f, BoxY + 56.0f), FVector2D(18.0, BoxY + 56.0f)},
				CP::MakeFill(FLinearColor(0.3f, 0.95f, 0.5f, 1.0f), FLinearColor(0.08f, 0.6f, 0.28f, 1.0f)));
			CP::HudText3D(CP::HudAbove(T, 1), FString::Printf(TEXT("OK!  %s"), *Device), CardW * 0.5f, BoxY + 12.0f,
				CP::HudFit(FString::Printf(TEXT("OK!  %s"), *Device), 24.0f, CardW - 60.0f), Paper, CP::ETextAlign::Center, TEXT("Black"), 2.0f);
		}
		else
		{
			const float Breath = 0.55f + 0.45f * FMath::Sin(Time * 5.0f + Index);
			CP::RoundedBox(T, 18.0f, BoxY, CardW - 36.0f, 56.0f, 14.0f, WithAlpha(Paper, 0.06f + 0.06f * Breath));
			CP::HudAbove(T, 1).Outline(18.0f, BoxY, CardW - 36.0f, 56.0f, WithAlpha(Tone, Breath), 2.0f);
			const FString Ask = bTouch ? TEXT("タップして参加") : TEXT("ボタンを押して参加");
			T.Text(Ask, CardW * 0.5f, BoxY + 14.0f, CP::HudFit(Ask, 22.0f, CardW - 60.0f), WithAlpha(Paper, 0.6f + 0.4f * Breath), CP::ETextAlign::Center, TEXT("Black"));
		}
	}
	// VS between the two of a match.
	if (bMatch && Seats.Num() == 2)
	{
		const CP::FPainter Mid{Design, Elements, Layer + 6, EaseOut((Time - 0.25f) / 0.3f)};
		CP::HudText3D(Mid, TEXT("VS"), MidX, bUpright ? 735.0f : 392.0f, 96.0f, Paper, CP::ETextAlign::Center, TEXT("BlackItalic"), 5.0f);
	}
	// Everyone in: a moment, then it starts (any of them can still give theirs back).
	const double FullAt = Owner->GetTourneySeatsFullAt();
	const CP::FPainter Foot{Design, Elements, Layer + 6};
	if (FullAt > 0.0)
	{
		const float Left01 = FMath::Clamp(static_cast<float>((Now - FullAt) / 1.4), 0.0f, 1.0f);
		const float FootY = bUpright ? 1360.0f : 712.0f;
		CP::HudText3D(Foot, bMatch ? TEXT("試合開始！") : TEXT("トーナメント開始！"), MidX, FootY, 44.0f, Gold, CP::ETextAlign::Center, TEXT("BlackItalic"), 3.0f);
		CP::RoundedBox(Foot, MidX - 200.0f, FootY + 68.0f, 400.0f, 10.0f, 5.0f, WithAlpha(Paper, 0.12f));
		CP::RoundedBox(CP::HudAbove(Foot, 1), MidX - 200.0f, FootY + 68.0f, 400.0f * Left01, 10.0f, 5.0f, Gold);
	}
	// (Only the keyboard's Esc goes back: shown to it alone.)
	const FString Guide = bTouch ? FString(TEXT("もう一度タップで取り消し")) : bMatch ? FString(TEXT("もう一度同じボタンで取り消し"))
		: ChaosImpactHints::Text(ChaosImpactHints::GetLastDevice(), TEXT("もう一度同じボタンで取り消し{kb:　・　Esc：登録画面にもどる}"));
	Foot.Text(Guide, MidX, bUpright ? 1500.0f : 830.0f, CP::HudFit(Guide, bTouch ? 24.0f : 17.0f, bUpright ? 820.0f : 1300.0f, TEXT("Bold")), Muted,
		CP::ETextAlign::Center, TEXT("Bold"));
}

FString UChaosImpactMenuWidget::GetPasswordString() const
{
	return FString::Printf(TEXT("%d%d%d%d"), PasswordDigits[0], PasswordDigits[1], PasswordDigits[2], PasswordDigits[3]);
}

void UChaosImpactMenuWidget::SubmitPassword()
{
	if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
	{
		Controller->SubmitRoomPassword(GetPasswordString());
	}
}

bool UChaosImpactMenuWidget::HandlePasswordKey(const FKey& Key)
{
	if (Screen != EChaosImpactScreen::OnlinePassword)
	{
		return false;
	}
	if (Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down)
	{
		const int32 Delta = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up ? 1 : -1;
		PasswordDigits[PasswordCursor] = (PasswordDigits[PasswordCursor] + Delta + 10) % 10;
		return true;
	}
	if (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::BackSpace)
	{
		PasswordCursor = FMath::Max(0, PasswordCursor - 1);
		return true;
	}
	if (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right)
	{
		PasswordCursor = FMath::Min(3, PasswordCursor + 1);
		return true;
	}
	static const FKey DigitKeys[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
		EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
	static const FKey PadKeys[] = {EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree,
		EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight,
		EKeys::NumPadNine};
	for (int32 Value = 0; Value < 10; ++Value)
	{
		if (Key == DigitKeys[Value] || Key == PadKeys[Value])
		{
			PasswordDigits[PasswordCursor] = Value;
			PasswordCursor = FMath::Min(3, PasswordCursor + 1);
			return true;
		}
	}
	return false;
}

void UChaosImpactMenuWidget::RefreshEntries()
{
	BuildEntries();
	SelectBlend.SetNumZeroed(Entries.Num());
	InvalidateLayoutAndVolatility();
}

void UChaosImpactMenuWidget::OpenTrainingBallPicker()
{
	if (Screen != EChaosImpactScreen::TrainingOverlay) { return; }
	bTrainingBallPickerOpen = true;
	BuildEntries();
	const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	SelectedIndex = Owner ? static_cast<int32>(Owner->GetTrainingSummonBallType()) : 0;
	SelectBlend.Init(0,Entries.Num()); PressedIndex = INDEX_NONE;
}

void UChaosImpactMenuWidget::CloseTrainingBallPicker()
{
	bTrainingBallPickerOpen = false;
	BuildEntries(); SelectedIndex = 4;
	SelectBlend.Init(0,Entries.Num()); PressedIndex = INDEX_NONE;
}

void UChaosImpactMenuWidget::BuildEntries()
{
	Entries.Reset();
	switch (Screen)
	{

	case EChaosImpactScreen::Title:
		Entries.Add({IsPortraitCanvas() ? FSlateRect(150, 1180, 750, 1300) : FSlateRect(520, 700, 1080, 800), TEXT("PRESS START"),
			TEXT(""), TEXT(""), Gold});
		break;
	case EChaosImpactScreen::ModeSelect:
		// (2026-11-25, the user: fewer buttons, VS standing out, ソロ renamed アドベンチャー.) Four big tiles: VS (the biggest),
		// アドベンチャー, 練習 (トレーニング / 訓練場), マイルーム (コレクション, カラーエディット, キャラクリエイト); small buttons along the
		// bottom: タイトルへ, 設定, (PC版) スマホをつなぐ and ゲーム終了. Indices: 0 アドベンチャー, 1 VS, 2 練習, 3 タイトルへ, 4 設定,
		// 5 マイルーム, 6 ゲーム終了, 7 スマホをつなぐ; the kind of each is its Detail.
		if (IsPortraitCanvas())
		{
			Entries.Add({FSlateRect(60, 600, 440, 890), TEXT("アドベンチャー"), TEXT("adventure"), TEXT("ADVENTURE"), Ice});
			Entries.Add({FSlateRect(60, 250, 840, 570), TEXT("VSモード"), TEXT("vs"), TEXT("VERSUS"), Fire});
			Entries.Add({FSlateRect(460, 600, 840, 890), TEXT("練習"), TEXT("practice"), TEXT("PRACTICE"), Gold});
			Entries.Add({FSlateRect(60, 1440, 440, 1520), TEXT("タイトルへ"), TEXT("back"), TEXT(""), Muted});
			Entries.Add({FSlateRect(460, 1440, 840, 1520), TEXT("設定"), TEXT("settingsbar"), TEXT(""), Muted});
			Entries.Add({FSlateRect(60, 920, 840, 1250), TEXT("マイルーム"), TEXT("myroom"), TEXT("MY ROOM"), FLinearColor(1.0f, 0.42f, 0.72f, 1.0f)});
			break;
		}
		Entries.Add({FSlateRect(890, 190, 1490, 420), TEXT("アドベンチャー"), TEXT("adventure"), TEXT("ADVENTURE"), Ice});
		Entries.Add({FSlateRect(110, 190, 860, 690), TEXT("VSモード"), TEXT("vs"), TEXT("VERSUS"), Fire});
		Entries.Add({FSlateRect(890, 450, 1175, 690), TEXT("練習"), TEXT("practice"), TEXT("PRACTICE"), Gold});
		Entries.Add({FSlateRect(110, 718, 330, 790), TEXT("タイトルへ"), TEXT("back"), TEXT(""), Muted});
		Entries.Add({FSlateRect(350, 718, 570, 790), TEXT("設定"), TEXT("settingsbar"), TEXT(""), Muted});
		Entries.Add({FSlateRect(1205, 450, 1490, 690), TEXT("マイルーム"), TEXT("myroom"), TEXT("MY ROOM"), FLinearColor(1.0f, 0.42f, 0.72f, 1.0f)});
		if (!IsPhoneBuild())
		{
			// PC版: ゲーム終了 (pressed twice) and スマホをつなぐ (its QR code over the menu) in the bottom row.
			Entries.Add({FSlateRect(830, 718, 1050, 790), TEXT("ゲーム終了"), TEXT("quit"), TEXT(""), Muted});
			Entries.Add({FSlateRect(590, 718, 810, 790), TEXT("スマホをつなぐ"), TEXT("phone"), TEXT(""), Ice});
		}
		QuitArmedAt = -100.0;
		break;
	case EChaosImpactScreen::MovieRoom:
	{
		using ChaosImpactMovies::EMovie;
		const int32 Count = static_cast<int32>(EMovie::Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FSlateRect Rect = IsPortraitCanvas() ? FSlateRect(60, 250 + Index * 230, 840, 460 + Index * 230)
				: Index < 3 ? FSlateRect(110 + Index * 470, 190, 550 + Index * 470, 440) : FSlateRect(345 + (Index - 3) * 470, 465, 785 + (Index - 3) * 470, 700);
			FMenuEntry Card{Rect, ChaosImpactMovies::GetTitle(static_cast<EMovie>(Index)), FString::Printf(TEXT("movie_%d"), Index), TEXT(""), Gold};
			Card.bDisabled = !ChaosImpactMovies::IsOpen(static_cast<EMovie>(Index));
			Entries.Add(Card);
		}
		Entries.Add({IsPortraitCanvas() ? FSlateRect(60, 1440, 400, 1520) : FSlateRect(110, 718, 400, 790), TEXT("マイルームへ"), TEXT("back"), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::ReplayList:
		BuildReplayListEntries();
		break;
	case EChaosImpactScreen::MemberCards:
		if (IsPortraitCanvas())
		{
			Entries.Add({FSlateRect(60, 1080, 300, 1170), TEXT("◀"), TEXT("mc_prev"), TEXT(""), Ice});
			Entries.Add({FSlateRect(600, 1080, 840, 1170), TEXT("▶"), TEXT("mc_next"), TEXT(""), Ice});
			Entries.Add({FSlateRect(60, 1440, 400, 1520), TEXT("とじる"), TEXT("mc_close"), TEXT(""), Muted});
			break;
		}
		Entries.Add({FSlateRect(150, 380, 250, 500), TEXT("◀"), TEXT("mc_prev"), TEXT(""), Ice});
		Entries.Add({FSlateRect(1350, 380, 1450, 500), TEXT("▶"), TEXT("mc_next"), TEXT(""), Ice});
		Entries.Add({FSlateRect(650, 760, 950, 830), TEXT("とじる"), TEXT("mc_close"), TEXT(""), Muted});
		SelectedIndex = 2;
		break;
	case EChaosImpactScreen::PracticeSelect:
		if (IsPortraitCanvas())
		{
			Entries.Add({FSlateRect(60, 250, 840, 700), TEXT("トレーニング"), TEXT("training"), TEXT("TRAINING"), Gold});
			Entries.Add({FSlateRect(60, 730, 840, 1180), TEXT("訓練場"), TEXT("dojo"), TEXT("DOJO"), FLinearColor(0.08f, 0.86f, 0.78f, 1.0f)});
			Entries.Add({FSlateRect(60, 1440, 400, 1520), TEXT("モード選択へ"), TEXT("vsback"), TEXT(""), Muted});
			break;
		}
		Entries.Add({FSlateRect(110, 190, 790, 680), TEXT("トレーニング"), TEXT("training"), TEXT("TRAINING"), Gold});
		Entries.Add({FSlateRect(820, 190, 1490, 680), TEXT("訓練場"), TEXT("dojo"), TEXT("DOJO"), FLinearColor(0.08f, 0.86f, 0.78f, 1.0f)});
		Entries.Add({FSlateRect(110, 718, 400, 790), TEXT("モード選択へ"), TEXT("vsback"), TEXT(""), Muted});
		break;
	case EChaosImpactScreen::MyRoom:
	{
		const FLinearColor Pink(1.0f, 0.42f, 0.72f, 1.0f);
		const FLinearColor Mint(0.08f, 0.86f, 0.78f, 1.0f);
		if (IsPortraitCanvas())
		{
			Entries.Add({FSlateRect(60, 250, 440, 500), TEXT("プロフィールカード"), TEXT("profile"), TEXT("PROFILE"), Ice});
			Entries.Add({FSlateRect(460, 250, 840, 500), TEXT("実績"), TEXT("trophy"), TEXT("TROPHY"), Gold});
			Entries.Add({FSlateRect(60, 530, 440, 780), TEXT("図鑑"), TEXT("dex"), TEXT("BOOK"), Mint});
			Entries.Add({FSlateRect(460, 530, 840, 780), TEXT("熟練度"), TEXT("mastery"), TEXT("MASTERY"), Fire});
			Entries.Add({FSlateRect(60, 810, 440, 1060), TEXT("カラーエディット"), TEXT("colour"), TEXT("COLOR EDIT"), Violet});
			Entries.Add({FSlateRect(460, 810, 840, 1060), TEXT("キャラクリエイト"), TEXT("mychara"), TEXT("CREATE"), Pink});
			Entries.Add({FSlateRect(60, 1440, 400, 1520), TEXT("モード選択へ"), TEXT("vsback"), TEXT(""), Muted});
			Entries.Add({FSlateRect(60, 1090, 440, 1260), TEXT("ショップ"), TEXT("shop"), TEXT("SHOP"), Gold});
			Entries.Add({FSlateRect(460, 1090, 840, 1260), TEXT("ムービー"), TEXT("movie"), TEXT("MOVIE"), FLinearColor(0.75f, 0.45f, 1.0f, 1.0f)});
			break;
		}
		// (2026-11-25: ショップ joins the top row, four across.)
		Entries.Add({FSlateRect(110, 190, 440, 430), TEXT("プロフィールカード"), TEXT("profile"), TEXT("PROFILE"), Ice});
		Entries.Add({FSlateRect(470, 190, 800, 430), TEXT("実績"), TEXT("trophy"), TEXT("TROPHY"), Gold});
		Entries.Add({FSlateRect(830, 190, 1160, 430), TEXT("図鑑"), TEXT("dex"), TEXT("BOOK"), Mint});
		Entries.Add({FSlateRect(110, 455, 440, 690), TEXT("熟練度"), TEXT("mastery"), TEXT("MASTERY"), Fire});
		Entries.Add({FSlateRect(470, 455, 800, 690), TEXT("カラーエディット"), TEXT("colour"), TEXT("COLOR EDIT"), Violet});
		Entries.Add({FSlateRect(830, 455, 1160, 690), TEXT("キャラクリエイト"), TEXT("mychara"), TEXT("CREATE"), Pink});
		Entries.Add({FSlateRect(110, 718, 400, 790), TEXT("モード選択へ"), TEXT("vsback"), TEXT(""), Muted});
		Entries.Add({FSlateRect(1190, 190, 1490, 430), TEXT("ショップ"), TEXT("shop"), TEXT("SHOP"), FLinearColor(1.0f, 0.78f, 0.2f, 1.0f)});
		// (2026-11-26) The アドベンチャー's scenes again.
		Entries.Add({FSlateRect(1190, 455, 1490, 690), TEXT("ムービー"), TEXT("movie"), TEXT("MOVIE"), FLinearColor(0.75f, 0.45f, 1.0f, 1.0f)});
		break;
	}
	case EChaosImpactScreen::TrainingSetup:
	{
		// (Who plays with which device is decided on the entry screen that follows, by who presses first.)
		const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		if (Controller && Controller->IsPhoneSolo())
		{
			// スマホ版 VS ローカル: one player: against CPUs, or watching them (drawn as the mode menu's tiles).
			if (IsPortraitCanvas())
			{
				Entries.Add({FSlateRect(60, 250, 840, 680), TEXT("CPUと対戦"), TEXT("play"), TEXT("VS CPU"), Fire});
				Entries.Add({FSlateRect(60, 710, 840, 1250), TEXT("観戦"), TEXT("spectate"), TEXT("WATCH"), Ice});
				Entries.Add({FSlateRect(60, 1440, 400, 1520), TEXT("戻る"), TEXT("back"), TEXT(""), Muted});
			}
			else
			{
				Entries.Add({FSlateRect(110, 190, 780, 680), TEXT("CPUと対戦"), TEXT("play"), TEXT("VS CPU"), Fire});
				Entries.Add({FSlateRect(820, 190, 1490, 680), TEXT("観戦"), TEXT("spectate"), TEXT("WATCH"), Ice});
				Entries.Add({FSlateRect(110, 718, 400, 790), TEXT("戻る"), TEXT("back"), TEXT(""), Muted});
			}
			break;
		}
		for (int32 Players = 1; Players <= 4; ++Players)
		{
			const float X = 150.0f + (Players - 1) * 331.0f;
			Entries.Add({FSlateRect(X, 236, X + 305, 626), Players == 1 ? TEXT("PLAYER") : TEXT("PLAYERS"),
				TEXT(""), FString::FromInt(Players), PlayerAccents[Players - 1]});
		}
		if (Controller && Controller->GetPlayFlow() == EChaosImpactPlayFlow::VersusLocal)
		{
			// Watching a CPU match: one player on one screen, so it is picked here, before players and characters.
			Entries.Add({FSlateRect(510, 712, 890, 784), TEXT("観戦"), TEXT("spectate"), TEXT(""), Ice});
		}
		Entries.Add({FSlateRect(150, 716, 470, 780),
			Controller && Controller->GetPlayFlow() == EChaosImpactPlayFlow::VersusLocal ? TEXT("戻る") : TEXT("モード選択へ"),
			TEXT(""), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::VSSelect:
		if (IsPortraitCanvas())
		{
			// Upright: ローカル and 通信 stacked, トーナメント under them, the bar, and the way back at the bottom.
			Entries.Add({FSlateRect(60, 250, 840, 600), TEXT("ローカル"), TEXT(""), TEXT("LOCAL"), Ice});
			Entries.Add({FSlateRect(60, 630, 840, 980), TEXT("通信"), TEXT(""), TEXT("ONLINE"), Fire});
			Entries.Add({FSlateRect(60, 1440, 400, 1520), TEXT("モード選択へ"), TEXT(""), TEXT(""), Muted});
			Entries.Add({FSlateRect(60, 1010, 840, 1120), TEXT("トーナメント"), TEXT("tourney"), TEXT("TOURNAMENT"), Gold});
			Entries.Add({FSlateRect(60, 1140, 840, 1250), TEXT("リプレイ"), TEXT("replay"), TEXT("REPLAY"), FLinearColor(0.66f, 0.46f, 1.0f, 1.0f)});
			break;
		}
		Entries.Add({FSlateRect(110, 190, 560, 680), TEXT("ローカル"), TEXT(""), TEXT("LOCAL"), Ice});
		Entries.Add({FSlateRect(590, 190, 1040, 680), TEXT("通信"), TEXT(""), TEXT("ONLINE"), Fire});
		Entries.Add({FSlateRect(110, 718, 400, 790), TEXT("モード選択へ"), TEXT(""), TEXT(""), Muted});
		// (Index 3, after the back button: the cards' code reads 0 and 1 as before.)
		Entries.Add({FSlateRect(1070, 190, 1490, 425), TEXT("トーナメント"), TEXT("tourney"), TEXT("TOURNAMENT"), Gold});
		// (2026-12-01, index 4) リプレイ under it: the saved replays and the last battle.
		Entries.Add({FSlateRect(1070, 445, 1490, 680), TEXT("リプレイ"), TEXT("replay"), TEXT("REPLAY"), FLinearColor(0.66f, 0.46f, 1.0f, 1.0f)});
		break;
	case EChaosImpactScreen::OnlinePlayers:
	{
		for (int32 Players = 1; Players <= 2; ++Players)
		{
			const float X = 482.0f + (Players - 1) * 331.0f;
			Entries.Add({FSlateRect(X, 236, X + 305, 626), Players == 1 ? TEXT("PLAYER") : TEXT("PLAYERS"),
				TEXT(""), FString::FromInt(Players), PlayerAccents[Players - 1]});
		}
		Entries.Add({FSlateRect(150, 716, 470, 780), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::ControllerAssignment:
	{
		const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const bool bOnlineSetup = Controller && Controller->GetPlayFlow() == EChaosImpactPlayFlow::VersusOnline
			&& Controller->GetControllerAssignmentReturnScreen() == EChaosImpactScreen::OnlinePlayers;
		if (bPhonePanel)
		{
			// (The panel over everything: its とじる the one thing to press.)
			Entries.Add({FSlateRect(1080, 716, 1330, 776), TEXT("とじる"), TEXT("phone_close"), TEXT(""), Muted});
			break;
		}
		FMenuEntry Start{FSlateRect(1030, 712, 1454, 800), TEXT("キャラ選択へ"), TEXT(""), TEXT(""), Gold};
		(void)bOnlineSetup;
		Start.bDisabled = !(Controller && Controller->AreControllerAssignmentsComplete());
		Entries.Add(Start);
		Entries.Add({FSlateRect(146, 724, 470, 788), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		// (2026-11-23) A phone as a controller: its QR code.
		Entries.Add({FSlateRect(690, 724, 1000, 788), TEXT("スマホをつなぐ"), TEXT("phone"), TEXT(""), Ice});
		break;
	}
	case EChaosImpactScreen::SoloReady:
		Entries.Add({FSlateRect(150, 724, 470, 788), TEXT("モード選択へ"), TEXT(""), TEXT(""), Muted});
		Entries.Add({FSlateRect(1010, 714, 1450, 798), TEXT("トレーニングへ"), TEXT(""), TEXT(""), Gold});
		break;
	case EChaosImpactScreen::MultiReady:
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		const AChaosImpactPlayerController* OnlineController =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const bool bPair = OnlineController && OnlineController->GetRequestedLocalPlayerCount() >= 2;
		// In three rows by what they are for. Play: ランダムマッチ 8人 and 1v1 big, 合言葉マッチ over トーナメント beside them.
		// Records and everyone's: 戦績 / ランキング / みんなのカラー. The rest as buttons: 戻る / カラーエディット / 回線チェック / なまえ.
		// (The indices stay as they were: 0 8人, 1 1v1, 2 合言葉, 3 戦績, 4 なまえ, 5 戻る, 6 トーナメント, 7 カラーエディット,
		// 8 回線チェック, 9 みんなのカラー, 10 ランキング.)
		Entries.Add({FSlateRect(110, 196, 560, 470), TEXT("ランダムマッチ 8人"), TEXT("random"), TEXT("8 PLAYERS"), Fire});
		FMenuEntry Duel{FSlateRect(590, 196, 1040, 470), TEXT("ランダムマッチ 1v1"), TEXT("duel"), TEXT("1 VS 1"), Gold};
		Duel.bDisabled = bPair;
		Entries.Add(Duel);
		Entries.Add({FSlateRect(1070, 196, 1490, 325), TEXT("合言葉マッチ"), TEXT("private"), TEXT("ROOM"), Ice});
		Entries.Add({FSlateRect(110, 500, 440, 680), TEXT("戦績"), TEXT("record"), TEXT("RECORD"), Violet});
		Entries.Add({FSlateRect(1100, 718, 1490, 790),
			FString::Printf(TEXT("なまえ  %s%s"), Sessions ? *Sessions->GetPlayerName() : TEXT(""),
				bPair ? TEXT("  ＋(2)") : TEXT("")),
			TEXT(""), TEXT(""), Gold});
		Entries.Add({FSlateRect(110, 718, 370, 790), TEXT("戻る"), TEXT(""), TEXT(""), FLinearColor(0.62f, 0.68f, 0.8f, 1.0f)});
		Entries.Add({FSlateRect(1070, 341, 1490, 470), TEXT("トーナメント"), TEXT("tourney"), TEXT("TOURNAMENT"), Violet});
		Entries.Add({FSlateRect(400, 718, 720, 790), TEXT("カラーエディット"), TEXT("colour_edit"), TEXT(""), Violet});
		Entries.Add({FSlateRect(750, 718, 1070, 790), TEXT("回線チェック"), TEXT("linecheck"), TEXT(""), FLinearColor(0.2f, 0.9f, 0.5f, 1.0f)});
		Entries.Add({FSlateRect(810, 500, 1140, 680), TEXT("みんなのカラー"), TEXT("gallery"), TEXT("GALLERY"), FLinearColor(1.0f, 0.42f, 0.72f, 1.0f)});
		Entries.Add({FSlateRect(460, 500, 790, 680), TEXT("ランキング"), TEXT("ranking"), TEXT("RANKING"), Gold});
		// (2026-11-26, the user) The プロフィールカード, from here too.
		Entries.Add({FSlateRect(1160, 500, 1490, 680), TEXT("プロフィール"), TEXT("profile"), TEXT("PROFILE"), Ice});
		break;
	}
	case EChaosImpactScreen::LineCheck:
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		FMenuEntry Again{FSlateRect(1010, 726, 1490, 800), TEXT("もう一度はかる"), TEXT("again"), TEXT(""), Gold};
		Again.bDisabled = Sessions && Sessions->GetLineCheck().bRunning;
		Entries.Add(Again);
		Entries.Add({FSlateRect(110, 730, 400, 794), TEXT("戻る"), TEXT("back"), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::TourneyList:
	{
		// Every public tournament, the soonest first: its name, when it starts, how it runs and its places.
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		static const TArray<FChaosImpactRoomListing> NoListings;
		const TArray<FChaosImpactRoomListing>& Listings = Sessions ? Sessions->GetRoomListings() : NoListings;
		TourneyRowListing.Reset();
		TArray<int32> Order;
		for (int32 Index = 0; Index < Listings.Num(); ++Index)
		{
			Order.Add(Index);
		}
		Order.Sort([&Listings](const int32 A, const int32 B) { return Listings[A].TourneyStartsUnix < Listings[B].TourneyStartsUnix; });
		const int64 Now = FDateTime::UtcNow().ToUnixTimestamp();
		for (int32 Row = 0; Row < FMath::Min(Order.Num(), 5); ++Row)
		{
			const FChaosImpactRoomListing& Listing = Listings[Order[Row]];
			const bool bRunning = Listing.TourneyState == TEXT("running");
			const bool bDone = Listing.TourneyState == TEXT("done");
			const FDateTime Local = FDateTime::FromUnixTimestamp(Listing.TourneyStartsUnix) + (FDateTime::Now() - FDateTime::UtcNow());
			const int64 Left = Listing.TourneyStartsUnix - Now;
			const FString When = bDone ? FString(TEXT("終了")) : bRunning ? FString(TEXT("開催中（観戦で参加）"))
				: Left <= 0 ? FString::Printf(TEXT("%02d:%02d開始・参加者を待っています"), Local.GetHour(), Local.GetMinute())
				: FString::Printf(TEXT("%02d:%02d開始（あと%d分）"), Local.GetHour(), Local.GetMinute(), static_cast<int32>((Left + 59) / 60));
			const FString Detail = FString::Printf(TEXT("%s  ・  %s  ・  %s%s"), *When, Listing.TourneyMode == 1 ? TEXT("同時進行") : TEXT("1試合ずつ"),
				*Listing.HostName, Listing.TourneyCPUs > 0 ? *FString::Printf(TEXT("  ・  CPU%d人"), Listing.TourneyCPUs) : TEXT(""));
			FMenuEntry Entry{FSlateRect(200, 214 + Row * 92, 1400, 294 + Row * 92),
				Listing.TourneyTitle.IsEmpty() ? Listing.RoomName : Listing.TourneyTitle, Detail,
				bRunning ? FString(TEXT("観戦")) : FString::Printf(TEXT("%d/%d人"), Listing.Members, Listing.TourneyMaxPlayers),
				bRunning ? Gold : bDone ? Muted : Violet};
			Entry.bDisabled = bDone || (!bRunning && Listing.Members >= Listing.TourneyMaxPlayers) || !Sessions->GetJoinBlocker(Listing).IsEmpty();
			Entries.Add(Entry);
			TourneyRowListing.Add(Order[Row]);
		}
		Entries.Add({FSlateRect(1010, 714, 1450, 798), TEXT("大会を作る"), TEXT("create"), TEXT(""), Gold});
		Entries.Add({FSlateRect(560, 724, 960, 788), TEXT("さがしなおす"), TEXT("refresh"), TEXT(""), Ice});
		Entries.Add({FSlateRect(150, 724, 470, 788), TEXT("戻る"), TEXT("back"), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::TourneyCreate:
	{
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		static const FChaosImpactTourneyNotice NoNotice;
		const FChaosImpactTourneyNotice& Notice = Controller ? Controller->GetPendingTourney() : NoNotice;
		const int32 Minutes = Controller ? Controller->GetPendingTourneyMinutes() : 15;
		const FDateTime Start = FDateTime::Now() + FTimespan::FromMinutes(Minutes);
		const FString Rows[] = {
			FString::Printf(TEXT("大会名　%s"), *Notice.Title),
			FString::Printf(TEXT("開始　＜  %02d:%02d（%d分後）  ＞"), Start.GetHour(), (Start.GetMinute() / 1) % 60, Minutes),
			FString::Printf(TEXT("進め方　＜  %s  ＞"), Notice.Mode == 1 ? TEXT("同時進行") : TEXT("1試合ずつ")),
			FString::Printf(TEXT("参加できる人数　＜  %d人まで  ＞"), Notice.MaxPlayers),
			FString::Printf(TEXT("CPU　＜  %d人  ＞"), Notice.CPUs),
			Notice.CPUs <= 0 ? FString(TEXT("CPUの強さ　（CPUなし）"))
				: FString::Printf(TEXT("CPUの強さ　＜  %s  ＞"), Notice.Level < 0 ? TEXT("おまかせ") : ChaosImpactMatch::GetCPULevelName(Notice.Level))};
		const FLinearColor Accents[] = {Paper, Gold, Ice, Fire, Fire, Violet};
		for (int32 Row = 0; Row < 6; ++Row)
		{
			FMenuEntry Entry{FSlateRect(430, 150 + Row * 70, 1170, 210 + Row * 70), Rows[Row], TEXT(""), TEXT(""), Accents[Row]};
			Entry.bDisabled = Row == 5 && Notice.CPUs <= 0;
			Entries.Add(Entry);
		}
		Entries.Add({FSlateRect(1030, 712, 1454, 800), TEXT("大会を作る"), TEXT("create"), TEXT(""), Gold});
		Entries.Add({FSlateRect(146, 724, 470, 788), TEXT("戻る"), TEXT("back"), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::OnlinePrivate:
		Entries.Add({FSlateRect(150, 236, 770, 652), TEXT("部屋をつくる"), TEXT(""), TEXT("CREATE"), Ice});
		Entries.Add({FSlateRect(830, 236, 1450, 652), TEXT("部屋をさがす"), TEXT(""), TEXT("SEARCH"), Fire});
		Entries.Add({FSlateRect(150, 724, 470, 788), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		break;
	case EChaosImpactScreen::OnlineRecord:
		Entries.Add({FSlateRect(150, 724, 470, 788), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		// Under each panel: its last 50 games in detail.
		Entries.Add({FSlateRect(500, 712, 770, 782), TEXT("最近50戦の履歴"), TEXT(""), TEXT(""), Gold});
		Entries.Add({FSlateRect(1180, 712, 1450, 782), TEXT("最近50戦の履歴"), TEXT(""), TEXT(""), Fire});
		break;
	case EChaosImpactScreen::DuelFound:
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		if (Sessions && Sessions->IsQueueMatched())
		{
			// Both said yes: nothing more to choose.
			FMenuEntry Starting{FSlateRect(560, 756, 1040, 832), TEXT("まもなく対戦開始"), TEXT("starting"), TEXT(""), Gold};
			Starting.bDisabled = true;
			Entries.Add(Starting);
			break;
		}
		const bool bAccepted = Sessions && Sessions->GetDuelOffer().bAccepted;
		FMenuEntry Accept{FSlateRect(430, 756, 910, 836), bAccepted ? TEXT("相手の返事を待っています") : TEXT("対戦する"),
			TEXT("accept"), TEXT(""), Gold};
		Accept.bDisabled = bAccepted;
		Entries.Add(Accept);
		Entries.Add({FSlateRect(950, 764, 1210, 828), TEXT("やめる"), TEXT("decline"), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::OnlineName:
	case EChaosImpactScreen::OnlinePassword:
	case EChaosImpactScreen::OnlineRoomName:
		Entries.Add({FSlateRect(1010, 714, 1450, 798), TEXT("決定"), TEXT(""), TEXT(""), Gold});
		Entries.Add({FSlateRect(150, 724, 470, 788), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		break;
	case EChaosImpactScreen::RoomList:
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		static const TArray<FChaosImpactRoomListing> NoListings;
		const TArray<FChaosImpactRoomListing>& Listings = Sessions ? Sessions->GetRoomListings() : NoListings;
		// Each room is a row: its name (Title), host (Detail) and members (Number).
		for (int32 Index = 0; Index < FMath::Min(Listings.Num(), 5); ++Index)
		{
			const FChaosImpactRoomListing& Listing = Listings[Index];
			const bool bWatch = Sessions->WouldJoinAsSpectator(Listing);
			FMenuEntry Row{FSlateRect(250, 232 + Index * 92, 1350, 312 + Index * 92), Listing.RoomName, Listing.HostName,
				bWatch ? FString::Printf(TEXT("観戦 %d/%d"), Listing.Spectators, AChaosImpactGameState::MaxSpectators)
					: FString::Printf(TEXT("%d/%d"), Listing.Members, AChaosImpactGameState::MaxMembers), bWatch ? Gold : Ice};
			Row.bDisabled = !Sessions->GetJoinBlocker(Listing).IsEmpty();
			Entries.Add(Row);
		}
		Entries.Add({FSlateRect(1010, 724, 1450, 800), TEXT("さがしなおす"), TEXT("refresh"), TEXT(""), Gold});
		Entries.Add({FSlateRect(150, 724, 470, 788), TEXT("戻る"), TEXT("back"), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::OnlineStatus:
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		const bool bFailed = Sessions && !Sessions->GetCreateError().IsEmpty();
		Entries.Add({FSlateRect(560, 714, 1040, 798), bFailed ? TEXT("あいことばを変える") : TEXT("やめる"),
			TEXT(""), TEXT(""), bFailed ? Gold : Muted});
		break;
	}
	case EChaosImpactScreen::OnlineConnecting:
	{
		const auto* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		if (Controller && !Controller->IsCheckingOnlineConnection())
		{
			Entries.Add({FSlateRect(400, 714, 780, 798), TEXT("もう一度接続する"), TEXT(""), TEXT(""), Ice});
			Entries.Add({FSlateRect(820, 714, 1200, 798), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		}
		else { Entries.Add({FSlateRect(560, 714, 1040, 798), TEXT("戻る"), TEXT(""), TEXT(""), Muted}); }
		break;
	}

	case EChaosImpactScreen::SoloStageSelect:
		// ステージ1、ステージ2の選択用カードと、戻るボタン
		Entries.Add({ FSlateRect(190, 198, 770, 702), TEXT("ステージ 1"), TEXT(""), TEXT("STAGE 1"), Gold });
		Entries.Add({ FSlateRect(830, 198, 1410, 702), TEXT("ステージ 2"), TEXT(""), TEXT("STAGE 2"), Ice });
		Entries.Add({ FSlateRect(146, 736, 470, 800), TEXT("モード選択へ"), TEXT(""), TEXT(""), Muted });
		break;

	case EChaosImpactScreen::Pause:
	{
		const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		if (!PauseConfirm.IsEmpty())
		{
			// The question's two answers, in its card (いいえ first: a stray press keeps the player where they are).
			Entries.Add({FSlateRect(560, 520, 790, 590), TEXT("いいえ"), TEXT("confirm_no"), TEXT(""), Ice});
			Entries.Add({FSlateRect(810, 520, 1040, 590), TEXT("はい"), TEXT("confirm_yes"), TEXT(""), Fire});
			break;
		}
		if (Controller && Controller->IsInMatchmadeMatch())
		{
			// A ランダムマッチ being played: nothing but going back to it, or 降参.
			Entries.Add({FSlateRect(490, 365, 1110, 427), TEXT("ゲームに戻る"), TEXT("resume"), TEXT(""), Ice});
			Entries.Add({FSlateRect(490, 445, 1110, 507), TEXT("降参する"), TEXT("surrender"), TEXT(""), Fire});
			break;
		}
		if (Controller && Controller->IsOnlineRoom())
		{
			float Y = 285.0f;
			Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("ゲームに戻る"), TEXT("resume"), TEXT(""), Ice});
			// (2026-11-26) Everyone's プロフィールカード.
			Y += 80.0f;
			Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("メンバーのカード"), TEXT("member_cards"), TEXT(""), Gold});
			if (Controller->CanChangeLoadoutInRoom())
			{
				Y += 80.0f;
				Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("キャラを変える"), TEXT("change_character"), TEXT(""), Ice});
				Y += 80.0f;
				Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("名前を変える"), TEXT("change_name"), TEXT(""), Ice});
				if (Controller->IsPrimaryLocalPlayerController())
				{
					Y += 80.0f;
					Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("カラーエディット"), TEXT("colour_edit"), TEXT(""), Violet});
				}
			}
			const AChaosImpactGameState* PauseRoom = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
			if (Controller->CanOpenMatchRulesFromPause())
			{
				Y += 80.0f;
				Entries.Add({FSlateRect(490, Y, 1110, Y + 62),
					PauseRoom && PauseRoom->bRulesDecided ? TEXT("ルールを変える") : TEXT("ルールを決める"),
					TEXT("start_match"), TEXT(""), Gold});
			}
			if (Controller->CanCloseRecruitment())
			{
				Y += 80.0f;
				Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("メンバー募集終了"), TEXT("close_recruit"),
					TEXT(""), Gold});
			}
			if (Controller->CanReopenRecruitment())
			{
				Y += 80.0f;
				Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("メンバー募集を再開"), TEXT("reopen_recruit"),
					TEXT(""), Ice});
			}
			if (Controller->CanRenameRoom())
			{
				Y += 80.0f;
				Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("部屋の名前を変える"), TEXT("rename_room"),
					TEXT(""), Ice});
			}
			Y += 80.0f;
			Entries.Add({FSlateRect(490, Y, 1110, Y + 62), TEXT("設定"), TEXT("settings"), TEXT(""), Violet});
			Y += 80.0f;
			Entries.Add({FSlateRect(490, Y, 1110, Y + 62),
				PauseRoom && PauseRoom->bPublicTournament ? (Controller->IsOnlineRoomHost() ? TEXT("大会を中止する") : TEXT("大会からぬける"))
					: PauseRoom && PauseRoom->IsMatchmade() ? TEXT("部屋をぬける")
					: Controller->IsOnlineRoomHost() ? TEXT("部屋を解散する") : TEXT("部屋をぬける"),
				TEXT("leave"), TEXT(""), Fire});
			// Many choices (a host in the lobby has up to nine): closer together, all on screen under PAUSE.
			if (Entries.Num() > 6)
			{
				const float Step = FMath::Min(80.0f, 600.0f / (Entries.Num() - 1));
				for (int32 Index = 0; Index < Entries.Num(); ++Index)
				{
					const float Top = 240.0f + Index * Step;
					Entries[Index].Rect = FSlateRect(490, Top, 1110, Top + FMath::Min(62.0f, Step - 8.0f));
				}
			}
			break;
		}

		// Solo mode's world map.
		if (Controller && Controller->IsSoloWorldMap())
		{
			Entries.Add({ FSlateRect(490, 245, 1110, 307), TEXT("ゲームに戻る"), TEXT("resume"), TEXT(""), Ice });
			Entries.Add({ FSlateRect(490, 325, 1110, 387), TEXT("ファイル選択へ"), TEXT("goto_solo_title"), TEXT(""), Gold });
			Entries.Add({ FSlateRect(490, 405, 1110, 467), TEXT("モード選択へ"), TEXT("goto_mode"), TEXT(""), Fire });
			Entries.Add({ FSlateRect(490, 485, 1110, 547), TEXT("タイトル画面へ"), TEXT("goto_title"), TEXT(""), Muted });
			Entries.Add({ FSlateRect(490, 565, 1110, 627), TEXT("設定"), TEXT("settings"), TEXT(""), Violet });
			// (2026-11-22) The file's difficulty: each press the next one (カオス once the game has been cleared on any file).
			{
				const UChaosImpactSoloProgress* File = UChaosImpactSoloProgress::Load();
				const int32 Mode = File ? File->Difficulty : ChaosImpactSolo::DifficultyNormal;
				Entries.Add({ FSlateRect(490, 645, 1110, 707), FString::Printf(TEXT("難易度：%s"), ChaosImpactSolo::GetDifficultyName(Mode)),
					TEXT("solo_difficulty"), TEXT(""), Mode >= ChaosImpactSolo::DifficultyHard ? Fire : Ice });
			}
#if !UE_BUILD_SHIPPING
			const UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
			Entries.Add({ FSlateRect(490, 725, 1110, 787), Progress && Progress->bUnlockAll ? TEXT("（開発用）全部ひらくをやめる")
				: TEXT("（開発用）マップを全部ひらく"), TEXT("map_unlock"), TEXT(""), Gold });
			Entries.Add({ FSlateRect(490, 805, 1110, 867), TEXT("（開発用）進行をリセット"), TEXT("map_reset"), TEXT(""), Muted });
#endif
			break;
		}

		// 訓練場: the lesson again, the list, or out.
		if (Controller && AChaosImpactDojo::IsDojoWorld(Controller->GetWorld()))
		{
			// (Two only: back to the lesson, or back to the lesson list.)
			Entries.Add({ FSlateRect(490, 285, 1110, 347), TEXT("再開"), TEXT("resume"), TEXT(""), Ice });
			Entries.Add({ FSlateRect(490, 365, 1110, 427), TEXT("レッスン選択へ戻る"), TEXT("dojo_list"), TEXT(""), Gold });
			break;
		}

		// ★ソロモードプレイ中のポーズメニュー（新規追加分岐）
		if (Controller && Controller->IsSoloMode())
		{
			Entries.Add({ FSlateRect(490, 285, 1110, 347), TEXT("ゲームに戻る"), TEXT("resume"), TEXT(""), Ice });
			Entries.Add({ FSlateRect(490, 365, 1110, 427), TEXT("ステージをやり直す"), TEXT("solo_retry"), TEXT(""), Gold });
			Entries.Add({ FSlateRect(490, 445, 1110, 507), TEXT("ワールドマップへ"), TEXT("solo_world_map"), TEXT(""), Ice });
			Entries.Add({ FSlateRect(490, 525, 1110, 587), TEXT("モード選択へ"), TEXT("goto_mode"), TEXT(""), Fire });
			Entries.Add({ FSlateRect(490, 605, 1110, 667), TEXT("タイトル画面へ"), TEXT("goto_title"), TEXT(""), Muted });
			Entries.Add({ FSlateRect(490, 685, 1110, 747), TEXT("設定"), TEXT("settings"), TEXT(""), Violet });
			break;
		}

		Entries.Add({FSlateRect(490, 245, 1110, 307), TEXT("ゲームに戻る"), TEXT("resume"), TEXT(""), Ice});
		if (Controller && Controller->IsSearchingForRoom())
		{
			// Searching (in this machine's own training, only to wait in): no training settings or retry (the search runs
			// on under them), and stopping it goes back to the online menu it was started from, never on into training. No
			// way to the title or the mode select from here either.
			const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
			Entries.Add({FSlateRect(490, 325, 1110, 387),
				Sessions && Sessions->IsQueueing() ? TEXT("さがすのをやめる") : TEXT("へやをさがすのをやめる"),
				TEXT("stop_search"), TEXT(""), Fire});
			Entries.Add({FSlateRect(490, 405, 1110, 467), TEXT("設定"), TEXT("settings"), TEXT(""), Violet});
			break;
		}
		if (Controller && Controller->ShowsTrainingPauseEntries())
		{
			Entries.Add({FSlateRect(490, 325, 1110, 387), TEXT("トレーニング設定"), TEXT("training_settings"), TEXT(""), Ice});
			Entries.Add({FSlateRect(490, 405, 1110, 467), TEXT("トレーニングをリトライ"), TEXT("training_retry"), TEXT(""), Gold});
		}
		const float Below = Controller && Controller->ShowsTrainingPauseEntries() ? 485.0f : 325.0f;
		if (Controller && Controller->GetPlayFlow() == EChaosImpactPlayFlow::VersusOnline)
		{
			// Back from an online room: the online menu first.
			Entries.Add({FSlateRect(490, Below, 1110, Below + 62), TEXT("オンラインメニューへ"), TEXT("online_menu"), TEXT(""), Gold});
			Entries.Add({FSlateRect(490, Below + 80, 1110, Below + 142), TEXT("モード選択へ"), TEXT("goto_mode"), TEXT(""), Fire});
			Entries.Add({FSlateRect(490, Below + 160, 1110, Below + 222), TEXT("タイトル画面へ"), TEXT("goto_title"), TEXT(""), Muted});
			Entries.Add({FSlateRect(490, Below + 240, 1110, Below + 302), TEXT("設定"), TEXT("settings"), TEXT(""), Violet});
			break;
		}
		Entries.Add({FSlateRect(490, Below, 1110, Below + 62), TEXT("モード選択へ"), TEXT("goto_mode"), TEXT(""), Fire});
		Entries.Add({FSlateRect(490, Below + 80, 1110, Below + 142), TEXT("タイトル画面へ"), TEXT("goto_title"), TEXT(""), Muted});
		Entries.Add({FSlateRect(490, Below + 160, 1110, Below + 222), TEXT("設定"), TEXT("settings"), TEXT(""), Violet});
		break;
	}
	case EChaosImpactScreen::TrainingSettings:
	{
		const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const int32 Players = Controller ? Controller->GetRequestedLocalPlayerCount() : 1;
		const bool bTargets = !Controller || Controller->AreTrainingTargetsEnabled();
		const int32 CPUCount = Controller ? Controller->GetTrainingCPUCount() : 0;
		Entries.Add({FSlateRect(450, 220, 1150, 282),
			FString::Printf(TEXT("プレイヤー人数：%d人"), Players), TEXT(""), TEXT(""), Ice});
		Entries.Add({FSlateRect(450, 300, 1150, 362),
			bTargets ? TEXT("マト：あり") : TEXT("マト：なし"), TEXT(""), TEXT(""), bTargets ? Gold : Muted});
		Entries.Add({FSlateRect(450, 380, 1150, 442),
			FString::Printf(TEXT("CPUプレイヤー：%d体"), CPUCount), TEXT(""), TEXT(""),
			CPUCount > 0 ? Fire : Muted});
		Entries.Add({FSlateRect(450, 575, 1150, 647), TEXT("設定を適用"), TEXT(""), TEXT(""), Gold});
		Entries.Add({FSlateRect(450, 675, 1150, 747), TEXT("ポーズ画面へ戻る"), TEXT(""), TEXT(""), Muted});
		break;
	}
	case EChaosImpactScreen::TrainingOverlay:
	{
		const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		if (bTrainingTeamsOpen && Controller)
		{
			Entries.Add({FSlateRect(78,174,624,223),Controller->AreTrainingTeamsEnabled() ? TEXT("チーム戦：ON") : TEXT("チーム戦：OFF"),TEXT(""),TEXT(""),Gold});
			for (int32 TeamSlot = 0; TeamSlot < 8; ++TeamSlot)
			{
				const bool bCPU = TeamSlot >= 4;
				const int32 Index = TeamSlot % 4;
				const int32 Team = Controller->GetTrainingTeam(bCPU,Index);
				const float Y = 231+TeamSlot*57;
				const FString Label = bCPU ? FString::Printf(TEXT("CPU%d　＜ チーム%d ＞"),Index+1,Team+1) : FString::Printf(TEXT("%dP　＜ チーム%d ＞"),Index+1,Team+1);
				FMenuEntry Row{FSlateRect(78,Y,624,Y+49),Label,TEXT(""),TEXT(""),ChaosImpactMatch::GetTeamColor(Team)};
				Row.bDisabled = !Controller->AreTrainingTeamsEnabled() || Index >= (bCPU ? Controller->GetTrainingCPUCount() : Controller->GetRequestedLocalPlayerCount());
				Entries.Add(Row);
			}
			Entries.Add({FSlateRect(78,687,624,736),TEXT("戻る"),TEXT(""),TEXT(""),Muted});
			break;
		}
		if (bTrainingBallPickerOpen)
		{
			for (int32 Index = 0; Index < ChaosImpactBallTypes::SharedCount; ++Index)
			{
				const EChaosImpactBallType Type = ChaosImpactBallTypes::FromIndex(Index);
				const float X = 78 + (Index % TrainingBallColumns) * 139, Y = 174 + (Index / TrainingBallColumns) * 94;
				Entries.Add({FSlateRect(X,Y,X + 129,Y + 84),ChaosImpactBallTypes::GetDisplayName(Type),
					TEXT("ball_type"),FString::FromInt(Index),ChaosImpactBallTypes::GetColor(Type)});
			}
			Entries.Add({FSlateRect(78,684,624,742),TEXT("戻る"),TEXT("ball_back"),TEXT(""),Muted});
			break;
		}
		const int32 Players = Controller ? Controller->GetRequestedLocalPlayerCount() : 1;
		const bool bTargets = !Controller || Controller->AreTrainingTargetsEnabled();
		const int32 CPUCount = Controller ? Controller->GetTrainingCPUCount() : 0;
		Entries.Add({FSlateRect(78, 238, 624, 292),
			FString::Printf(TEXT("プレイヤー人数：%d人"), Players), TEXT(""), TEXT(""), Ice});
		Entries.Add({FSlateRect(78, 302, 624, 356),
			bTargets ? TEXT("マト：あり") : TEXT("マト：なし"), TEXT(""), TEXT(""), bTargets ? Gold : Muted});
		Entries.Add({FSlateRect(78, 366, 624, 420),
			FString::Printf(TEXT("CPUプレイヤー：%d体"), CPUCount), TEXT(""), TEXT(""),
			CPUCount > 0 ? Fire : Muted});
		const EChaosImpactBallType SummonType = Controller
				? Controller->GetTrainingSummonBallType() : EChaosImpactBallType::Fire;
			const FLinearColor SummonAccent = SummonType == EChaosImpactBallType::Fire ? Fire
				: SummonType == EChaosImpactBallType::Ice ? Ice
				: SummonType == EChaosImpactBallType::Normal ? Gold : ChaosImpactBallTypes::GetColor(SummonType);
			Entries.Add({FSlateRect(78, 430, 624, 484),
				FString::Printf(TEXT("ボール一覧：%s"), ChaosImpactBallTypes::GetDisplayName(SummonType)),
				TEXT(""), TEXT(""), SummonAccent});
			Entries.Add({FSlateRect(78, 494, 624, 548), TEXT("ボールを呼び出す"), TEXT(""), TEXT(""), SummonAccent});
		Entries.Add({FSlateRect(78, 558, 624, 612), Controller && Controller->IsTrainingShoulderCameraEnabled()
			? TEXT("カメラ：肩越し（試験）") : TEXT("カメラ：見下ろし"), TEXT(""), TEXT(""), Ice});
		Entries.Add({FSlateRect(78, 622, 624, 676), TEXT("チーム設定"), TEXT(""), TEXT(""), Gold});
		Entries.Add({FSlateRect(78, 686, 624, 740), TEXT("トレーニングをリセット"), TEXT(""), TEXT(""), Fire});
		Entries.Add({FSlateRect(78, 750, 624, 804), TEXT("閉じる"), TEXT(""), TEXT(""), Muted});
		for (int32 I = 0; I < Entries.Num(); ++I) { Entries[I].Rect = FSlateRect(78,174+I*57,624,223+I*57); }
		break;
	}
	case EChaosImpactScreen::MatchRules:
	if (bBallSwitch)
	{
		// ボールスイッチ: every ball, the normal one first, in two rows of nine (Number: the kind), then すべてオン, もどる and
		// すべてオフ (in that order after the tiles; drawn もどる, すべてオン, すべてオフ from the left).
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const TArray<EChaosImpactBallType> Kinds = ChaosImpactBallSwitch::GetSwitchable();
		const bool bUprightSwitch = IsPortraitCanvas();
		for (int32 Index = 0; Index < Kinds.Num(); ++Index)
		{
			// (Upright: five to a row.)
			const float Left = bUprightSwitch ? 60.0f + (Index % 5) * 162.0f : 110.0f + (Index % BallSwitchColumns) * 154.0f - (Index / BallSwitchColumns) * 22.0f * 0.06f;
			const float Top = bUprightSwitch ? 290.0f + (Index / 5) * 230.0f : 214.0f + (Index / BallSwitchColumns) * 222.0f;
			const bool bOn = !Controller || ChaosImpactBallSwitch::IsOn(Controller->GetPendingMatchRules(), Kinds[Index]);
			Entries.Add({FSlateRect(Left, Top, Left + 142.0f, Top + 200.0f), ChaosImpactBallTypes::GetDisplayName(Kinds[Index]), TEXT("ball"),
				FString::FromInt(static_cast<int32>(Kinds[Index])), bOn ? ChaosImpactBallTypes::GetColor(Kinds[Index]) : Muted});
		}
		Entries.Add({bUprightSwitch ? FSlateRect(310, 1450, 590, 1514) : FSlateRect(430, 726, 800, 790), TEXT("すべてオン"), TEXT("all_on"), TEXT(""), Gold});
		Entries.Add({bUprightSwitch ? FSlateRect(60, 1450, 290, 1514) : FSlateRect(110, 726, 400, 790), TEXT("もどる"), TEXT("switch_back"), TEXT(""), Muted});
		// With every ball off there is no way back: もどる greyed out (and B / Esc refused).
		Entries.Last().bDisabled = Controller && ChaosImpactBallSwitch::IsNoneOn(Controller->GetPendingMatchRules());
		Entries.Add({bUprightSwitch ? FSlateRect(610, 1450, 840, 1514) : FSlateRect(830, 726, 1200, 790), TEXT("すべてオフ"), TEXT("all_off"), TEXT(""), Muted});
		break;
	}
	if (bModePicker)
	{
		// Every kind of match, in rows by kind (バトル / バトルロイヤル / そのほか / パーティ): Number its mode, greyed out with
		// the reason when it cannot be chosen here.
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		// (2026-11-23, the user: the tournaments moved down beside the leagues, a row of their own: 大会.)
		static const int32 Grid[ModePickerRows][4] = {{0, 1, 2, 3}, {6, 7, 8, 9}, {4, 5, -1, -1}, {11, 12, 13, 14},
			{10, AChaosImpactPlayerController::TournamentAllAtOnceChoice, AChaosImpactPlayerController::LeagueOneAtATimeChoice,
				AChaosImpactPlayerController::LeagueAllAtOnceChoice}};
		// (Upright: each kind under its own heading, two to a row.)
		const bool bUprightPicker = IsPortraitCanvas();
		float UprightY = 220.0f;
		for (int32 GridRow = 0; GridRow < ModePickerRows; ++GridRow)
		{
			ModePickerHeadY[GridRow] = UprightY;
			int32 InRow = 0;
			for (int32 Column = 0; Column < 4; ++Column) { InRow += Grid[GridRow][Column] >= 0 ? 1 : 0; }
			// (Upright: five kinds now, so each a little shorter to stay above もどる.)
			const float RowsTop = UprightY + 40.0f;
			UprightY = RowsTop + ((InRow + 1) / 2) * 104.0f + 12.0f;
			for (int32 Column = 0; Column < 4; ++Column)
			{
				const int32 Mode = Grid[GridRow][Column];
				if (Mode < 0)
				{
					continue;
				}
				FChaosImpactMatchRules Kind;
				AChaosImpactPlayerController::ApplyMatchMode(Kind, Mode);
				const float Left = bUprightPicker ? 60.0f + (Column % 2) * 400.0f : 300.0f + Column * 300.0f - GridRow * ModePickerStep * 0.1f;
				const float Top = bUprightPicker ? RowsTop + (Column / 2) * 104.0f : ModePickerTop + GridRow * ModePickerStep;
				// (Short names: the row says which kind it is.)
				static const TCHAR* Names[] = {TEXT("個人戦"), TEXT("2チーム"), TEXT("3チーム"), TEXT("4チーム"), TEXT("クラッシュボール"),
					TEXT("デュエル 1対1"), TEXT("個人戦"), TEXT("2チーム"), TEXT("3チーム"), TEXT("4チーム"), TEXT("トーナメント 1試合ずつ"),
					TEXT("ルビーラッシュ"), TEXT("クラウンキープ"), TEXT("ゾンビドッジ"), TEXT("爆弾ドッジ"), TEXT("トーナメント 同時進行"),
					TEXT("リーグ戦 1試合ずつ"), TEXT("リーグ戦 同時進行")};
				static_assert(UE_ARRAY_COUNT(Names) == AChaosImpactPlayerController::LastModeChoice + 1);
				FMenuEntry Tile{FSlateRect(Left, Top, Left + (bUprightPicker ? 380.0f : 284.0f), Top + (bUprightPicker ? 94.0f : ModePickerTile)), Names[Mode],
					TEXT("mode"), FString::FromInt(Mode), ModePickerRowColor(GridRow)};
				Tile.bDisabled = Controller && !Controller->GetMatchModeBlocker(AChaosImpactPlayerController::GetChoiceMode(Mode)).IsEmpty();
				Entries.Add(Tile);
			}
		}
		Entries.Add({bUprightPicker ? FSlateRect(60, 1480, 330, 1548) : FSlateRect(110, 726, 400, 790), TEXT("もどる"), TEXT("picker_back"), TEXT(""), Muted});
		break;
	}
	else
	{
		// Four rows of a setting each (its name, its value between ◀ ▶; "fixed" when this rule decides it), then 決定 and
		// 戻る. Title: the setting, Number: its value, Detail: "fixed" when it cannot be changed.
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const FChaosImpactMatchRules Rules = Controller ? Controller->GetPendingMatchRules() : FChaosImpactMatchRules();
		// (With the fifth row, 合体ボール, the rows sit a little closer, so all five stay above the count of players under them.)
		// (2026-11-26: and a sixth, the BGM, with its 試聴: six rows closer still.)
		const bool bFiveRows = Controller && Controller->CanChooseFusionRule();
		// (Upright: the rows across the whole width, lower under the heading.)
		const bool bUprightRules = IsPortraitCanvas();
		const float RowStep = bUprightRules ? 88.0f : bFiveRows ? 64.0f : 92.0f;
		const float RowHeight = bUprightRules ? 76.0f : bFiveRows ? 56.0f : 76.0f;
		const float RowTop = bUprightRules ? 236.0f : bFiveRows ? 188.0f : 200.0f;
		const float RowLeft = bUprightRules ? 64.0f : 110.0f;
		const float RowRight = bUprightRules ? 836.0f : 880.0f;
		const auto Row = [this, RowStep, RowHeight, RowTop, RowLeft, RowRight](const int32 Index, const TCHAR* Label, const FString& Value,
			const FLinearColor& Accent, const bool bFixed)
		{
			const float Top = RowTop + Index * RowStep;
			FMenuEntry Entry{FSlateRect(RowLeft - Index * RowStep * 0.12f, Top, RowRight - Index * RowStep * 0.12f, Top + RowHeight), Label,
				bFixed ? TEXT("fixed") : TEXT(""), Value, Accent};
			Entry.bDisabled = bFixed;
			Entries.Add(Entry);
		};
		// 0: how long (a tournament: how it runs).
		if (Rules.bTournament)
		{
			Row(0, TEXT("進め方"), FString(Rules.Tournament.Mode == EChaosImpactTournamentMode::Simultaneous ? TEXT("同時進行") : TEXT("1試合ずつ"))
				+ (Rules.Tournament.bPlacementMatches ? TEXT("・順位決定戦あり") : TEXT("")) + (Rules.Tournament.bLeague ? TEXT("・総当たり") : TEXT("")), Ice, false);
		}
		else if (Rules.bDuel)
		{
			Row(0, TEXT("試合時間"), FString::Printf(TEXT("1ラウンド%d秒"), FMath::RoundToInt(ChaosImpactMatch::DuelRoundSeconds)), Ice, true);
		}
		else if (Rules.bBattleRoyale)
		{
			Row(0, TEXT("試合時間"), FString::Printf(TEXT("%d分"), ChaosImpactMatch::RoyaleMinutes), Ice, true);
		}
		else if (Rules.IsBombDodge())
		{
			// (No bell: the row chooses the fuse instead.)
			Row(0, TEXT("爆発まで"), ChaosImpactMatch::DescribeBombFuse(Rules.BombFuse), Ice, false);
		}
		else
		{
			Row(0, TEXT("試合時間"), FString::Printf(TEXT("%d分"), Rules.Minutes), Ice, Rules.bCrashBall);
		}
		// 1: the rule itself.
		Row(1, TEXT("ルール"), ChaosImpactMatch::DescribeRule(Rules).Replace(TEXT("  "), TEXT(" ")),
			Rules.IsParty() ? ChaosImpactParty::GetRuleColor(Rules) : Rules.bTournament ? Violet : Rules.bDuel ? Ice : Rules.bCrashBall ? Violet
				: Rules.IsTeamBattle() ? Gold : Fire, false);
		// 2: the CPUs (the duel: one player faces a CPU, two face each other).
		if (Rules.bTournament)
		{
			Row(2, TEXT("CPU"), FString::Printf(TEXT("%d人"), Rules.Tournament.CPUs.Num()), Rules.Tournament.CPUs.IsEmpty() ? Muted : Fire, false);
		}
		else if (Rules.bDuel)
		{
			Row(2, TEXT("相手"), Rules.CPUCount > 0 ? TEXT("CPU") : TEXT("プレイヤー同士"), Fire, true);
		}
		else
		{
			Row(2, TEXT("CPU"), FString::Printf(TEXT("%d人"), Rules.CPUCount), Rules.CPUCount > 0 ? Fire : Muted, false);
		}
		// 3: how strong (only with CPUs; otherwise greyed out and skipped by the cursor).
		const FLinearColor StrengthColor = Rules.CPULevel == ChaosImpactMatch::CPULevelWeak ? Ice
			: Rules.CPULevel == ChaosImpactMatch::CPULevelNormal ? Gold
			: Rules.CPULevel == ChaosImpactMatch::CPULevelStrong ? Fire : FLinearColor(0.78f, 0.36f, 1.0f, 1.0f);
		if (Rules.bTournament)
		{
			const int32 Level = Rules.Tournament.CPUs.IsEmpty() ? INDEX_NONE : Rules.Tournament.CPUs[0].Level;
			Row(3, TEXT("CPUの強さ"), Rules.Tournament.CPUs.IsEmpty() ? TEXT("CPUなし") : Level < 0 ? TEXT("おまかせ") : ChaosImpactMatch::GetCPULevelName(Level),
				StrengthColor, false);
			Entries.Last().bDisabled = Rules.Tournament.CPUs.IsEmpty();
		}
		else
		{
			Row(3, TEXT("CPUの強さ"), Rules.CPUCount > 0 ? ChaosImpactMatch::GetCPULevelName(Rules.CPULevel) : TEXT("CPUなし"), StrengthColor, false);
			Entries.Last().bDisabled = Rules.CPUCount <= 0;
		}
		Entries.Add({bUprightRules ? FSlateRect(470, 1420, 840, 1500) : FSlateRect(1010, 718, 1490, 800), Rules.bDuel ? TEXT("試合開始") : TEXT("決定"), TEXT(""),
			TEXT(""), Gold});
		Entries.Add({bUprightRules ? FSlateRect(60, 1516, 320, 1580) : FSlateRect(110, 726, 400, 790), TEXT("戻る"), TEXT(""), TEXT(""), Muted});
		// (Index 6, after 決定 and 戻る: their indices stay as they were.)
		const int32 On = ChaosImpactBallSwitch::CountOn(Rules);
		const int32 All = ChaosImpactBallSwitch::GetSwitchable().Num();
		Entries.Add({bUprightRules ? FSlateRect(60, 1426, 450, 1494) : FSlateRect(430, 726, 980, 790), On >= All ? FString(TEXT("ボールスイッチ（すべてオン）"))
			: FString::Printf(TEXT("ボールスイッチ（%d / %d）"), On, All), TEXT("ball_switch"), TEXT(""), Violet});
		// (Index 7: the fifth row, 合体ボール, where it can be chosen: local matches and 合言葉 rooms.)
		if (Controller && Controller->CanChooseFusionRule())
		{
			Row(4, TEXT("合体ボール"), Rules.bFusionBalls ? TEXT("あり") : TEXT("なし"), Rules.bFusionBalls ? Gold : Muted, false);
			// (Index 8, 2026-11-26: the battle's music, ランダム or one of them; index 9 beside it: 試聴 of the one shown.)
			Row(5, TEXT("BGM"), UChaosImpactMusic::GetBattleSongName(Rules.BattleSong), Rules.BattleSong < 0 ? Muted : Ice, false);
			FMenuEntry& Song = Entries.Last();
			const float ListenW = bUprightRules ? 170.0f : 150.0f;
			const FSlateRect SongRow = Song.Rect;
			Song.Rect.Right -= ListenW + 12.0f;
			const bool bListening = UChaosImpactMusic::GetBattlePreview(Controller) >= 0;
			Entries.Add({FSlateRect(SongRow.Right - ListenW, SongRow.Top, SongRow.Right, SongRow.Bottom), bListening ? TEXT("停止") : TEXT("試聴"),
				TEXT("listen"), TEXT(""), bListening ? Fire : Violet});
		}
		break;
	}
	case EChaosImpactScreen::StageSelect:
	{
		// The stages' cards (StageIndex order) and おまかせ after them, then the way back and このステージで決定.
		const bool bDuelCards = IsDuelStageSelect();
		const int32 Stages = bDuelCards ? ChaosImpactMatch::DuelStageCount : ChaosImpactMatch::StageCount;
		const FLinearColor StageAccents[] = {Gold, Ice, Fire, Violet, Fire, Ice, Paper, Gold, Violet, Ice, Fire, Gold};
		for (int32 Index = 0; Index <= Stages; ++Index)
		{
			const bool bRandom = Index == Stages;
			Entries.Add({StageSelectLayout::Thumb(Index, IsPortraitCanvas()),
				bRandom ? FString(TEXT("おまかせ")) : bDuelCards ? FString(ChaosImpactMatch::GetDuelStageName(Index)) : ChaosImpactMatch::GetStageLabel(Index), TEXT("stage"),
				bRandom ? FString(TEXT("RANDOM")) : bDuelCards ? FString::Printf(TEXT("1v1 STAGE %d"), Index + 1) : FString::Printf(TEXT("STAGE %d"), Index + 1),
				bRandom ? Muted : StageAccents[Index % UE_ARRAY_COUNT(StageAccents)]});
		}
		Entries.Add({StageSelectLayout::Back(IsPortraitCanvas()), TEXT("ルールへ戻る"), TEXT("stageback"), TEXT(""), Muted});
		Entries.Add({StageSelectLayout::Confirm(IsPortraitCanvas()), TEXT("このステージで決定"), TEXT("stagego"), TEXT(""), Gold});
		break;
	}
	case EChaosImpactScreen::TeamSelect:
	{
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const bool bCanStart = Controller && Controller->CanStartVersusMatch();
		FMenuEntry Start{FSlateRect(1030, 712, 1454, 800), bCanStart ? TEXT("試合開始") : TEXT("ホスト待ち"),
			TEXT(""), TEXT(""), Gold};
		Start.bDisabled = !bCanStart;
		Entries.Add(Start);
		if (bCanStart)
		{
			Entries.Add({FSlateRect(146, 724, 470, 788), TEXT("ルール変更"), TEXT(""), TEXT(""), Muted});
		}
		break;
	}
	case EChaosImpactScreen::MatchEnd:
	{
		// On the podium any button goes on (no choices yet); under the numbers, a rematch (local) or the lobby (online).
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const UChaosImpactResultsView* Results = Controller ? Controller->GetResultsView() : nullptr;
		if (Results && Results->GetPage() == 0)
		{
			break;
		}
		if (Results)
		{
			// The numbers: each row picks whose line the graph shows; an arrow at the edge goes to the awards and back.
			if (Results->GetStatsTab() == 0)
			{
				const TArray<FChaosImpactResultEntry>& Rows = Results->GetData().Entries;
				for (int32 Row = 0; Row < Rows.Num(); ++Row)
				{
					Entries.Add({UChaosImpactResultsView::GetStatsRowRect(Row, Rows.Num()), Rows[Row].Name, TEXT("row"),
						FString::FromInt(Row), Rows[Row].Color});
				}
				if (UChaosImpactResultsView::bAwardsEnabled)
				{
					Entries.Add({UChaosImpactResultsView::GetTabArrowRect(0), TEXT("アワード"), TEXT("awards"), TEXT(""), Gold});
				}
			}
			else
			{
				Entries.Add({UChaosImpactResultsView::GetTabArrowRect(1), TEXT("成績"), TEXT("stats"), TEXT(""), Ice});
			}
		}
		const AChaosImpactGameState* EndRoom = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
		if (Controller && Controller->IsOnlineRoom() && EndRoom && EndRoom->IsMatchmade())
		{
			// A matched room ends here: the same two again (1v1, both asking), search again, or the online menu.
			const bool bDuel = EndRoom->Matchmade == EChaosImpactMatchmade::Duel;
			if (bDuel)
			{
				bool bAsked = false;
				const bool bHere = Controller->IsRematchOpponentHere(bAsked);
				const bool bMine = Controller->HasRequestedRematch();
				// (The same two play three games at most: two rematches.)
				const bool bNoMore = !EndRoom->CanRematchAgain();
				FMenuEntry Rematch{FSlateRect(230, 776, 630, 846), bNoMore ? TEXT("再戦は2回まで") : !bHere ? TEXT("相手は抜けました")
					: bMine ? TEXT("相手の入力を待っています") : bAsked ? TEXT("再戦する（相手はOK）") : TEXT("同じ相手と再戦"),
					TEXT("rematch_vote"), TEXT(""), Gold};
				Rematch.bDisabled = bNoMore || !bHere || bMine;
				Entries.Add(Rematch);
			}
			// Asked for the rematch (and the other player still here): nothing else until they answer (leaving now left
			// them waiting for someone gone).
			bool bAskedHere = false;
			const bool bWaitingForRematch = bDuel && Controller->HasRequestedRematch() && Controller->IsRematchOpponentHere(bAskedHere);
			if (bWaitingForRematch)
			{
				for (FMenuEntry& Earlier : Entries)
				{
					if (Earlier.Detail == TEXT("awards") || Earlier.Detail == TEXT("stats")) { Earlier.bDisabled = true; }
				}
			}
			FMenuEntry SearchAgain{bDuel ? FSlateRect(670, 776, 1070, 846) : FSlateRect(390, 776, 790, 846), TEXT("もう一度さがす"),
				TEXT("search_again"), TEXT(""), bDuel ? Ice : Gold};
			SearchAgain.bDisabled = bWaitingForRematch;
			Entries.Add(SearchAgain);
			FMenuEntry ToMenu{bDuel ? FSlateRect(1110, 776, 1510, 846) : FSlateRect(830, 776, 1230, 846), TEXT("メニューへ"),
				TEXT("online_menu"), TEXT(""), Muted};
			ToMenu.bDisabled = bWaitingForRematch;
			Entries.Add(ToMenu);
		}
		else if (Controller && Controller->IsOnlineRoom())
		{
			Entries.Add({FSlateRect(600, 776, 1000, 846), TEXT("ロビーへもどる"), TEXT("lobby"), TEXT(""), Gold});
		}
		else
		{
			Entries.Add({FSlateRect(230, 776, 630, 846), TEXT("もう一度"), TEXT("rematch"), TEXT(""), Gold});
			Entries.Add({FSlateRect(670, 776, 1070, 846), TEXT("ルールを変える"), TEXT("rules"), TEXT(""), Ice});
			Entries.Add({FSlateRect(1110, 776, 1510, 846), TEXT("メニューへ"), TEXT("menu"), TEXT(""), Muted});
		}
		// (2026-12-01) リプレイ: the battle just played kept (its recording ends a moment after the results come up).
		if (const UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this))
		{
			FChaosImpactReplayInfo Last;
			const bool bReady = !Replays->IsRecording() && Replays->GetLast(Last);
			if (Replays->IsRecording() || bReady)
			{
				const bool bSaved = bReady && Last.bSaved;
				const bool bFull = bReady && !bSaved && Replays->ListSaved().Num() >= UChaosImpactReplaySubsystem::MaxSaved;
				FMenuEntry Save{FSlateRect(0, 776, 0, 846), !bReady ? TEXT("リプレイ準備中") : bSaved ? TEXT("リプレイ保存ずみ")
					: bFull ? TEXT("保存がいっぱい（30件）") : TEXT("リプレイを保存"), TEXT("replay_save"), TEXT(""), Ice};
				Save.bDisabled = !bReady || bSaved || bFull;
				Entries.Add(Save);
				// The choices along the bottom, now one more: spread evenly over the same width.
				TArray<int32> Row;
				for (int32 Index = 0; Index < Entries.Num(); ++Index)
				{
					const FString& Kind = Entries[Index].Detail;
					if (Kind != TEXT("row") && Kind != TEXT("awards") && Kind != TEXT("stats"))
					{
						Row.Add(Index);
					}
				}
				const float Left = 230.0f, Right = 1510.0f, Gap = 30.0f;
				const float Width = (Right - Left - Gap * (Row.Num() - 1)) / FMath::Max(Row.Num(), 1);
				for (int32 Place = 0; Place < Row.Num(); ++Place)
				{
					const float X = Left + Place * (Width + Gap);
					Entries[Row[Place]].Rect = FSlateRect(X, 776.0f, X + Width, 846.0f);
				}
			}
		}
		break;
	}
	default:
		break;
	}
	if (Screen == EChaosImpactScreen::MatchEnd && IsPortraitCanvas() && !Entries.IsEmpty())
	{
		// Upright: the rows where the results draw them (the table moved to the top), the choices big at the foot: the
		// first across, the rest two to a row under it.
		TArray<int32> Choices;
		const AChaosImpactPlayerController* EndController = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const UChaosImpactResultsView* EndResults = EndController ? EndController->GetResultsView() : nullptr;
		const int32 RowCount = EndResults ? EndResults->GetData().Entries.Num() : 1;
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			FMenuEntry& Entry = Entries[Index];
			if (Entry.Detail == TEXT("row"))
			{
				Entry.Rect = UChaosImpactResultsView::ToUprightTable(Entry.Rect, RowCount);
			}
			else if (Entry.Detail == TEXT("awards"))
			{
				Entry.Rect = FSlateRect(826.0f, 220.0f, 894.0f, 460.0f);
			}
			else if (Entry.Detail == TEXT("stats"))
			{
				Entry.Rect = FSlateRect(6.0f, 220.0f, 74.0f, 460.0f);
			}
			else
			{
				Choices.Add(Index);
			}
		}
		const float Foot = 1530.0f, Height = 84.0f, Gap = 14.0f;
		const int32 Under = Choices.Num() - (Choices.Num() % 2 == 1 ? 1 : 0);
		const int32 UnderRows = Under / 2;
		for (int32 Place = 0; Place < Choices.Num(); ++Place)
		{
			FSlateRect& Rect = Entries[Choices[Place]].Rect;
			if (Choices.Num() % 2 == 1 && Place == 0)
			{
				const float Top = Foot - (UnderRows + 1) * (Height + Gap) + Gap;
				Rect = FSlateRect(60.0f, Top, 840.0f, Top + Height);
				continue;
			}
			const int32 Pair = Place - (Choices.Num() % 2 == 1 ? 1 : 0);
			const float Top = Foot - (UnderRows - Pair / 2) * (Height + Gap) + Gap;
			const float Left = Pair % 2 == 0 ? 60.0f : 457.0f;
			Rect = FSlateRect(Left, Top, Left + 383.0f, Top + Height);
		}
	}
	if (Screen == EChaosImpactScreen::Pause && PauseConfirm.IsEmpty() && !Entries.IsEmpty() && IsPortraitCanvas())
	{
		// Upright: the items down the screen under PAUSE, a thumb's room apart, leaning with the panel's edge.
		const int32 Count = Entries.Num();
		const float Step = FMath::Min(108.0f, 1120.0f / Count);
		const float Height = FMath::Min(86.0f, Step - 14.0f);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Top = 330.0f + Index * Step;
			const float Lean = (Top - 330.0f) * 0.05f;
			Entries[Index].Rect = FSlateRect(70.0f - Lean, Top, 790.0f - Lean, Top + Height);
		}
	}
	else if (Screen == EChaosImpactScreen::Pause && !PauseConfirm.IsEmpty() && IsPortraitCanvas())
	{
		// Upright: the answers under the question's card, in the middle of the screen.
		for (FMenuEntry& Entry : Entries)
		{
			Entry.Rect = FSlateRect(Entry.Rect.Left - 350.0f, Entry.Rect.Top + 330.0f, Entry.Rect.Right - 350.0f, Entry.Rect.Bottom + 340.0f);
		}
	}
	else if (Screen == EChaosImpactScreen::Pause && PauseConfirm.IsEmpty() && !Entries.IsEmpty() && IsPhoneLayout())
	{
		// スマホ版, held sideways: the items down the left panel, taller (a thumb's room) and further apart.
		const int32 Count = Entries.Num();
		const float Step = FMath::Min(86.0f, 600.0f / Count);
		const float Height = FMath::Min(72.0f, Step - 10.0f);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Top = 256.0f + Index * Step;
			const float Lean = (Top - 256.0f) * 0.178f;
			Entries[Index].Rect = FSlateRect(150.0f - Lean, Top, 690.0f - Lean, Top + Height);
		}
	}
	else if (Screen == EChaosImpactScreen::Pause && PauseConfirm.IsEmpty() && !Entries.IsEmpty())
	{
		// The pause menu: its items down the left panel, closer together the more there are.
		const int32 Count = Entries.Num();
		const float Step = FMath::Min(74.0f, 560.0f / Count);
		const float Height = FMath::Min(60.0f, Step - 10.0f);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Top = 272.0f + Index * Step;
			// (Following the panel's slanted edge.)
			const float Lean = (Top - 272.0f) * 0.178f;
			Entries[Index].Rect = FSlateRect(150.0f - Lean, Top, 660.0f - Lean, Top + Height);
		}
	}
	if (IsPhoneLayout() && IsOnlineMenuScreen(Screen))
	{
		PlaceOnlineEntriesForPhone();
	}
}

void UChaosImpactMenuWidget::PlaceOnlineEntriesForPhone()
{
	// スマホ版 (2026-11-18). Sideways: the PC's places, the bottom row taller (a thumb's height, its words bigger).
	// Upright: each screen laid out down the narrow screen, 戻る at the bottom left and what goes on at the bottom right.
	const FSlateRect BackRect(60.0f, 1440.0f, 440.0f, 1530.0f);
	const FSlateRect GoRect(460.0f, 1440.0f, 840.0f, 1530.0f);
	if (!IsPortraitCanvas())
	{
		// (MATCH FOUND keeps its buttons under its cards.)
		for (FMenuEntry& Entry : Entries)
		{
			if (Entry.Rect.Top >= 700.0f && Screen != EChaosImpactScreen::DuelFound)
			{
				Entry.Rect = FSlateRect(Entry.Rect.Left, 700.0f, Entry.Rect.Right, 800.0f);
			}
		}
		return;
	}
	const auto IsBack = [](const FMenuEntry& Entry)
	{
		return Entry.Title == TEXT("戻る") || Entry.Detail == TEXT("back");
	};
	switch (Screen)
	{
	case EChaosImpactScreen::MultiReady:
		if (Entries.Num() == 12)
		{
			// 8人 and 1v1 big; 合言葉 and トーナメント; 戦績 / ランキング / みんなのカラー / プロフィール; カラーエディット and 回線チェック;
			// 戻る and なまえ at the bottom.
			const FSlateRect Places[] = {FSlateRect(60, 380, 840, 620), FSlateRect(60, 640, 840, 880), FSlateRect(60, 900, 440, 1070),
				FSlateRect(60, 1090, 245, 1270), FSlateRect(460, 1440, 840, 1530), BackRect, FSlateRect(460, 900, 840, 1070),
				FSlateRect(60, 1290, 440, 1390), FSlateRect(460, 1290, 840, 1390), FSlateRect(455, 1090, 640, 1270), FSlateRect(258, 1090, 443, 1270),
				FSlateRect(655, 1090, 840, 1270)};
			for (int32 Index = 0; Index < 12; ++Index)
			{
				Entries[Index].Rect = Places[Index];
			}
		}
		break;
	case EChaosImpactScreen::OnlinePrivate:
		if (Entries.Num() == 3)
		{
			Entries[0].Rect = FSlateRect(60, 320, 840, 820);
			Entries[1].Rect = FSlateRect(60, 860, 840, 1360);
			Entries[2].Rect = BackRect;
		}
		break;
	case EChaosImpactScreen::OnlineRecord:
		if (Entries.Num() == 3)
		{
			// Under each panel (one above the other), its last 50 games.
			Entries[0].Rect = BackRect;
			Entries[1].Rect = FSlateRect(140, 762, 760, 840);
			Entries[2].Rect = FSlateRect(140, 1342, 760, 1420);
		}
		break;
	case EChaosImpactScreen::TourneyCreate:
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			FMenuEntry& Entry = Entries[Index];
			if (IsBack(Entry)) { Entry.Rect = BackRect; }
			else if (Entry.Detail == TEXT("create")) { Entry.Rect = GoRect; }
			else { Entry.Rect = FSlateRect(60.0f, 290.0f + Index * 106.0f, 840.0f, 380.0f + Index * 106.0f); }
		}
		break;
	case EChaosImpactScreen::RoomList:
	case EChaosImpactScreen::TourneyList:
	{
		int32 Row = 0;
		for (FMenuEntry& Entry : Entries)
		{
			if (IsBack(Entry)) { Entry.Rect = BackRect; }
			else if (Entry.Detail == TEXT("create")) { Entry.Rect = GoRect; }
			else if (Entry.Detail == TEXT("refresh"))
			{
				Entry.Rect = Screen == EChaosImpactScreen::RoomList ? GoRect : FSlateRect(60.0f, 1340.0f, 840.0f, 1420.0f);
			}
			else
			{
				// A room / a tournament: a tall row each, the whole width.
				Entry.Rect = FSlateRect(40.0f, 330.0f + Row * 150.0f, 860.0f, 460.0f + Row * 150.0f);
				++Row;
			}
		}
		break;
	}
	case EChaosImpactScreen::DuelFound:
		for (FMenuEntry& Entry : Entries)
		{
			Entry.Rect = Entry.Detail == TEXT("accept") ? GoRect : Entry.Detail == TEXT("decline") ? BackRect : FSlateRect(150.0f, 1440.0f, 750.0f, 1530.0f);
		}
		break;
	default:
		// The rest: 戻る bottom left, the other at the bottom right (or alone in the middle).
		if (Entries.Num() == 1)
		{
			Entries[0].Rect = FSlateRect(150.0f, 1440.0f, 750.0f, 1530.0f);
			break;
		}
		for (FMenuEntry& Entry : Entries)
		{
			Entry.Rect = IsBack(Entry) ? BackRect : GoRect;
		}
		break;
	}
}

void UChaosImpactMenuWidget::KeepMenuFocus(AChaosImpactPlayerController* Player)
{
	// The menus read the keyboard and the pad through their focus. When nothing (or only the game's own view) has it
	// (the window just came up, a loading screen or the title's demo went away), take it back, so no click is needed first.
	// A text field, or another screen's own widget, keeps it.
	if (Screen == EChaosImpactScreen::Playing || Player->IsGameplayActive() || !Player->IsLocalController() || !Player->IsPrimaryLocalPlayerController()
		|| GetVisibility() == ESlateVisibility::Collapsed || GetVisibility() == ESlateVisibility::Hidden
		|| !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetActiveTopLevelWindow().IsValid())
	{
		return;
	}
	const ULocalPlayer* Local = Player->GetLocalPlayer();
	const TSharedPtr<const FSlateUser> User = Local ? Local->GetSlateUser() : nullptr;
	if (!User.IsValid())
	{
		return;
	}
	const TSharedPtr<SWidget> Focused = User->GetFocusedWidget();
	static const FName ViewportType(TEXT("SViewport"));
	static const FName WindowType(TEXT("SWindow"));
	static const FName GameLayerType(TEXT("SGameLayerManager"));
	if (Focused.IsValid() && Focused->GetType() != ViewportType && Focused->GetType() != WindowType && Focused->GetType() != GameLayerType)
	{
		return;
	}
	const TSharedRef<SWidget> Mine = TakeWidget();
	if (!Mine->SupportsKeyboardFocus())
	{
		return;
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Menu takes the focus back (it was on %s)"), Focused.IsValid() ? *Focused->GetTypeAsString() : TEXT("nothing"));
	FSlateApplication::Get().SetUserFocus(User->GetUserIndex(), Mine, EFocusCause::SetDirectly);
}

void UChaosImpactMenuWidget::OpenTouchLayoutEditor(const int32 Profile, const FString& StartMode)
{
	if (!TouchLayoutEditor)
	{
		TouchLayoutEditor = NewObject<UChaosImpactTouchLayoutEditor>(this);
	}
	TouchLayoutEditor->Open(Cast<AChaosImpactPlayerController>(GetOwningPlayer()), Profile, StartMode);
}

bool UChaosImpactMenuWidget::IsTouchLayoutEditorOpen() const
{
	return TouchLayoutEditor && TouchLayoutEditor->IsOpen();
}

FReply UChaosImpactMenuWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (IsPaintStudioTouch())
	{
		// ペイント: every finger to the studio itself (drawing and moving the view told apart there).
		GetActiveStudio()->TouchStart(static_cast<int32>(InGestureEvent.GetPointerIndex()), ToDesignPoint(InGeometry, InGestureEvent.GetScreenSpacePosition()));
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (IsMyCharaMakerTouch())
	{
		// キャラクリエイト: every finger to the maker (one works as the mouse; two pinch and twist on the model).
		MyCharaMaker->TouchStart(static_cast<int32>(InGestureEvent.GetPointerIndex()), ToDesignPoint(InGeometry, InGestureEvent.GetScreenSpacePosition()));
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (!IsTouchLayoutEditorOpen())
	{
		return Super::NativeOnTouchStarted(InGeometry, InGestureEvent);
	}
	// The first finger moves things; any other is ignored until it lifts.
	if (EditorTouch == INDEX_NONE)
	{
		EditorTouch = static_cast<int32>(InGestureEvent.GetPointerIndex());
		TouchLayoutEditor->HandleDown(InGeometry.AbsoluteToLocal(InGestureEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return FReply::Handled();
}

FReply UChaosImpactMenuWidget::NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (IsPaintStudioTouch())
	{
		GetActiveStudio()->TouchMove(static_cast<int32>(InGestureEvent.GetPointerIndex()), ToDesignPoint(InGeometry, InGestureEvent.GetScreenSpacePosition()));
		return FReply::Handled();
	}
	if (IsMyCharaMakerTouch())
	{
		MyCharaMaker->TouchMove(static_cast<int32>(InGestureEvent.GetPointerIndex()), ToDesignPoint(InGeometry, InGestureEvent.GetScreenSpacePosition()));
		return FReply::Handled();
	}
	if (!IsTouchLayoutEditorOpen())
	{
		return Super::NativeOnTouchMoved(InGeometry, InGestureEvent);
	}
	if (static_cast<int32>(InGestureEvent.GetPointerIndex()) == EditorTouch)
	{
		TouchLayoutEditor->HandleMove(InGeometry.AbsoluteToLocal(InGestureEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
	}
	return FReply::Handled();
}

FReply UChaosImpactMenuWidget::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (UChaosImpactPaintStudio* TouchStudio = GetActiveStudio(); TouchStudio && UChaosImpactMenuWidget::IsPhoneBuild())
	{
		// (A finger lifting after ペイント closed is still let go there: nothing left held.)
		TouchStudio->TouchEnd(static_cast<int32>(InGestureEvent.GetPointerIndex()), ToDesignPoint(InGeometry, InGestureEvent.GetScreenSpacePosition()));
		if (IsPaintStudioTouch() || TouchStudio->IsOpen())
		{
			return FReply::Handled().ReleaseMouseCapture();
		}
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && IsPhoneBuild())
	{
		MyCharaMaker->TouchEnd(static_cast<int32>(InGestureEvent.GetPointerIndex()), ToDesignPoint(InGeometry, InGestureEvent.GetScreenSpacePosition()));
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (!IsTouchLayoutEditorOpen())
	{
		EditorTouch = INDEX_NONE;
		return Super::NativeOnTouchEnded(InGeometry, InGestureEvent);
	}
	if (static_cast<int32>(InGestureEvent.GetPointerIndex()) == EditorTouch)
	{
		EditorTouch = INDEX_NONE;
		TouchLayoutEditor->HandleUp(InGeometry.AbsoluteToLocal(InGestureEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

bool UChaosImpactMenuWidget::IsPhoneLayout() const
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	return Controller && Controller->ShouldUseTouchControls();
}

bool UChaosImpactMenuWidget::IsUprightCanvas()
{
	return IsPortraitCanvas();
}

bool UChaosImpactMenuWidget::IsQuitArmed() const
{
	return Screen == EChaosImpactScreen::ModeSelect && Entries.IsValidIndex(SelectedIndex) && Entries[SelectedIndex].Detail == TEXT("quit")
		&& FPlatformTime::Seconds() - QuitArmedAt < 3.0;
}

TArray<AChaosImpactPlayerState*> UChaosImpactMenuWidget::GetCardMembers() const
{
	TArray<AChaosImpactPlayerState*> Out;
	if (const AChaosImpactGameState* Room = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr)
	{
		for (AChaosImpactPlayerState* Member : Room->GetMembersInJoinOrder())
		{
			if (Member && !Member->IsABot())
			{
				Out.Add(Member);
			}
		}
	}
	return Out;
}

void UChaosImpactMenuWidget::StepMemberCard(const int32 Step)
{
	const int32 Count = GetCardMembers().Num();
	if (Count <= 1)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		return;
	}
	MemberCardIndex = (MemberCardIndex + Step + Count) % Count;
	MemberCardAt = FPlatformTime::Seconds();
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiSelect);
}

bool UChaosImpactMenuWidget::HandleMemberCardsKey(const FKeyEvent& InKeyEvent)
{
	const FKey Key = ChaosImpactSettings::ToMenuKey(InKeyEvent.GetKey(), InKeyEvent.GetInputDeviceId().GetId());
	if (Key == EKeys::Left || Key == EKeys::A || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Q)
	{
		StepMemberCard(-1);
		return true;
	}
	if (Key == EKeys::Right || Key == EKeys::D || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_RightShoulder || Key == EKeys::E)
	{
		StepMemberCard(1);
		return true;
	}
	if (!InKeyEvent.IsRepeat() && (Key == EKeys::Escape || Key == EKeys::BackSpace || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::P
		|| Key == EKeys::Enter || Key == EKeys::Gamepad_FaceButton_Bottom))
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiBack);
		if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			Controller->CloseMemberCards();
		}
		return true;
	}
	return false;
}

int32 UChaosImpactMenuWidget::PaintMemberCards(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float T) const
{
	namespace CP = ChaosImpactPaint;
	const TArray<AChaosImpactPlayerState*> Members = GetCardMembers();
	const float In = EaseOut(T / 0.25f);
	const CP::FPainter Dim{Design, Elements, Layer, In};
	Dim.Box(-600.0f, -400.0f, 2800.0f, 2400.0f, FLinearColor(0.0f, 0.005f, 0.02f, 0.72f));
	PaintHeader(Design, Elements, Layer + 1, TEXT("MEMBERS"), T);
	const bool bUpright = IsPortraitCanvas();
	const float Now = static_cast<float>(FPlatformTime::Seconds());
	if (Members.IsEmpty())
	{
		CP::FPainter{Design, Elements, Layer + 2, In}.Text(TEXT("メンバーがいません"), bUpright ? 450.0f : 800.0f, bUpright ? 700.0f : 420.0f, 28.0f, Paper,
			CP::ETextAlign::Center, TEXT("Black"));
		return Layer + 10;
	}
	const int32 Index = FMath::Clamp(MemberCardIndex, 0, Members.Num() - 1);
	const AChaosImpactPlayerState* Member = Members[Index];
	FChaosImpactProfileCard Card = Member->ProfileCard;
	if (!Card.bValid)
	{
		// A game without cards: a plain one from what the room knows.
		ChaosImpactCollectionPaint::FIcon Face;
		Face.Index = FMath::Clamp(Member->CharacterIndex, 0, ChaosImpactRecords::CharacterCount() - 1);
		Card.bValid = true;
		Card.Icon = Face.Pack();
		Card.Favorite = static_cast<uint8>(Face.Index);
	}
	Card.Name = Member->GetPlayerName();
	// The card, big, sliding in as it changes.
	const float Slide = EaseOut(static_cast<float>(FPlatformTime::Seconds() - MemberCardAt) / 0.22f);
	const FBox2D Box = bUpright ? FBox2D(FVector2D(40.0, 640.0), FVector2D(860.0, 1050.0)) : FBox2D(FVector2D(300.0, 190.0), FVector2D(1300.0, 690.0));
	const FVector2D Offset((1.0f - Slide) * 40.0f, 0.0f);
	ChaosImpactProfileCard::Paint(CP::FPainter{Design, Elements, Layer + 4, In * Slide}, FBox2D(Box.Min + Offset, Box.Max + Offset), Card, Now);
	// Who it is in the room, and how many there are.
	const CP::FPainter Words{Design, Elements, Layer + 120, In};
	const FString Count = FString::Printf(TEXT("%d / %d"), Index + 1, Members.Num());
	const float WordsY = bUpright ? 590.0f : 712.0f;
	Words.Text(Count, bUpright ? 450.0f : 800.0f, WordsY, 22.0f, Gold, CP::ETextAlign::Center, TEXT("Black"));
	FString Tags;
	if (Member->bRoomHost) { Tags += TEXT("ホスト"); }
	if (GetOwningPlayer() && Member == GetOwningPlayer()->PlayerState) { Tags += Tags.IsEmpty() ? TEXT("あなた") : TEXT(" ・ あなた"); }
	if (!Tags.IsEmpty())
	{
		Words.Text(Tags, bUpright ? 450.0f : 800.0f, WordsY - 30.0f, 17.0f, WithAlpha(Paper, 0.7f), CP::ETextAlign::Center, TEXT("Bold"));
	}
	// The buttons: ◀ ▶ (by mouse and touch; the keys flip too) and とじる.
	for (int32 Button = 0; Button < Entries.Num(); ++Button)
	{
		const FMenuEntry& Entry = Entries[Button];
		const bool bOn = Button == SelectedIndex;
		const float X = Entry.Rect.Left, Y = Entry.Rect.Top, W = Entry.Rect.Right - Entry.Rect.Left, H = Entry.Rect.Bottom - Entry.Rect.Top;
		const CP::FPainter B{Design, Elements, Layer + 130 + Button * 4, In};
		const bool bArrow = Entry.Detail != TEXT("mc_close");
		if (bArrow && Members.Num() <= 1)
		{
			continue;
		}
		CP::RoundedBox(B, X, Y, W, H, 14.0f, bOn ? Gold : FLinearColor(0.08f, 0.1f, 0.2f, 0.95f));
		CP::HudAbove(B, 1).Outline(X, Y, W, H, WithAlpha(Paper, 0.2f), 1.5f);
		if (bArrow)
		{
			const FVector2D C(X + W * 0.5f, Y + H * 0.5f);
			const float Dir = Entry.Detail == TEXT("mc_prev") ? -1.0f : 1.0f;
			CP::HudPoly(CP::HudAbove(B, 2), {C + FVector2D(Dir * 16.0f, 0.0), C + FVector2D(-Dir * 12.0f, -22.0f), C + FVector2D(-Dir * 12.0f, 22.0f)},
				CP::SolidFill(bOn ? Ink : Paper), 1);
		}
		else
		{
			CP::HudAbove(B, 2).Text(Entry.Title, X + W * 0.5f, Y + (H - 26.0f * 1.35f) * 0.5f, 26.0f, bOn ? Ink : Paper, CP::ETextAlign::Center, TEXT("Black"));
		}
	}
	// The keys, by the device in use.
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(GetOwningPlayer());
	const FString Keys = ChaosImpactHints::Text(Device, Members.Num() > 1 ? TEXT("{DPad}  ほかのメンバー　{Back}  とじる") : TEXT("{Back}  とじる"));
	Words.Text(Keys, bUpright ? 450.0f : 800.0f, bUpright ? 1560.0f : 846.0f, CP::HudFit(Keys, 18.0f, 800.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f),
		CP::ETextAlign::Center, TEXT("Bold"));
	return Layer + 200;
}

int32 UChaosImpactMenuWidget::PaintMovieRoom(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float T) const
{
	namespace CP = ChaosImpactPaint;
	using ChaosImpactMovies::EMovie;
	PaintHeader(Design, Elements, Layer, TEXT("MOVIE"), T);
	const float Now = static_cast<float>(FPlatformTime::Seconds());
	int32 Open = 0;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FMenuEntry& Entry = Entries[Index];
		const float X = Entry.Rect.Left, Y = Entry.Rect.Top, W = Entry.Rect.Right - Entry.Rect.Left, H = Entry.Rect.Bottom - Entry.Rect.Top;
		const bool bOn = Index == SelectedIndex;
		const float In = EaseOut((T - Index * 0.05f) / 0.3f);
		const CP::FPainter C{Design, Elements, Layer + 10 + Index * 30, In};
		if (Entry.Detail == TEXT("back"))
		{
			CP::RoundedBox(C, X, Y, W, H, 12.0f, bOn ? Paper : FLinearColor(0.08f, 0.1f, 0.18f, 0.95f));
			CP::HudAbove(C, 1).Text(Entry.Title, X + W * 0.5f, Y + (H - 24.0f * 1.35f) * 0.5f, 24.0f, bOn ? Ink : Paper, CP::ETextAlign::Center, TEXT("Black"));
			continue;
		}
		const bool bOpen = !Entry.bDisabled;
		Open += bOpen ? 1 : 0;
		const EMovie Movie = static_cast<EMovie>(FCString::Atoi(*Entry.Detail.RightChop(6)));
		// A film frame: the picture (dark until seen), sprocket holes along its top and bottom, its title on a band.
		if (bOn)
		{
			const float Pulse = 0.6f + 0.4f * FMath::Sin(Now * 5.0f);
			CP::RoundedBox(C, X - 7.0f, Y - 7.0f, W + 14.0f, H + 14.0f, 14.0f, WithAlpha(Gold, 0.5f + 0.4f * Pulse));
		}
		CP::RoundedBox(CP::HudAbove(C, 1), X, Y, W, H, 10.0f, FLinearColor(0.02f, 0.02f, 0.04f, 1.0f));
		const float Hole = 20.0f;
		const FBox2D Picture(FVector2D(X + 10.0f, Y + Hole + 6.0f), FVector2D(X + W - 10.0f, Y + H - Hole - 6.0f));
		if (const FSlateBrush* Brush = ChaosImpactCollectionPaint::GetPicture(ChaosImpactMovies::GetPicture(Movie)))
		{
			const FVector2f Size(Picture.GetSize());
			FSlateDrawElement::MakeBox(Elements, C.Layer + 2, Design.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(Picture.Min))), Brush,
				ESlateDrawEffect::None, WithAlpha(bOpen ? FLinearColor::White : FLinearColor(0.04f, 0.04f, 0.06f, 1.0f), In));
		}
		for (int32 Sprocket = 0; Sprocket < static_cast<int32>(W / 34.0f); ++Sprocket)
		{
			const float SX = X + 14.0f + Sprocket * 34.0f;
			CP::RoundedBox(CP::HudAbove(C, 3), SX, Y + 5.0f, 18.0f, 11.0f, 3.0f, FLinearColor(0.85f, 0.85f, 0.9f, 0.85f));
			CP::RoundedBox(CP::HudAbove(C, 3), SX, Y + H - 16.0f, 18.0f, 11.0f, 3.0f, FLinearColor(0.85f, 0.85f, 0.9f, 0.85f));
		}
		const CP::FPainter Band = CP::HudAbove(C, 4);
		Band.Box(X + 10.0f, Y + H - Hole - 64.0f, W - 20.0f, 58.0f, FLinearColor(0.0f, 0.0f, 0.03f, 0.72f));
		const FString Title = bOpen ? Entry.Title : FString(TEXT("？？？"));
		CP::HudAbove(Band, 1).Text(Title, X + 24.0f, Y + H - Hole - 62.0f, CP::HudFit(Title, 24.0f, W - 48.0f, TEXT("Black")), Paper, CP::ETextAlign::Left, TEXT("Black"));
		const FString Line = bOpen ? FString(ChaosImpactMovies::GetBlurb(Movie)) : FString(TEXT("アドベンチャーで見ると追加されます"));
		CP::HudAbove(Band, 1).Text(Line, X + 24.0f, Y + H - Hole - 30.0f, CP::HudFit(Line, 15.0f, W - 48.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), CP::ETextAlign::Left, TEXT("Bold"));
		if (bOpen)
		{
			// A play mark in the middle.
			const FVector2D Mid(X + W * 0.5f, Y + (H - Hole - 64.0f) * 0.5f + Hole * 0.5f);
			const float R = bOn ? 34.0f : 28.0f;
			CP::HudAbove(Band, 2).Disc(Mid, R, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
			CP::HudPoly(CP::HudAbove(Band, 3), {Mid + FVector2D(-R * 0.35f, -R * 0.5f), Mid + FVector2D(R * 0.55f, 0.0), Mid + FVector2D(-R * 0.35f, R * 0.5f)},
				CP::SolidFill(bOn ? Gold : Paper), 1);
		}
		else
		{
			CP::HudAbove(Band, 2).Text(TEXT("LOCK"), X + W * 0.5f, Y + H * 0.32f, 26.0f, WithAlpha(Paper, 0.4f), CP::ETextAlign::Center, TEXT("BlackItalic"));
		}
	}
	const FString Count = FString::Printf(TEXT("見られるムービー  %d / %d"), Open, static_cast<int32>(EMovie::Count));
	CP::FPainter{Design, Elements, Layer + 300}.Text(Count, IsPortraitCanvas() ? 840.0f : 1490.0f, IsPortraitCanvas() ? 1400.0f : 740.0f, 20.0f, Gold,
		CP::ETextAlign::Right, TEXT("Black"));
	return Layer + 320;
}

// ---------------------------------------------------------------------------------------------------- リプレイ (VS menu)

namespace
{
	/**
	 * The replay list's places. Lying: the rows on the left (5 a page, arrows beside them when there are more), the chosen
	 * one's card on the right (its stage, who played) with 再生 and 保存 / 削除 under it, the way back and the bar along the
	 * bottom. Upright: the card on top with its buttons, the rows under it, the bar, the way back.
	 */
	namespace ReplayListLayout
	{
		constexpr int32 Rows = 5;
		FSlateRect Row(const bool bUpright, const int32 Visible)
		{
			return bUpright ? FSlateRect(60, 760 + Visible * 100, 780, 850 + Visible * 100) : FSlateRect(110, 180 + Visible * 104, 900, 272 + Visible * 104);
		}
		FSlateRect Up(const bool bUpright) { return bUpright ? FSlateRect(796, 760, 840, 850) : FSlateRect(920, 180, 964, 272); }
		FSlateRect Down(const bool bUpright) { return bUpright ? FSlateRect(796, 1160, 840, 1250) : FSlateRect(920, 596, 964, 688); }
		FSlateRect Card(const bool bUpright) { return bUpright ? FSlateRect(60, 236, 840, 640) : FSlateRect(1000, 180, 1490, 600); }
		/** How tall the card's stage picture is. */
		float PictureH(const bool bUpright) { return bUpright ? 236.0f : 276.0f; }
		FSlateRect Play(const bool bUpright) { return bUpright ? FSlateRect(60, 656, 440, 736) : FSlateRect(1000, 616, 1236, 696); }
		FSlateRect Side(const bool bUpright) { return bUpright ? FSlateRect(460, 656, 840, 736) : FSlateRect(1254, 616, 1490, 696); }
		FSlateRect Back(const bool bUpright) { return bUpright ? FSlateRect(60, 1440, 400, 1520) : FSlateRect(110, 718, 400, 790); }
		FSlateRect Bar(const bool bUpright) { return bUpright ? FSlateRect(60, 1290, 840, 1400) : FSlateRect(430, 718, 1490, 790); }
	}

	FString ReplayLength(const float Seconds)
	{
		const int32 Whole = FMath::Max(0, FMath::RoundToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60);
	}

	/** The VS menu's lean (its tiles' slant), round the middle of a box. */
	FGeometry ReplayLean(const FGeometry& Parent, const float X, const float Y, const float W, const float H, const float Scale = 1.0f)
	{
		const FSlateRenderTransform Render(TMatrix2x2<float>(Scale, 0.0f, Scale * -0.12f, Scale));
		return Parent.MakeChild(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y)), Render, FVector2f(0.5f, 0.5f));
	}

	TArray<FVector2D> ReplayBox(const float X, const float Y, const float W, const float H)
	{
		return {FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H)};
	}

	/** A picture filling a box, cut to the box's shape from its middle (not squashed). */
	void ReplayPicture(const ChaosImpactPaint::FPainter& P, const FSlateBrush& Brush, const float X, const float Y, const float W, const float H,
		const FLinearColor& Tint)
	{
		FSlateBrush Cut = Brush;
		const float Picture = Brush.ImageSize.Y > 0.0 ? static_cast<float>(Brush.ImageSize.X / Brush.ImageSize.Y) : 16.0f / 9.0f;
		const float Want = W / FMath::Max(H, 1.0f);
		const float U = Want < Picture ? Want / Picture : 1.0f;
		const float V = Want < Picture ? 1.0f : Picture / Want;
		Cut.SetUVRegion(FBox2f(FVector2f(0.5f - U * 0.5f, 0.5f - V * 0.5f), FVector2f(0.5f + U * 0.5f, 0.5f + V * 0.5f)));
		FSlateDrawElement::MakeBox(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))), &Cut,
			ESlateDrawEffect::None, WithAlpha(Tint, Tint.A * P.Alpha));
	}

	/** A small crown (its base at Base, Size wide). */
	void ReplayCrown(const ChaosImpactPaint::FPainter& P, const FVector2D& Base, const float Size, const FLinearColor& Color)
	{
		const float S = Size * 0.5f;
		ChaosImpactPaint::HudPoly(P, {Base + FVector2D(-S, 0.0), Base + FVector2D(-S, -S * 0.95f), Base + FVector2D(-S * 0.5f, -S * 0.45f),
			Base + FVector2D(0.0, -S * 1.15f), Base + FVector2D(S * 0.5f, -S * 0.45f), Base + FVector2D(S, -S * 0.95f), Base + FVector2D(S, 0.0)},
			ChaosImpactPaint::SolidFill(Color), 1);
	}

	/** A player's face: their character's picture in a frame (gold for the winner), or their initial on their colour. */
	void ReplayFace(const ChaosImpactPaint::FPainter& P, const float X, const float Y, const float Size, const int32 Character, const FString& Name,
		const FLinearColor& Side, const bool bWinner)
	{
		namespace CP = ChaosImpactPaint;
		const float Rim = FMath::Max(2.0f, Size * 0.08f);
		CP::RoundedBox(P, X - Rim, Y - Rim, Size + Rim * 2.0f, Size + Rim * 2.0f, Size * 0.22f, bWinner ? CP::Gold : CP::Navy);
		CP::RoundedBox(CP::HudAbove(P, 1), X, Y, Size, Size, Size * 0.18f, FMath::Lerp(FLinearColor(0.06f, 0.08f, 0.16f, 1.0f), Side, 0.45f));
		if (const FSlateBrush* Face = Character >= 0 ? ChaosImpactCollectionPaint::GetCharacterPicture(Character) : nullptr)
		{
			FSlateDrawElement::MakeBox(P.Elements, P.Layer + 2, P.Geometry.ToPaintGeometry(FVector2f(Size, Size), FSlateLayoutTransform(FVector2f(X, Y))), Face,
				ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha));
		}
		else
		{
			const FString Initial = Name.Left(1);
			CP::HudAbove(P, 2).Text(Initial, X + Size * 0.5f, Y + Size * 0.12f, Size * 0.55f, CP::Paper, CP::ETextAlign::Center, TEXT("Black"));
		}
		if (bWinner)
		{
			ReplayCrown(CP::HudAbove(P, 3), FVector2D(X + Size * 0.5f, Y - Rim - 1.0f), Size * 0.62f, CP::Gold);
		}
	}

	/** A small rounded chip with a word (returns its width). */
	float ReplayChip(const ChaosImpactPaint::FPainter& P, const float X, const float Y, const FString& Word, const float Size, const FLinearColor& Fill,
		const FLinearColor& WordColor)
	{
		namespace CP = ChaosImpactPaint;
		const float W = CP::HudMeasure(Word, Size, TEXT("Bold")) + Size * 1.2f;
		const float H = Size * 1.55f;
		CP::RoundedBox(P, X, Y, W, H, H * 0.5f, Fill);
		CP::HudAbove(P, 1).Text(Word, X + W * 0.5f, Y + (H - Size * 1.38f) * 0.5f, Size, WordColor, CP::ETextAlign::Center, TEXT("Bold"));
		return W;
	}

	/** The buttons' signs: play, save (into a tray), delete (a bin), cancel (a cross), up / down. */
	void ReplaySign(const ChaosImpactPaint::FPainter& P, const FString& Kind, const FVector2D& At, const float R, const FLinearColor& Color)
	{
		namespace CP = ChaosImpactPaint;
		if (Kind == TEXT("play") || Kind == TEXT("up") || Kind == TEXT("down"))
		{
			const FVector2D A = Kind == TEXT("play") ? FVector2D(-R * 0.55f, -R * 0.75f) : Kind == TEXT("up") ? FVector2D(-R * 0.8f, R * 0.45f) : FVector2D(-R * 0.8f, -R * 0.45f);
			const FVector2D B = Kind == TEXT("play") ? FVector2D(R * 0.8f, 0.0) : Kind == TEXT("up") ? FVector2D(0.0, -R * 0.6f) : FVector2D(0.0, R * 0.6f);
			const FVector2D C = Kind == TEXT("play") ? FVector2D(-R * 0.55f, R * 0.75f) : Kind == TEXT("up") ? FVector2D(R * 0.8f, R * 0.45f) : FVector2D(R * 0.8f, -R * 0.45f);
			CP::HudPoly(P, {At + A, At + B, At + C}, CP::SolidFill(Color), 1);
		}
		else if (Kind == TEXT("save"))
		{
			P.Box(static_cast<float>(At.X) - R * 0.14f, static_cast<float>(At.Y) - R * 0.85f, R * 0.28f, R * 0.75f, Color);
			CP::HudPoly(P, {At + FVector2D(-R * 0.48f, -R * 0.2f), At + FVector2D(R * 0.48f, -R * 0.2f), At + FVector2D(0.0, R * 0.32f)}, CP::SolidFill(Color), 1);
			P.Box(static_cast<float>(At.X) - R * 0.85f, static_cast<float>(At.Y) + R * 0.55f, R * 1.7f, R * 0.22f, Color);
			P.Box(static_cast<float>(At.X) - R * 0.85f, static_cast<float>(At.Y) + R * 0.2f, R * 0.22f, R * 0.5f, Color);
			P.Box(static_cast<float>(At.X) + R * 0.63f, static_cast<float>(At.Y) + R * 0.2f, R * 0.22f, R * 0.5f, Color);
		}
		else if (Kind == TEXT("delete"))
		{
			P.Box(static_cast<float>(At.X) - R * 0.8f, static_cast<float>(At.Y) - R * 0.62f, R * 1.6f, R * 0.2f, Color);
			P.Box(static_cast<float>(At.X) - R * 0.25f, static_cast<float>(At.Y) - R * 0.82f, R * 0.5f, R * 0.22f, Color);
			CP::HudPoly(P, {At + FVector2D(-R * 0.62f, -R * 0.32f), At + FVector2D(R * 0.62f, -R * 0.32f), At + FVector2D(R * 0.5f, R * 0.85f),
				At + FVector2D(-R * 0.5f, R * 0.85f)}, CP::SolidFill(Color), 1);
			for (int32 Line = -1; Line <= 1; ++Line)
			{
				CP::HudAbove(P, 1).Box(static_cast<float>(At.X) + Line * R * 0.28f - R * 0.05f, static_cast<float>(At.Y) - R * 0.15f, R * 0.1f, R * 0.85f,
					WithAlpha(CP::Navy, 0.8f));
			}
		}
		else if (Kind == TEXT("cancel"))
		{
			P.Line(At + FVector2D(-R * 0.6f, -R * 0.6f), At + FVector2D(R * 0.6f, R * 0.6f), Color, R * 0.3f);
			P.Line(At + FVector2D(R * 0.6f, -R * 0.6f), At + FVector2D(-R * 0.6f, R * 0.6f), Color, R * 0.3f);
		}
	}
}

void UChaosImpactMenuWidget::RefreshReplayRows()
{
	ReplayRows.Reset();
	if (const UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this))
	{
		// The last battle first while it is not saved (保存 is offered on it), then the saved ones, newest first.
		FChaosImpactReplayInfo Last;
		if (Replays->GetLast(Last) && !Last.bSaved)
		{
			ReplayRows.Add(Last);
		}
		ReplayRows.Append(Replays->ListSaved());
	}
	ReplayPick = FMath::Clamp(ReplayPick, 0, FMath::Max(0, ReplayRows.Num() - 1));
	constexpr int32 Shown = ReplayListLayout::Rows;
	ReplayTop = FMath::Clamp(ReplayTop, 0, FMath::Max(0, ReplayRows.Num() - Shown));
	// (The chosen row always on the page.)
	if (ReplayPick < ReplayTop)
	{
		ReplayTop = ReplayPick;
	}
	else if (ReplayPick >= ReplayTop + Shown)
	{
		ReplayTop = ReplayPick - Shown + 1;
	}
}

void UChaosImpactMenuWidget::OpenReplayList()
{
	bReplayConfirm = false;
	ReplayTop = 0;
	ReplayPick = 0;
	ReplayPickedAt = FPlatformTime::Seconds();
	RefreshReplayRows();
	// Back from watching one: on that one again.
	if (const UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this))
	{
		const FString Watched = Replays->GetLastWatched();
		const int32 Found = ReplayRows.IndexOfByPredicate([&Watched](const FChaosImpactReplayInfo& Row) { return Row.Id == Watched; });
		if (Found != INDEX_NONE)
		{
			ReplayPick = Found;
			RefreshReplayRows();
		}
	}
}

int32 UChaosImpactMenuWidget::ReplayEntryOf(const FString& Detail) const
{
	return Entries.IndexOfByPredicate([&Detail](const FMenuEntry& Entry) { return Entry.Detail == Detail; });
}

int32 UChaosImpactMenuWidget::ReplayRowOf(const int32 EntryIndex) const
{
	return Entries.IsValidIndex(EntryIndex) && Entries[EntryIndex].Detail.StartsWith(TEXT("rp_row_"))
		? FCString::Atoi(*Entries[EntryIndex].Detail.RightChop(7)) : INDEX_NONE;
}

void UChaosImpactMenuWidget::BuildReplayListEntries()
{
	const bool bUpright = IsPortraitCanvas();
	const int32 Shown = FMath::Min(ReplayListLayout::Rows, ReplayRows.Num() - ReplayTop);
	for (int32 Visible = 0; Visible < Shown; ++Visible)
	{
		const int32 Row = ReplayTop + Visible;
		Entries.Add({ReplayListLayout::Row(bUpright, Visible), ReplayRows[Row].Rule, FString::Printf(TEXT("rp_row_%d"), Row), TEXT(""),
			ReplayRows[Row].bSaved ? Gold : Ice});
	}
	const FChaosImpactReplayInfo* Picked = ReplayRows.IsValidIndex(ReplayPick) ? &ReplayRows[ReplayPick] : nullptr;
	// 再生 and the other button: 削除 (a saved one), 保存 (the last battle); asking about 削除, 削除する and やめる.
	FMenuEntry Play{ReplayListLayout::Play(bUpright), bReplayConfirm ? TEXT("削除する") : TEXT("再生"), TEXT("rp_play"), TEXT(""), bReplayConfirm ? Fire : Gold};
	Play.bDisabled = !Picked;
	Entries.Add(Play);
	const UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this);
	const int32 SavedCount = ReplayRows.FilterByPredicate([](const FChaosImpactReplayInfo& Row) { return Row.bSaved; }).Num();
	const bool bLastRow = Picked && !Picked->bSaved;
	const bool bFull = SavedCount >= UChaosImpactReplaySubsystem::MaxSaved;
	FMenuEntry Side{ReplayListLayout::Side(bUpright), bReplayConfirm ? TEXT("やめる") : bLastRow ? (bFull ? TEXT("保存がいっぱい") : TEXT("保存"))
		: TEXT("削除"), TEXT("rp_side"), TEXT(""), bReplayConfirm ? Muted : bLastRow ? Ice : Fire};
	Side.bDisabled = !Picked || !Replays || (!bReplayConfirm && bLastRow && bFull);
	Entries.Add(Side);
	Entries.Add({ReplayListLayout::Back(bUpright), TEXT("VSモードへ"), TEXT("back"), TEXT(""), Muted});
	if (ReplayRows.Num() > ReplayListLayout::Rows)
	{
		FMenuEntry Up{ReplayListLayout::Up(bUpright), TEXT("前へ"), TEXT("rp_up"), TEXT(""), Ice};
		Up.bDisabled = ReplayTop <= 0;
		Entries.Add(Up);
		FMenuEntry Down{ReplayListLayout::Down(bUpright), TEXT("次へ"), TEXT("rp_down"), TEXT(""), Ice};
		Down.bDisabled = ReplayTop + ReplayListLayout::Rows >= ReplayRows.Num();
		Entries.Add(Down);
	}
}

void UChaosImpactMenuWidget::ScrollReplayRows(const int32 Rows)
{
	const int32 Was = ReplayTop;
	ReplayTop = FMath::Clamp(ReplayTop + Rows, 0, FMath::Max(0, ReplayRows.Num() - ReplayListLayout::Rows));
	if (ReplayTop == Was)
	{
		return;
	}
	// (The cursor on a row stays where it is on the screen: the rows move under it, and the one under it is chosen.)
	const int32 Visible = ReplayRowOf(SelectedIndex) != INDEX_NONE ? SelectedIndex : INDEX_NONE;
	RefreshEntries();
	if (Visible != INDEX_NONE && ReplayRowOf(Visible) != INDEX_NONE)
	{
		SelectedIndex = Visible;
		PickReplayRow(ReplayRowOf(Visible));
	}
	SelectedIndex = FMath::Clamp(SelectedIndex, 0, Entries.Num() - 1);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiMove);
}

void UChaosImpactMenuWidget::PickReplayRow(const int32 Row)
{
	if (Row == ReplayPick || !ReplayRows.IsValidIndex(Row))
	{
		return;
	}
	ReplayPick = Row;
	ReplayPickedAt = FPlatformTime::Seconds();
	bReplayConfirm = false;
	// (再生 / 保存 / 削除 follow the chosen one.)
	const int32 Keep = SelectedIndex;
	RefreshEntries();
	SelectedIndex = FMath::Clamp(Keep, 0, Entries.Num() - 1);
}

void UChaosImpactMenuWidget::NavigateReplayList(const FKey Key)
{
	const bool bLeft = Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left;
	const bool bRight = Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right;
	const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
	const bool bDown = Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down;
	const bool bUpright = IsPortraitCanvas();
	const int32 Play = ReplayEntryOf(TEXT("rp_play"));
	const int32 Side = ReplayEntryOf(TEXT("rp_side"));
	const int32 Back = ReplayEntryOf(TEXT("back"));
	const int32 Shown = FMath::Min(ReplayListLayout::Rows, ReplayRows.Num() - ReplayTop);
	const auto PickedVisible = [this, Shown]() { return FMath::Clamp(ReplayPick - ReplayTop, 0, FMath::Max(0, Shown - 1)); };
	if (ReplayRowOf(SelectedIndex) != INDEX_NONE)
	{
		// On the rows: up and down through them (the list scrolling at its ends; below the last, VSモードへ; upright, above
		// the first, the buttons over the list), across to 再生.
		if (bUp)
		{
			if (SelectedIndex > 0) { --SelectedIndex; }
			else if (ReplayTop > 0) { ScrollReplayRows(-1); return; }
			else if (bUpright) { SelectedIndex = Entries[Play].bDisabled ? Side : Play; return; }
		}
		else if (bDown)
		{
			if (SelectedIndex < Shown - 1) { ++SelectedIndex; }
			else if (ReplayTop + Shown < ReplayRows.Num()) { ScrollReplayRows(1); return; }
			else { SelectedIndex = Back; }
		}
		else if (bRight)
		{
			PickReplayRow(ReplayRowOf(SelectedIndex));
			SelectedIndex = Entries[Play].bDisabled ? Side : Play;
			return;
		}
		PickReplayRow(ReplayRowOf(SelectedIndex));
		return;
	}
	if (SelectedIndex == Play || SelectedIndex == Side)
	{
		if (bLeft && SelectedIndex == Side) { SelectedIndex = Play; }
		else if (bRight && SelectedIndex == Play) { SelectedIndex = Side; }
		else if (bUpright ? bDown : (bLeft || bUp)) { SelectedIndex = Shown > 0 ? PickedVisible() : Back; }
		else if (!bUpright && bDown) { SelectedIndex = Back; }
		return;
	}
	if (SelectedIndex == Back)
	{
		if (bUp) { SelectedIndex = Shown > 0 ? Shown - 1 : Play; if (Shown > 0) { PickReplayRow(ReplayRowOf(SelectedIndex)); } }
		else if (bRight && !bUpright) { SelectedIndex = Play; }
		return;
	}
	// The scroll arrows (a mouse's or a finger's): back onto the rows.
	SelectedIndex = Shown > 0 ? PickedVisible() : Back;
}

void UChaosImpactMenuWidget::ConfirmReplayList()
{
	if (!Entries.IsValidIndex(SelectedIndex))
	{
		return;
	}
	// (A copy: choosing a row builds the entries again.)
	const FMenuEntry Entry = Entries[SelectedIndex];
	UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this);
	const auto Deny = [this]() { ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny); };
	if (Entry.Detail == TEXT("back"))
	{
		GoBack();
		return;
	}
	if (Entry.Detail == TEXT("rp_up") || Entry.Detail == TEXT("rp_down"))
	{
		if (Entry.bDisabled) { Deny(); return; }
		ScrollReplayRows(Entry.Detail == TEXT("rp_up") ? -ReplayListLayout::Rows : ReplayListLayout::Rows);
		return;
	}
	const int32 Row = ReplayRowOf(SelectedIndex);
	if (Row != INDEX_NONE && bPointerConfirm && Row != ReplayPick)
	{
		// A click or a tap on another row chooses it (its card beside the list); one more plays it.
		PickReplayRow(Row);
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiSelect);
		return;
	}
	if (Row != INDEX_NONE)
	{
		PickReplayRow(Row);
	}
	if (Entry.bDisabled || !Replays || !ReplayRows.IsValidIndex(ReplayPick))
	{
		Deny();
		return;
	}
	const FChaosImpactReplayInfo Picked = ReplayRows[ReplayPick];
	const bool bPlay = Row != INDEX_NONE || Entry.Detail == TEXT("rp_play");
	if (bReplayConfirm)
	{
		// 削除する / やめる.
		bReplayConfirm = false;
		if (Entry.Detail == TEXT("rp_play"))
		{
			Replays->Delete(Picked.Id);
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiErase);
			RefreshReplayRows();
			ReplayPickedAt = FPlatformTime::Seconds();
			RefreshEntries();
			SelectedIndex = ReplayRows.IsEmpty() ? ReplayEntryOf(TEXT("back")) : FMath::Clamp(ReplayPick - ReplayTop, 0, Entries.Num() - 1);
			return;
		}
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiBack);
		RefreshEntries();
		SelectedIndex = ReplayEntryOf(TEXT("rp_side"));
		return;
	}
	if (bPlay)
	{
		if (Replays->Play(this, Picked.Id))
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiStart);
		}
		else
		{
			Deny();
		}
		return;
	}
	if (!Picked.bSaved)
	{
		// 保存: the last battle into the saved ones (it stays in the list, now among them).
		const UChaosImpactReplaySubsystem::ESaveResult Result = Replays->SaveLast();
		ChaosImpactSfx::Play2D(this, Result == UChaosImpactReplaySubsystem::ESaveResult::Saved ? EChaosImpactSfx::UiReady : EChaosImpactSfx::UiDeny);
		const FString Id = Picked.Id;
		RefreshReplayRows();
		ReplayPick = FMath::Max(0, ReplayRows.IndexOfByPredicate([&Id](const FChaosImpactReplayInfo& Info) { return Info.Id == Id; }));
		RefreshReplayRows();
		ReplayPickedAt = FPlatformTime::Seconds();
		RefreshEntries();
		SelectedIndex = ReplayEntryOf(TEXT("rp_side"));
		return;
	}
	// 削除: asked first (it cannot be undone), the cursor on やめる.
	bReplayConfirm = true;
	ReplayPickedAt = FPlatformTime::Seconds();
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiOpen);
	RefreshEntries();
	SelectedIndex = ReplayEntryOf(TEXT("rp_side"));
}

const FSlateBrush* UChaosImpactMenuWidget::ReplayStagePicture(const FChaosImpactReplayInfo& Info) const
{
	const TArray<FSlateBrush>& Brushes = Info.bDuel ? DuelShotBrushes : StageShotBrushes;
	return Brushes.IsValidIndex(Info.StageIndex) && Brushes[Info.StageIndex].GetResourceObject() ? &Brushes[Info.StageIndex] : nullptr;
}

FString UChaosImpactMenuWidget::ReplayEntryKind(const int32 Index) const
{
	// The bar's words for what the cursor is on (ChaosImpactModeMenu::Detail).
	if (!Entries.IsValidIndex(Index))
	{
		return FString();
	}
	const FMenuEntry& Entry = Entries[Index];
	if (ReplayRowOf(Index) != INDEX_NONE)
	{
		return TEXT("replay_row");
	}
	if (Entry.Detail == TEXT("rp_play"))
	{
		return bReplayConfirm ? TEXT("replay_yes") : TEXT("replay_play");
	}
	if (Entry.Detail == TEXT("rp_side"))
	{
		return bReplayConfirm ? TEXT("replay_no") : Entry.bDisabled ? TEXT("replay_full")
			: ReplayRows.IsValidIndex(ReplayPick) && !ReplayRows[ReplayPick].bSaved ? TEXT("replay_save") : TEXT("replay_delete");
	}
	if (Entry.Detail == TEXT("rp_up") || Entry.Detail == TEXT("rp_down"))
	{
		return TEXT("replay_page");
	}
	return TEXT("replayback");
}

int32 UChaosImpactMenuWidget::PaintStageSelect(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float T) const
{
	namespace CP = ChaosImpactPaint;
	PaintHeader(Design, Elements, Layer, TEXT("STAGE SELECT"), T);
	const bool bUpright = IsPortraitCanvas();
	const double NowSeconds = FPlatformTime::Seconds();
	const float Now = static_cast<float>(NowSeconds);
	const float Pulse = 0.5f + 0.5f * FMath::Sin(Now * 4.0f);
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const bool bDuelCards = IsDuelStageSelect();
	// (The cards: every stage, then おまかせ; after them the way back and the button that chooses.)
	const int32 Cards = FMath::Max(Entries.Num() - 2, 1);
	const int32 Stages = FMath::Max(Cards - 1, 1);
	if (SelectedIndex >= 0 && SelectedIndex < Cards && SelectedIndex != StagePreview)
	{
		StagePreview = SelectedIndex;
		StagePreviewAt = NowSeconds;
	}
	const int32 Shown = FMath::Clamp(StagePreview, 0, Cards - 1);
	const auto ShotOf = [this, bDuelCards](const int32 Index) -> const FSlateBrush*
	{
		const TArray<TObjectPtr<UTexture2D>>& Shots = bDuelCards ? DuelShots : StageShots;
		const TArray<FSlateBrush>& Brushes = bDuelCards ? DuelShotBrushes : StageShotBrushes;
		return Shots.IsValidIndex(Index) && Shots[Index] && Brushes.IsValidIndex(Index) ? &Brushes[Index] : nullptr;
	};

	// The rules just chosen, as a reminder of what the stage is for.
	if (Controller)
	{
		const FChaosImpactMatchRules& Rules = Controller->GetPendingMatchRules();
		const float ChipIn = EaseOut((T - 0.1f) / 0.3f);
		const FGeometry ChipSide = bUpright ? MoveDesign(Design, FVector2D(770.0, 96.0), FVector2D(110.0, 152.0), 1.0f) : Design;
		const FMenuPainter Chip{MakeSkewed(ChipSide, 770.0f + (1.0f - ChipIn) * 80.0f, 96.0f, 680.0f, 70.0f, -0.3f), Elements, Layer, ChipIn};
		Chip.Box(0.0f, 0.0f, 680.0f, 70.0f, FLinearColor(0.012f, 0.016f, 0.03f, 0.92f));
		Chip.Box(0.0f, 0.0f, 10.0f, 70.0f, Rules.bSpectate ? Ice : Gold);
		const FString About = Rules.bTournament || Rules.bDuel
			? FString::Printf(TEXT("%s%s"), *ChaosImpactMatch::DescribeRule(Rules), Rules.bTournament ? TEXT(" ・ おまかせ：試合ごとに抽選") : TEXT(""))
			: FString::Printf(TEXT("%s%s ・ %d分 ・ CPU %d人%s"), Rules.bSpectate ? TEXT("観戦 ・ ") : TEXT(""),
				*ChaosImpactMatch::DescribeRule(Rules), Rules.Minutes, Rules.CPUCount,
				Rules.CPUCount > 0 ? *FString::Printf(TEXT("（%s）"), ChaosImpactMatch::GetCPULevelName(Rules.CPULevel)) : TEXT(""));
		Chip.Text(About, 346.0f, 18.0f, ChaosImpactPaint::HudFit(About, 24.0f, 640.0f, TEXT("Bold")), Paper, ETextAlign::Center, TEXT("Bold"));
	}

	int32 TopLayer = Layer + 10;
	// ---- The stage shown large: its picture, what kind of stage and which of how many, its name and a line about it.
	{
		const FSlateRect Box = StageSelectLayout::Preview(bUpright);
		const float W = Box.Right - Box.Left, H = Box.Bottom - Box.Top;
		const float In = EaseOut((T - 0.04f) / 0.35f);
		const float Swap = EaseOut(static_cast<float>(NowSeconds - StagePreviewAt) / 0.24f);
		const bool bRandom = Shown >= Stages;
		// (おまかせ: the stages' pictures going by, one after another.)
		const int32 Pictured = bRandom ? static_cast<int32>(NowSeconds / 0.42) % Stages : Shown;
		const FLinearColor Accent = Entries.IsValidIndex(Shown) ? Entries[Shown].Accent : Gold;
		const FGeometry Panel = ReplayLean(Design, Box.Left - (1.0f - In) * 90.0f + (1.0f - Swap) * 16.0f, Box.Top, W, H);
		const CP::FPainter P{Panel, Elements, TopLayer, In};
		P.Box(12.0f, 14.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(-4.0f, -4.0f, W + 8.0f, H + 8.0f), CP::SolidFill(CP::Navy), 1);
		CP::HudPoly(CP::HudAbove(P, 2), ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(FLinearColor(0.05f, 0.07f, 0.15f, 1.0f), FLinearColor(0.012f, 0.016f, 0.04f, 1.0f)));
		const CP::FPainter Pic = CP::HudAbove(P, 3);
		if (const FSlateBrush* Shot = ShotOf(Pictured))
		{
			const float Light = bRandom ? 0.42f : 1.0f;
			ReplayPicture(Pic, *Shot, 0.0f, 0.0f, W, H, FLinearColor(Light, Light, Light, bRandom ? 1.0f : Swap));
		}
		// The picture darkening toward its foot, where the name stands; a line of the card's colour along its top.
		CP::HudPoly(CP::HudAbove(P, 5), ReplayBox(0.0f, H * 0.46f, W, H * 0.54f), CP::MakeFill(FLinearColor(0.0f, 0.0f, 0.02f, 0.0f), FLinearColor(0.0f, 0.0f, 0.03f, 0.94f)), 6);
		const CP::FPainter Over = CP::HudAbove(P, 7);
		Over.Box(0.0f, 0.0f, W, 6.0f, Accent);
		Over.Box(0.0f, H - 6.0f, W * (0.25f + 0.75f * Swap), 6.0f, WithAlpha(Accent, 0.85f));
		float ChipX = 18.0f;
		ChipX += ReplayChip(Over, ChipX, 20.0f, bDuelCards ? TEXT("1対1ステージ") : TEXT("8人ステージ"), bUpright ? 18.0f : 17.0f, WithAlpha(Accent, 0.94f), CP::Ink) + 8.0f;
		if (!bDuelCards && !bRandom)
		{
			ChipX += ReplayChip(Over, ChipX, 20.0f, TEXT("バトルロイヤル対応"), bUpright ? 18.0f : 17.0f, FLinearColor(0.0f, 0.0f, 0.03f, 0.74f), Paper) + 8.0f;
		}
		const FString Count = bRandom ? FString(TEXT("?")) : FString::Printf(TEXT("%d"), Shown + 1);
		const FString Of = FString::Printf(TEXT("/ %d"), Stages);
		const float OfW = CP::HudMeasure(Of, 20.0f, TEXT("Black"));
		Over.Text(Of, W - 22.0f, 30.0f, 20.0f, WithAlpha(Paper, 0.75f), CP::ETextAlign::Right, TEXT("Black"));
		CP::HudText3D(Over, Count, W - 30.0f - OfW, 10.0f, 40.0f, Accent, CP::ETextAlign::Right);
		// Its name large. (No line about the stage under it: the user, 2026-12-02, 「ステージ名の下の説明みたいなのいらない」. Only
		// おまかせ in a tournament says how it works: a new draw each match.)
		const FString Name = bRandom ? FString(TEXT("おまかせ")) : bDuelCards ? FString(ChaosImpactMatch::GetDuelStageName(Shown))
			: FString(ChaosImpactMatch::GetStageName(Shown)).IsEmpty() ? ChaosImpactMatch::GetStageLabel(Shown)
			: FString::Printf(TEXT("%s"), ChaosImpactMatch::GetStageName(Shown));
		const FString Small = bRandom ? FString(TEXT("RANDOM")) : bDuelCards ? FString::Printf(TEXT("1v1 STAGE %d"), Shown + 1) : ChaosImpactMatch::GetStageLabel(Shown);
		const bool bEachMatch = Controller && Controller->GetPendingMatchRules().bTournament;
		const FString Note = bRandom && bEachMatch ? FString(TEXT("試合ごとに、ちがうステージをくじで決める")) : FString();
		const float NameSize = CP::HudFit(Name, bUpright ? 54.0f : 62.0f, W - 60.0f, TEXT("BlackItalic"));
		const float Foot = H - (Note.IsEmpty() ? 36.0f : 70.0f);
		Over.Text(Small, 26.0f, Foot - NameSize * 1.38f - 26.0f, 20.0f, WithAlpha(Accent, 0.95f), CP::ETextAlign::Left, TEXT("Black"));
		CP::HudText3D(Over, Name, 24.0f + (1.0f - Swap) * 24.0f, Foot - NameSize * 1.38f, NameSize, Paper, CP::ETextAlign::Left);
		if (!Note.IsEmpty())
		{
			Over.Text(Note, 28.0f, H - 60.0f, CP::HudFit(Note, bUpright ? 22.0f : 23.0f, W - 56.0f, TEXT("Bold")), WithAlpha(Paper, 0.88f), CP::ETextAlign::Left, TEXT("Bold"));
		}
		if (bRandom)
		{
			// A great question mark over the pictures going by, rocking a little.
			const float Rock = FMath::Sin(Now * 2.2f) * 10.0f;
			CP::HudText3D(CP::HudAbove(Over, 1), TEXT("？"), W * 0.5f + Rock, H * 0.12f, H * 0.42f, Paper, CP::ETextAlign::Center);
		}
		TopLayer += 12;
	}

	// ---- The small cards, the button that chooses, the way back.
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FMenuEntry& Entry = Entries[Index];
		const float X = Entry.Rect.Left, Y = Entry.Rect.Top, W = Entry.Rect.Right - Entry.Rect.Left, H = Entry.Rect.Bottom - Entry.Rect.Top;
		const float Blend = EaseOut(SelectBlend.IsValidIndex(Index) ? SelectBlend[Index] : (Index == SelectedIndex ? 1.0f : 0.0f));
		const bool bPressed = PressedIndex == Index;
		const float In = EaseOut((T - 0.1f - 0.035f * Index) / 0.32f);
		const int32 EntryLayer = TopLayer + Index * 16;
		if (Entry.Detail == TEXT("stageback"))
		{
			ChaosImpactModeMenu::FTile Tile;
			Tile.Rect = Entry.Rect.OffsetBy(FVector2D(0.0f, (1.0f - In) * 60.0f));
			Tile.Name = Entry.Title;
			Tile.Kind = TEXT("stageback");
			Tile.Accent = Entry.Accent;
			ChaosImpactModeMenu::PaintTile(Design, Elements, EntryLayer, Tile, Blend, bPressed, In, T);
			continue;
		}
		if (Entry.Detail == TEXT("stagego"))
		{
			// このステージで決定: a broad gold bar, a start sign on it.
			const FGeometry Box = ReplayLean(Design, X + (1.0f - In) * 70.0f, Y - 4.0f * Blend, W, H, bPressed ? 0.97f : 1.0f + 0.02f * Blend);
			const CP::FPainter P{Box, Elements, EntryLayer, In};
			P.Box(8.0f, 9.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
			if (Blend > 0.01f)
			{
				CP::HudPoly(P, ReplayBox(-5.0f, -5.0f, W + 10.0f, H + 10.0f), CP::SolidFill(WithAlpha(Paper, Blend * (0.6f + 0.35f * Pulse))), 1);
			}
			CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(FMath::Lerp(FLinearColor(0.75f, 0.5f, 0.05f, 1.0f), FLinearColor(1.0f, 0.8f, 0.2f, 1.0f), Blend),
				FMath::Lerp(FLinearColor(0.42f, 0.22f, 0.02f, 1.0f), FLinearColor(0.85f, 0.5f, 0.05f, 1.0f), Blend)));
			const CP::FPainter Up = CP::HudAbove(P, 2);
			Up.Box(0.0f, 0.0f, W, 4.0f, WithAlpha(Paper, 0.55f));
			const float Size = CP::HudFit(Entry.Title, H >= 76.0f ? 30.0f : 26.0f, W - 110.0f, TEXT("BlackItalic"));
			ReplaySign(CP::HudAbove(Up, 1), TEXT("play"), FVector2D(46.0f, H * 0.5f), H * 0.2f, CP::Ink);
			CP::HudAbove(Up, 1).Text(Entry.Title, 84.0f, (H - Size * 1.38f) * 0.5f, Size, CP::Ink, CP::ETextAlign::Left, TEXT("BlackItalic"));
			continue;
		}
		// A stage's card: its picture, its name under; the one shown large stays framed while the cursor is elsewhere.
		const bool bRandom = Index >= Stages;
		const bool bShown = Index == Shown;
		const float LabelH = bUpright ? 36.0f : 22.0f;
		const float PicH = H - LabelH;
		const FGeometry Box = ReplayLean(Design, X + (1.0f - In) * 60.0f, Y - 5.0f * Blend, W, H, bPressed ? 0.96f : 1.0f + 0.05f * Blend);
		const CP::FPainter P{Box, Elements, EntryLayer + (Blend > 0.01f ? 8 : 0), In};
		P.Box(6.0f, 7.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		if (Blend > 0.01f)
		{
			CP::HudPoly(P, ReplayBox(-5.0f, -5.0f, W + 10.0f, H + 10.0f), CP::SolidFill(WithAlpha(Gold, Blend * (0.6f + 0.35f * Pulse))), 1);
		}
		else if (bShown)
		{
			CP::HudPoly(P, ReplayBox(-3.0f, -3.0f, W + 6.0f, H + 6.0f), CP::SolidFill(WithAlpha(Paper, 0.85f)), 1);
		}
		CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(FLinearColor(0.06f, 0.08f, 0.17f, 1.0f), FLinearColor(0.012f, 0.016f, 0.04f, 1.0f)));
		const CP::FPainter Up = CP::HudAbove(P, 2);
		const float Light = Blend > 0.3f || bShown ? 1.0f : 0.72f;
		if (bRandom)
		{
			CP::HudPoly(Up, ReplayBox(0.0f, 0.0f, W, PicH), CP::MakeFill(FLinearColor(0.2f, 0.12f, 0.42f, 1.0f), FLinearColor(0.04f, 0.03f, 0.12f, 1.0f)));
			// (Dice dots in its corners, the question mark in its middle.)
			for (int32 Dot = 0; Dot < 4; ++Dot)
			{
				CP::RoundedBox(CP::HudAbove(Up, 1), Dot % 2 ? W - 20.0f : 10.0f, Dot / 2 ? PicH - 20.0f : 10.0f, 10.0f, 10.0f, 5.0f, WithAlpha(Paper, 0.35f + 0.25f * Light));
			}
			CP::HudText3D(CP::HudAbove(Up, 1), TEXT("？"), W * 0.5f, PicH * 0.5f - PicH * 0.42f, PicH * 0.6f, WithAlpha(Paper, Light), CP::ETextAlign::Center);
		}
		else if (const FSlateBrush* Shot = ShotOf(Index))
		{
			ReplayPicture(Up, *Shot, 0.0f, 0.0f, W, PicH, FLinearColor(Light, Light, Light, 1.0f));
		}
		else
		{
			const FString Number = FString::Printf(TEXT("%d"), Index + 1);
			CP::HudAbove(Up, 1).Text(Number, W * 0.5f, PicH * 0.14f, PicH * 0.52f, WithAlpha(Paper, 0.25f), CP::ETextAlign::Center, TEXT("BlackItalic"));
		}
		const CP::FPainter Over = CP::HudAbove(Up, 2);
		Over.Box(0.0f, 0.0f, W, 3.0f, Entry.Accent);
		Over.Box(0.0f, PicH, W, LabelH, FLinearColor(0.0f, 0.0f, 0.03f, 0.92f));
		Over.Box(0.0f, PicH, 4.0f, LabelH, Entry.Accent);
		const float NameSize = CP::HudFit(Entry.Title, bUpright ? 21.0f : 14.0f, W - 16.0f, TEXT("Bold"));
		CP::HudAbove(Over, 1).Text(Entry.Title, W * 0.5f + 2.0f, PicH + (LabelH - NameSize * 1.38f) * 0.5f, NameSize, WithAlpha(Paper, Blend > 0.3f || bShown ? 1.0f : 0.8f),
			CP::ETextAlign::Center, TEXT("Bold"));
	}
	TopLayer += Entries.Num() * 16 + 10;

	// The bar: what the cursor is on, and (not by touch) the keys.
	const FSlateRect Bar = StageSelectLayout::Bar(bUpright);
	if (Entries.IsValidIndex(SelectedIndex) && Bar.Right > Bar.Left)
	{
		const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(GetOwningPlayer());
		const float BarIn = EaseOut((T - 0.35f) / 0.35f);
		const bool bTouchKeys = IsPhoneLayout() && !ChaosImpactHints::IsPad(Device);
		ChaosImpactModeMenu::FTile Tile;
		Tile.Rect = Entries[SelectedIndex].Rect;
		Tile.Name = Entries[SelectedIndex].Title;
		Tile.Kind = Entries[SelectedIndex].Detail == TEXT("stage") ? (SelectedIndex >= Stages ? FString(TEXT("stagerandom")) : FString(TEXT("stage"))) : Entries[SelectedIndex].Detail;
		Tile.Accent = Entries[SelectedIndex].Accent;
		ChaosImpactModeMenu::SetPhone(IsPhoneLayout());
		ChaosImpactModeMenu::PaintInfoBar(Design, Elements, TopLayer, Tile, Bar.OffsetBy(FVector2D((1.0f - BarIn) * 80.0f, 0.0f)),
			bTouchKeys ? FString() : ChaosImpactHints::Confirm(Device), bTouchKeys ? FString() : ChaosImpactHints::Back(Device), BarIn, T);
		TopLayer += 20;
	}
	return TopLayer + 10;
}

int32 UChaosImpactMenuWidget::PaintReplayList(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float T) const
{
	namespace CP = ChaosImpactPaint;
	PaintHeader(Design, Elements, Layer, TEXT("REPLAY"), T);
	const bool bUpright = IsPortraitCanvas();
	const float Now = static_cast<float>(FPlatformTime::Seconds());
	const float Pulse = 0.5f + 0.5f * FMath::Sin(Now * 4.0f);
	const int32 Saved = ReplayRows.FilterByPredicate([](const FChaosImpactReplayInfo& Row) { return Row.bSaved; }).Num();

	// How many are kept, of 30: the number and a gauge, at the header's end.
	{
		const float Right = bUpright ? 840.0f : 1490.0f;
		const float Top = bUpright ? 170.0f : 104.0f;
		const CP::FPainter G{Design, Elements, Layer + 4, EaseOut((T - 0.2f) / 0.3f)};
		const FString Number = FString::Printf(TEXT("%d"), Saved);
		const FString Of = FString::Printf(TEXT("/ %d"), UChaosImpactReplaySubsystem::MaxSaved);
		const float OfW = CP::HudMeasure(Of, 20.0f, TEXT("Black"));
		G.Text(Of, Right, Top + 12.0f, 20.0f, WithAlpha(Paper, 0.7f), CP::ETextAlign::Right, TEXT("Black"));
		CP::HudText3D(G, Number, Right - OfW - 16.0f, Top - 4.0f, 34.0f, Saved >= UChaosImpactReplaySubsystem::MaxSaved ? Fire : Gold, CP::ETextAlign::Right);
		const float NumberW = CP::HudMeasure(Number, 34.0f, TEXT("BlackItalic"));
		G.Text(TEXT("保存したリプレイ"), Right - OfW - NumberW - 30.0f, Top + 12.0f, 18.0f, WithAlpha(Paper, 0.8f), CP::ETextAlign::Right, TEXT("Bold"));
		const float GaugeW = 260.0f;
		for (int32 Tick = 0; Tick < UChaosImpactReplaySubsystem::MaxSaved; ++Tick)
		{
			const float TW = GaugeW / UChaosImpactReplaySubsystem::MaxSaved;
			G.Box(Right - GaugeW + Tick * TW, Top + 44.0f, TW - 2.0f, 6.0f, Tick < Saved ? Gold : FLinearColor(0.2f, 0.24f, 0.36f, 0.8f));
		}
	}

	if (ReplayRows.IsEmpty())
	{
		// Nothing yet: where they come from, under a turning replay sign.
		const FSlateRect First = ReplayListLayout::Row(bUpright, 0);
		const FSlateRect Box(First.Left, bUpright ? 236.0f : First.Top, bUpright ? 840.0f : 1490.0f, bUpright ? 1250.0f : 600.0f);
		const float W = Box.Right - Box.Left, H = Box.Bottom - Box.Top;
		const float In = EaseOut(T / 0.35f);
		const FGeometry Panel = ReplayLean(Design, Box.Left + (1.0f - In) * 60.0f, Box.Top, W, H);
		const CP::FPainter P{Panel, Elements, Layer + 10, In};
		P.Box(10.0f, 12.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		CP::HudPoly(P, ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(FLinearColor(0.05f, 0.07f, 0.15f, 0.96f), FLinearColor(0.012f, 0.016f, 0.04f, 0.96f)));
		const CP::FPainter Up = CP::HudAbove(P, 1);
		Up.Box(0.0f, 0.0f, 10.0f, H, FLinearColor(0.66f, 0.46f, 1.0f, 1.0f));
		const FVector2D Mid(W * 0.5f, H * 0.5f - 70.0f);
		// (Kept within a turn: a clock this large loses the arc's points.)
		const float Turn = FMath::Fmod(Now * 40.0f, 360.0f);
		Up.Arc(Mid, 54.0f, Turn + 40.0f, Turn + 330.0f, WithAlpha(Paper, 0.35f), 8.0f);
		ReplaySign(Up, TEXT("play"), Mid, 30.0f, WithAlpha(FLinearColor(0.66f, 0.46f, 1.0f, 1.0f), 0.8f));
		const FString Line1 = TEXT("まだリプレイがありません");
		const FString Line2 = TEXT("VSのバトルが終わると、そのバトルがここに入ります");
		const FString Line3 = TEXT("結果画面の「リプレイを保存」か、ここの「保存」で残せます（30件まで）");
		CP::HudText3D(Up, Line1, W * 0.5f, H * 0.5f + 10.0f, CP::HudFit(Line1, 38.0f, W - 80.0f, TEXT("BlackItalic")), Paper, CP::ETextAlign::Center);
		Up.Text(Line2, W * 0.5f, H * 0.5f + 82.0f, CP::HudFit(Line2, 20.0f, W - 80.0f, TEXT("Bold")), WithAlpha(Paper, 0.75f), CP::ETextAlign::Center, TEXT("Bold"));
		Up.Text(Line3, W * 0.5f, H * 0.5f + 116.0f, CP::HudFit(Line3, 18.0f, W - 80.0f, TEXT("Bold")), WithAlpha(Paper, 0.6f), CP::ETextAlign::Center, TEXT("Bold"));
	}

	int32 TopLayer = Layer + 20;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FMenuEntry& Entry = Entries[Index];
		const float X = Entry.Rect.Left, Y = Entry.Rect.Top, W = Entry.Rect.Right - Entry.Rect.Left, H = Entry.Rect.Bottom - Entry.Rect.Top;
		const float Blend = EaseOut(SelectBlend.IsValidIndex(Index) ? SelectBlend[Index] : (Index == SelectedIndex ? 1.0f : 0.0f));
		const bool bPressed = PressedIndex == Index;
		const float In = EaseOut((T - 0.08f - 0.05f * Index) / 0.35f);
		const int32 Row = ReplayRowOf(Index);
		const int32 EntryLayer = Layer + 20 + Index * 24;
		TopLayer = FMath::Max(TopLayer, EntryLayer + 24);
		if (Entry.Detail == TEXT("back"))
		{
			ChaosImpactModeMenu::FTile Tile;
			Tile.Rect = Entry.Rect.OffsetBy(FVector2D(0.0f, (1.0f - In) * 60.0f));
			Tile.Name = Entry.Title;
			Tile.Kind = TEXT("replayback");
			Tile.Accent = Entry.Accent;
			ChaosImpactModeMenu::PaintTile(Design, Elements, EntryLayer, Tile, Blend, bPressed, In, T);
			continue;
		}
		const FGeometry Box = ReplayLean(Design, X + (1.0f - In) * 70.0f + (Row != INDEX_NONE ? 14.0f * Blend : 0.0f), Y, W, H, bPressed ? 0.97f : 1.0f);
		const CP::FPainter P{Box, Elements, EntryLayer, In};
		if (Row != INDEX_NONE)
		{
			// A row: the stage's picture, the rule big, the stage / when / how long, the faces of who played (the winner crowned).
			const FChaosImpactReplayInfo& Info = ReplayRows[Row];
			const bool bPick = Row == ReplayPick;
			P.Box(8.0f, 9.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
			if (Blend > 0.01f)
			{
				CP::HudPoly(P, ReplayBox(-5.0f, -5.0f, W + 10.0f, H + 10.0f), CP::SolidFill(WithAlpha(Gold, Blend * (0.55f + 0.35f * Pulse))), 1);
			}
			const FLinearColor Top = bPick ? FLinearColor(0.12f, 0.17f, 0.36f, 0.98f) : FLinearColor(0.05f, 0.07f, 0.14f, 0.96f);
			CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(Top, FLinearColor(0.012f, 0.016f, 0.04f, 0.97f)));
			const CP::FPainter Up = CP::HudAbove(P, 2);
			const float TH = H - 14.0f;
			const float TW = TH * 16.0f / 9.0f;
			if (const FSlateBrush* Shot = ReplayStagePicture(Info))
			{
				ReplayPicture(Up, *Shot, 14.0f, 7.0f, TW, TH, FLinearColor(1.0f, 1.0f, 1.0f, bPick || Blend > 0.5f ? 1.0f : 0.75f));
			}
			else
			{
				Up.Box(14.0f, 7.0f, TW, TH, FMath::Lerp(FLinearColor(0.04f, 0.05f, 0.1f, 1.0f), Entry.Accent, 0.25f));
			}
			const CP::FPainter Over = CP::HudAbove(P, 3);
			Over.Box(0.0f, 0.0f, 8.0f, H, Entry.Accent);
			Over.Outline(14.0f, 7.0f, TW, TH, WithAlpha(Paper, 0.25f + 0.5f * Blend), 2.0f);
			if (Blend > 0.01f)
			{
				// (Chosen: a play sign over its picture.)
				const FVector2D Mid(14.0f + TW * 0.5f, 7.0f + TH * 0.5f);
				Over.Disc(Mid, 22.0f * Blend, WithAlpha(CP::Navy, 0.7f * Blend));
				ReplaySign(CP::HudAbove(Over, 1), TEXT("play"), Mid + FVector2D(2.0, 0.0), 13.0f * Blend, WithAlpha(Gold, Blend));
			}
			// The faces on the right (up to 6; the rest a number).
			const int32 Faces = FMath::Min(Info.Players.Num(), 6);
			const float FaceSize = 30.0f;
			const float FaceStep = 33.0f;
			const float FacesW = Faces > 0 ? (Faces - 1) * FaceStep + FaceSize : 0.0f;
			const float FacesX = W - 18.0f - FacesW - (Info.Players.Num() > 6 ? 34.0f : 0.0f);
			for (int32 Face = 0; Face < Faces; ++Face)
			{
				const bool bWinner = !Info.Winner.IsEmpty() && Info.Players[Face] == Info.Winner;
				const int32 Character = Info.Characters.IsValidIndex(Face) ? Info.Characters[Face] : INDEX_NONE;
				const int32 Team = Info.Teams.IsValidIndex(Face) ? Info.Teams[Face] : INDEX_NONE;
				ReplayFace(CP::HudAbove(Over, 2), FacesX + Face * FaceStep, H - FaceSize - 12.0f, FaceSize, Character, Info.Players[Face],
					Team >= 0 ? ChaosImpactMatch::GetTeamColor(Team) : Muted, bWinner);
			}
			if (Info.Players.Num() > 6)
			{
				Over.Text(FString::Printf(TEXT("+%d"), Info.Players.Num() - 6), W - 18.0f, H - FaceSize - 8.0f, 18.0f, WithAlpha(Paper, 0.8f), CP::ETextAlign::Right, TEXT("Black"));
			}
			// The words.
			const float TextX = 14.0f + TW + 18.0f;
			const float TextW = FacesX - TextX - 14.0f;
			CP::HudText3D(Over, Info.Rule, TextX, 8.0f, CP::HudFit(Info.Rule, 27.0f, TextW, TEXT("BlackItalic")), Paper, CP::ETextAlign::Left);
			const FString Line = FString::Printf(TEXT("%s　%s"), *Info.Stage, *Info.When.ToString(TEXT("%m/%d %H:%M")));
			Over.Text(Line, TextX, H - 32.0f, CP::HudFit(Line, 17.0f, TextW, TEXT("Bold")), WithAlpha(Paper, 0.72f), CP::ETextAlign::Left, TEXT("Bold"));
			// Top right: how long, and a mark on the last battle (not saved yet).
			float ChipX = W - 16.0f;
			const FString Length = ReplayLength(Info.Seconds);
			ChipX -= CP::HudMeasure(Length, 14.0f, TEXT("Bold")) + 14.0f * 1.2f;
			ReplayChip(Over, ChipX, 9.0f, Length, 14.0f, FLinearColor(0.0f, 0.0f, 0.02f, 0.7f), Paper);
			if (!Info.bSaved)
			{
				const FString Mark = TEXT("前回のバトル");
				ChipX -= CP::HudMeasure(Mark, 14.0f, TEXT("Bold")) + 14.0f * 1.2f + 6.0f;
				ReplayChip(Over, ChipX, 9.0f, Mark, 14.0f, WithAlpha(Ice, 0.85f + 0.15f * Pulse), Paper);
			}
			continue;
		}
		// A button: 再生, 保存 / 削除, 削除する / やめる, the page arrows.
		const bool bArrow = Entry.Detail == TEXT("rp_up") || Entry.Detail == TEXT("rp_down");
		const FLinearColor Accent = Entry.Accent;
		P.Box(7.0f, 8.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		if (Entry.bDisabled)
		{
			CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(0.0f, 0.0f, W, H), CP::SolidFill(FLinearColor(0.05f, 0.055f, 0.075f, 0.92f)), 1);
		}
		else
		{
			CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(FMath::Lerp(FLinearColor(0.06f, 0.08f, 0.16f, 0.97f), Accent, 0.45f),
				FMath::Lerp(FLinearColor(0.01f, 0.014f, 0.035f, 0.97f), Accent, 0.18f)));
			// Chosen: filling white from the left.
			CP::HudAbove(P, 2).Box(0.0f, 0.0f, W * Blend, H, WithAlpha(Paper, 0.96f));
			CP::HudAbove(P, 3).Box(0.0f, H - 5.0f, W, 5.0f, WithAlpha(Accent, 0.9f));
		}
		const FLinearColor Words = Entry.bDisabled ? WithAlpha(Paper, 0.3f) : FMath::Lerp(Paper, CP::Ink, Blend);
		const FString Sign = bArrow ? (Entry.Detail == TEXT("rp_up") ? TEXT("up") : TEXT("down"))
			: Entry.Detail == TEXT("rp_play") ? (bReplayConfirm ? TEXT("delete") : TEXT("play"))
			: bReplayConfirm ? TEXT("cancel") : Entry.Title == TEXT("削除") ? TEXT("delete") : TEXT("save");
		if (bArrow)
		{
			ReplaySign(CP::HudAbove(P, 4), Sign, FVector2D(W * 0.5f, H * 0.5f), 14.0f, Entry.bDisabled ? WithAlpha(Paper, 0.25f) : Words);
			continue;
		}
		const float SignR = H * 0.2f;
		const float Size = CP::HudFit(Entry.Title, 30.0f, W - SignR * 2.0f - 46.0f, TEXT("BlackItalic"));
		const float LabelW = CP::HudMeasure(Entry.Title, Size, TEXT("BlackItalic"));
		const float GroupW = SignR * 2.0f + 12.0f + LabelW;
		const float GX = (W - GroupW) * 0.5f;
		ReplaySign(CP::HudAbove(P, 4), Sign, FVector2D(GX + SignR, H * 0.5f - 2.0f), SignR,
			Entry.bDisabled ? WithAlpha(Paper, 0.25f) : FMath::Lerp(Accent == Muted ? Paper : FMath::Lerp(Accent, Paper, 0.35f), CP::Ink, Blend));
		CP::HudAbove(P, 4).Text(Entry.Title, GX + SignR * 2.0f + 12.0f, (H - Size * 1.38f) * 0.5f - 2.0f, Size, Words, CP::ETextAlign::Left, TEXT("BlackItalic"));
	}

	if (ReplayRows.IsValidIndex(ReplayPick))
	{
		// The chosen one's card: its stage big (the rule over it), then who played, the winner crowned.
		const FChaosImpactReplayInfo& Info = ReplayRows[ReplayPick];
		const FSlateRect Card = ReplayListLayout::Card(bUpright);
		const float W = Card.Right - Card.Left, H = Card.Bottom - Card.Top;
		const float PH = ReplayListLayout::PictureH(bUpright);
		const float In = EaseOut((T - 0.12f) / 0.35f);
		const float Swap = EaseOut(static_cast<float>(FPlatformTime::Seconds() - ReplayPickedAt) / 0.22f);
		const FGeometry Box = ReplayLean(Design, Card.Left + (1.0f - In) * 80.0f + (1.0f - Swap) * 18.0f, Card.Top, W, H);
		const CP::FPainter P{Box, Elements, TopLayer, In};
		P.Box(10.0f, 12.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::HudPoly(CP::HudAbove(P, 1), ReplayBox(-3.0f, -3.0f, W + 6.0f, H + 6.0f), CP::SolidFill(CP::Navy), 1);
		CP::HudPoly(CP::HudAbove(P, 2), ReplayBox(0.0f, 0.0f, W, H), CP::MakeFill(FLinearColor(0.05f, 0.07f, 0.15f, 0.98f), FLinearColor(0.012f, 0.016f, 0.04f, 0.98f)));
		const CP::FPainter Pic = CP::HudAbove(P, 3);
		if (const FSlateBrush* Shot = ReplayStagePicture(Info))
		{
			ReplayPicture(Pic, *Shot, 0.0f, 0.0f, W, PH, FLinearColor(1.0f, 1.0f, 1.0f, Swap));
		}
		else
		{
			Pic.Box(0.0f, 0.0f, W, PH, FLinearColor(0.08f, 0.1f, 0.2f, 1.0f));
			CP::HudAbove(Pic, 1).Text(Info.Stage, W * 0.5f, PH * 0.3f, CP::HudFit(Info.Stage, 60.0f, W - 40.0f, TEXT("BlackItalic")), WithAlpha(Paper, 0.12f),
				CP::ETextAlign::Center, TEXT("BlackItalic"));
		}
		// The picture darkening toward its foot, where the rule stands.
		CP::HudPoly(CP::HudAbove(P, 5), ReplayBox(0.0f, PH * 0.38f, W, PH * 0.62f),
			CP::MakeFill(FLinearColor(0.0f, 0.0f, 0.02f, 0.0f), FLinearColor(0.0f, 0.0f, 0.03f, 0.92f)), 6);
		const CP::FPainter Over = CP::HudAbove(P, 7);
		Over.Box(0.0f, 0.0f, W, 5.0f, Info.bSaved ? Gold : Ice);
		// Chips over the picture: saved or not, where it was played, 1v1; how long on the right.
		float ChipX = 16.0f;
		ChipX += ReplayChip(Over, ChipX, 16.0f, Info.bSaved ? TEXT("保存ずみ") : TEXT("未保存"), 16.0f,
			Info.bSaved ? WithAlpha(Gold, 0.92f) : WithAlpha(Ice, 0.92f), Info.bSaved ? CP::Ink : Paper) + 8.0f;
		ChipX += ReplayChip(Over, ChipX, 16.0f, Info.bOnline ? TEXT("通信") : TEXT("ローカル"), 16.0f, FLinearColor(0.0f, 0.0f, 0.03f, 0.72f), Paper) + 8.0f;
		if (Info.bDuel)
		{
			ReplayChip(Over, ChipX, 16.0f, TEXT("1対1"), 16.0f, FLinearColor(0.0f, 0.0f, 0.03f, 0.72f), Paper);
		}
		const FString Length = ReplayLength(Info.Seconds);
		const float LengthW = CP::HudMeasure(Length, 20.0f, TEXT("Black"));
		CP::RoundedBox(Over, W - 34.0f - LengthW - 30.0f, 12.0f, LengthW + 46.0f, 34.0f, 17.0f, FLinearColor(0.0f, 0.0f, 0.03f, 0.78f));
		ReplaySign(CP::HudAbove(Over, 1), TEXT("play"), FVector2D(W - 34.0f - LengthW - 10.0f, 29.0f), 8.0f, Gold);
		CP::HudAbove(Over, 1).Text(Length, W - 22.0f, 14.0f, 20.0f, Paper, CP::ETextAlign::Right, TEXT("Black"));
		const float RuleSize = CP::HudFit(Info.Rule, bUpright ? 40.0f : 38.0f, W - 40.0f, TEXT("BlackItalic"));
		CP::HudText3D(Over, Info.Rule, 20.0f, PH - 46.0f - RuleSize * 1.38f, RuleSize, Paper, CP::ETextAlign::Left);
		const FString Under = FString::Printf(TEXT("%s　・　%s"), *Info.Stage, *Info.When.ToString(TEXT("%Y/%m/%d %H:%M")));
		Over.Text(Under, 22.0f, PH - 34.0f, CP::HudFit(Under, 18.0f, W - 44.0f, TEXT("Bold")), WithAlpha(Paper, 0.85f), CP::ETextAlign::Left, TEXT("Bold"));
		if (bReplayConfirm)
		{
			// The question, over where the players are.
			const float QY = PH + 10.0f;
			const float QH = H - PH - 20.0f;
			CP::HudPoly(Over, ReplayBox(12.0f, QY, W - 24.0f, QH), CP::SolidFill(FLinearColor(0.42f, 0.03f, 0.06f, 0.75f + 0.15f * Pulse)), 1);
			ReplaySign(CP::HudAbove(Over, 1), TEXT("delete"), FVector2D(48.0f, QY + QH * 0.5f), 20.0f, Paper);
			const FString Ask = TEXT("このリプレイを削除しますか？");
			const FString Note = TEXT("削除すると元に戻せません");
			CP::HudText3D(CP::HudAbove(Over, 1), Ask, 84.0f, QY + QH * 0.5f - 38.0f, CP::HudFit(Ask, 26.0f, W - 120.0f, TEXT("BlackItalic")), Paper);
			CP::HudAbove(Over, 1).Text(Note, 86.0f, QY + QH * 0.5f + 6.0f, CP::HudFit(Note, 17.0f, W - 120.0f, TEXT("Bold")), WithAlpha(Paper, 0.85f),
				CP::ETextAlign::Left, TEXT("Bold"));
		}
		else
		{
			// Who played: a face and a name each (two columns lying, four upright), the winner in gold under a crown.
			// (Bigger while there are few: the rows share the room under the picture.)
			const int32 Columns = bUpright ? 4 : 2;
			const int32 Most = 8;
			const float ColW = (W - 40.0f) / Columns;
			const int32 RowsUsed = FMath::Max(1, FMath::DivideAndRoundUp(FMath::Min(Info.Players.Num(), Most), Columns));
			const float RowH = FMath::Min(bUpright ? 70.0f : 58.0f, (H - PH - 30.0f) / RowsUsed);
			const float Face = FMath::Min(RowH - 12.0f, 44.0f);
			for (int32 Name = 0; Name < FMath::Min(Info.Players.Num(), Most); ++Name)
			{
				const bool bWinner = !Info.Winner.IsEmpty() && Info.Players[Name] == Info.Winner;
				const bool bMore = Name == Most - 1 && Info.Players.Num() > Most;
				const FString Shown = bMore ? FString::Printf(TEXT("ほか%d人"), Info.Players.Num() - Most + 1) : Info.Players[Name];
				const float NX = 20.0f + (Name % Columns) * ColW;
				// (The block in the middle of the room under the picture.)
				const float NY = PH + 18.0f + FMath::Max(0.0f, (H - PH - 30.0f - RowsUsed * RowH) * 0.5f) + (Name / Columns) * RowH + (RowH - 12.0f - Face) * 0.5f;
				const int32 Team = Info.Teams.IsValidIndex(Name) ? Info.Teams[Name] : INDEX_NONE;
				const FLinearColor Side = Team >= 0 ? ChaosImpactMatch::GetTeamColor(Team) : Muted;
				if (!bMore)
				{
					ReplayFace(Over, NX, NY, Face, Info.Characters.IsValidIndex(Name) ? Info.Characters[Name] : INDEX_NONE, Info.Players[Name], Side, bWinner);
				}
				const FLinearColor NameColor = bWinner ? Gold : Info.Humans.IsValidIndex(Name) && Info.Humans[Name] ? Paper : WithAlpha(Paper, 0.78f);
				if (bUpright)
				{
					Over.Text(Shown, NX + Face + 10.0f, NY + Face * 0.5f - 11.0f, CP::HudFit(Shown, 18.0f, ColW - Face - 16.0f, TEXT("Bold")), NameColor,
						CP::ETextAlign::Left, TEXT("Bold"));
				}
				else
				{
					const float NameSize = CP::HudFit(Shown, FMath::Clamp(Face * 0.62f, 17.0f, 24.0f), ColW - Face - 16.0f, TEXT("Bold"));
					Over.Text(Shown, NX + Face + 12.0f, NY + (Face - NameSize * 1.38f) * 0.5f, NameSize, NameColor, CP::ETextAlign::Left, TEXT("Bold"));
				}
			}
			if (Info.Winner.IsEmpty())
			{
				ReplayChip(Over, W - 120.0f, H - 40.0f, TEXT("勝者なし"), 15.0f, FLinearColor(0.0f, 0.0f, 0.03f, 0.7f), WithAlpha(Paper, 0.8f));
			}
		}
		TopLayer += 40;
	}

	// The page in a long list: a slim track between the arrows.
	if (ReplayRows.Num() > ReplayListLayout::Rows)
	{
		const FSlateRect UpBox = ReplayListLayout::Up(bUpright), DownBox = ReplayListLayout::Down(bUpright);
		const float TrackTop = UpBox.Bottom + 12.0f, TrackH = DownBox.Top - 12.0f - TrackTop;
		const float CX = (UpBox.Left + UpBox.Right) * 0.5f;
		const CP::FPainter S{Design, Elements, TopLayer};
		CP::RoundedBox(S, CX - 4.0f, TrackTop, 8.0f, TrackH, 4.0f, FLinearColor(0.12f, 0.15f, 0.26f, 0.9f));
		const float Part = static_cast<float>(ReplayListLayout::Rows) / ReplayRows.Num();
		const float From = static_cast<float>(ReplayTop) / ReplayRows.Num();
		CP::RoundedBox(CP::HudAbove(S, 1), CX - 4.0f, TrackTop + TrackH * From, 8.0f, FMath::Max(TrackH * Part, 26.0f), 4.0f, Gold);
		const FString Page = FString::Printf(TEXT("%d-%d / %d"), ReplayTop + 1, FMath::Min(ReplayTop + ReplayListLayout::Rows, ReplayRows.Num()), ReplayRows.Num());
		// (Over the list's right end, clear of the header's stripes.)
		S.Text(Page, bUpright ? 840.0f : ReplayListLayout::Row(bUpright, 0).Right, bUpright ? DownBox.Bottom + 6.0f : ReplayListLayout::Row(bUpright, 0).Top - 30.0f, 17.0f, WithAlpha(Paper, 0.65f), CP::ETextAlign::Right, TEXT("Bold"));
		TopLayer += 4;
	}

	// The bar: what the cursor is on, and (not by touch) the keys.
	if (Entries.IsValidIndex(SelectedIndex))
	{
		const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(GetOwningPlayer());
		const float BarIn = EaseOut((T - 0.35f) / 0.35f);
		const bool bTouchKeys = IsPhoneLayout() && !ChaosImpactHints::IsPad(Device);
		ChaosImpactModeMenu::FTile Tile;
		Tile.Rect = Entries[SelectedIndex].Rect;
		const int32 Row = ReplayRowOf(SelectedIndex);
		Tile.Name = Row != INDEX_NONE ? ReplayRows[Row].Rule : Entries[SelectedIndex].Title;
		Tile.Kind = ReplayEntryKind(SelectedIndex);
		Tile.Accent = Row != INDEX_NONE ? FLinearColor(0.66f, 0.46f, 1.0f, 1.0f) : Entries[SelectedIndex].Accent;
		const FSlateRect Bar = ReplayListLayout::Bar(bUpright);
		ChaosImpactModeMenu::SetPhone(IsPhoneLayout());
		ChaosImpactModeMenu::PaintInfoBar(Design, Elements, TopLayer, Tile, Bar.OffsetBy(FVector2D((1.0f - BarIn) * 80.0f, 0.0f)),
			bTouchKeys ? FString() : ChaosImpactHints::Confirm(Device), bTouchKeys ? FString() : ChaosImpactHints::Back(Device), BarIn, T);
		TopLayer += 20;
	}
	return TopLayer + 10;
}

int32 UChaosImpactMenuWidget::SpatialMove(const int32 From, const bool bLeft, const bool bRight, const bool bUp, const bool bDown) const
{
	if (!Entries.IsValidIndex(From) || !(bLeft || bRight || bUp || bDown))
	{
		return From;
	}
	const FVector2D Way(bRight ? 1.0 : bLeft ? -1.0 : 0.0, bDown ? 1.0 : bUp ? -1.0 : 0.0);
	const FSlateRect& Here = Entries[From].Rect;
	const FVector2D At((Here.Left + Here.Right) * 0.5, (Here.Top + Here.Bottom) * 0.5);
	int32 Best = From;
	double BestScore = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Index == From)
		{
			continue;
		}
		const FSlateRect& There = Entries[Index].Rect;
		// From this tile's edge toward the other's nearest point (a tall tile beside two short ones reaches both).
		const FVector2D Near(FMath::Clamp(At.X, static_cast<double>(There.Left), static_cast<double>(There.Right)),
			FMath::Clamp(At.Y, static_cast<double>(There.Top), static_cast<double>(There.Bottom)));
		const FVector2D Centre((There.Left + There.Right) * 0.5, (There.Top + There.Bottom) * 0.5);
		const FVector2D To = (Near - At).IsNearlyZero() ? Centre - At : Near - At;
		const double Along = FVector2D::DotProduct(To, Way);
		if (Along <= 1.0)
		{
			continue;
		}
		const double Across = FMath::Abs(FVector2D::CrossProduct(To, Way));
		const double Score = Along + Across * 2.2;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Index;
		}
	}
	return Best;
}

bool UChaosImpactMenuWidget::IsPhoneBuild()
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	return true;
#else
	static const bool bTouch = FParse::Param(FCommandLine::Get(), TEXT("CITouch"));
	return bTouch;
#endif
}

bool UChaosImpactMenuWidget::IsOnlineMenuScreen(const EChaosImpactScreen Which)
{
	// The online menus laid out for a phone (both ways): the online menu, 合言葉マッチ and its screens, 戦績, 回線チェック,
	// トーナメント.
	return Which == EChaosImpactScreen::MultiReady || Which == EChaosImpactScreen::OnlinePrivate || Which == EChaosImpactScreen::OnlineName
		|| Which == EChaosImpactScreen::OnlinePassword || Which == EChaosImpactScreen::OnlineRoomName || Which == EChaosImpactScreen::RoomList
		|| Which == EChaosImpactScreen::OnlineStatus || Which == EChaosImpactScreen::OnlineConnecting || Which == EChaosImpactScreen::OnlineRecord
		|| Which == EChaosImpactScreen::LineCheck || Which == EChaosImpactScreen::TourneyList || Which == EChaosImpactScreen::TourneyCreate
		|| Which == EChaosImpactScreen::OnlineHistory || Which == EChaosImpactScreen::OnlineRanking
		|| Which == EChaosImpactScreen::Gallery || Which == EChaosImpactScreen::DuelFound;
}

bool UChaosImpactMenuWidget::HasPortraitLayout(const EChaosImpactScreen Which)
{
	// The screens laid out upright too (the rest stay landscape, letterboxed, until they are).
	return Which == EChaosImpactScreen::Title || Which == EChaosImpactScreen::ModeSelect || Which == EChaosImpactScreen::VSSelect
		|| Which == EChaosImpactScreen::PracticeSelect || Which == EChaosImpactScreen::MyRoom || Which == EChaosImpactScreen::MovieRoom
		|| Which == EChaosImpactScreen::ReplayList || Which == EChaosImpactScreen::TrainingSetup || Which == EChaosImpactScreen::CharacterSelect || Which == EChaosImpactScreen::MatchRules
		|| Which == EChaosImpactScreen::StageSelect || Which == EChaosImpactScreen::Pause || Which == EChaosImpactScreen::Settings
		|| Which == EChaosImpactScreen::ColourEdit || Which == EChaosImpactScreen::MyCharaMaker || Which == EChaosImpactScreen::DojoSelect
		|| Which == EChaosImpactScreen::TourneyEntry
		|| Which == EChaosImpactScreen::TourneySeat || Which == EChaosImpactScreen::MatchEnd || IsOnlineMenuScreen(Which);
}

void UChaosImpactMenuWidget::UpdateMenuCanvas(const FGeometry& Geometry)
{
	const FVector2D View = Geometry.GetLocalSize();
	const bool bUpright = IsPhoneLayout() && View.Y > View.X && HasPortraitLayout(Screen);
	const FVector2D Wanted = bUpright ? FVector2D(900.0, 1600.0) : FVector2D(1600.0, 900.0);
	if (!GMenuCanvas.Equals(Wanted))
	{
		GMenuCanvas = Wanted;
		BuildEntries();
	}
}

void UChaosImpactMenuWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	CSV_SCOPED_TIMING_STAT_EXCLUSIVE(CIMenuTick);
	UpdateMenuCanvas(MyGeometry);
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (Screen == EChaosImpactScreen::MatchEnd && !Entries.IsEmpty())
	{
		// (リプレイ: 準備中 turns into 保存 as soon as the recording has been written.)
		const UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this);
		const FMenuEntry* Save = Entries.FindByPredicate([](const FMenuEntry& Entry) { return Entry.Detail == TEXT("replay_save"); });
		if (Replays && Save && Save->bDisabled && Save->Title == TEXT("リプレイ準備中") && !Replays->IsRecording())
		{
			const int32 Keep = SelectedIndex;
			BuildEntries();
			SelectedIndex = FMath::Clamp(Keep, 0, FMath::Max(Entries.Num() - 1, 0));
		}
	}
	// (The menus pause the game: the cursor follows the device from here too.)
	if (AChaosImpactPlayerController* Player = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
	{
		Player->SyncCursorToLastDevice();
		KeepMenuFocus(Player);
	}
	if (DojoInviteVideo)
	{
		// The invitation's picture: the lesson list, its cursor stepping down a group and on to the next group by itself,
		// the picked lesson's clip playing in its preview as it does there.
		const bool bShown = Screen == EChaosImpactScreen::ModeSelect && bDojoInvite && DojoInviteMenu;
		const double Clock = FPlatformTime::Seconds();
		if (bShown && Clock >= DojoInviteStepAt)
		{
			++DojoInviteSteps;
			if (DojoInviteSteps % 4 == 0)
			{
				DojoInviteMenu->SetTab(DojoInviteMenu->GetTab() + 1);
			}
			else
			{
				DojoInviteMenu->MoveSelection(1);
			}
			DojoInviteStepAt = Clock + 1.8;
		}
		DojoInviteVideo->Want(bShown ? DojoInviteMenu->GetSelectedClip() : FString());
		DojoInviteVideo->Tick();
	}
	// Slate continues to animate while the gameplay world is paused.
	const double Now = FPlatformTime::Seconds();
	// The title's arrival waits behind a loading screen (it starts from the top once that has gone), and runs on a clock
	// whose steps are kept short: the first frames after a level loads come slowly, and it was seen from its middle.
	if (Screen == EChaosImpactScreen::Title)
	{
		if (const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(this); Loading && Loading->IsShowing())
		{
			ScreenStartedAt = Now;
		}
		else if (Now - ScreenStartedAt < ChaosImpactTitleIntro::SettledAt + 0.5)
		{
			const double Shown = FMath::Min(static_cast<double>(AnimationSeconds) + FMath::Min(static_cast<double>(InDeltaTime), 1.0 / 30.0),
				Now - ScreenStartedAt);
			ScreenStartedAt = Now - Shown;
		}
	}
	AnimationSeconds = static_cast<float>(Now - ScreenStartedAt);
	// The title's arrival: each moment's sound as it comes (from the top again whenever the title opens again).
	if (Screen == EChaosImpactScreen::Title)
	{
		if (AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			if (AChaosImpactTitleDemo* Demo = Owner->GetTitleDemo())
			{
				// (The camera pulls back from the landing, as the dark parts.)
				Demo->SetIntroTime(AnimationSeconds - ChaosImpactTitleIntro::ImpactAt);
			}
		}
		if (AnimationSeconds < TitleSoundsAt)
		{
			TitleSoundsAt = -1.0f;
		}
		ChaosImpactTitleIntro::PlaySounds(this, TitleSoundsAt, AnimationSeconds);
		TitleSoundsAt = AnimationSeconds;
	}
	else
	{
		TitleSoundsAt = -1.0f;
	}
	// The cursor moved to another entry (keys, stick or mouse): a tick. A new screen starting on its first does not.
	if (Screen == SoundScreen && SelectedIndex != SoundSelectedIndex && SoundSelectedIndex != INDEX_NONE && Entries.IsValidIndex(SelectedIndex))
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiMove);
	}
	SoundScreen = Screen;
	SoundSelectedIndex = SelectedIndex;
#if !UE_BUILD_SHIPPING
	// Development: -CIDevModePicker opens the rules screen's list of every kind of match (a screenshot of it).
	{
		static bool bDevPickerDone = false;
		if (!bDevPickerDone && Screen == EChaosImpactScreen::MatchRules && AnimationSeconds > 1.0f && FParse::Param(FCommandLine::Get(), TEXT("CIDevModePicker")))
		{
			bDevPickerDone = true;
			OpenModePicker(true);
		}
	}
	// Development: -CIDevColourEditBack=<from screen index>: opens カラーエディット from the online menu (or the pause menu) and
	// presses Escape in it, to check where it goes back to.
	{
		static int32 DevColourStep = 0;
		int32 DevColourFrom = -1;
		if (DevColourStep < 3 && FParse::Value(FCommandLine::Get(), TEXT("CIDevColourEditBack="), DevColourFrom) && AnimationSeconds > 1.5f)
		{
			AChaosImpactPlayerController* DevOwner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
			if (DevColourStep == 0 && DevOwner && (Screen == EChaosImpactScreen::MultiReady || Screen == EChaosImpactScreen::Pause))
			{
				DevColourStep = 1;
				DevOwner->OpenColourEdit(Screen);
			}
			else if (DevColourStep == 1 && Screen == EChaosImpactScreen::ColourEdit)
			{
				DevColourStep = 2;
				const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
				HandleAnyUserKeyDown(Escape);
				UE_LOG(LogChaosImpact, Log, TEXT("Development: Escape pressed in the colour edit"));
			}
			else if (DevColourStep == 2)
			{
				DevColourStep = 3;
				UE_LOG(LogChaosImpact, Log, TEXT("Development: after the colour edit, the screen is %d"), static_cast<int32>(Screen));
			}
		}
	}
	// Development: -CIDevPauseConfirm=<choice> asks the pause menu's question for that choice (a screenshot of it).
	{
		static bool bDevConfirmDone = false;
		FString DevConfirm;
		if (!bDevConfirmDone && Screen == EChaosImpactScreen::Pause && AnimationSeconds > 1.0f
			&& FParse::Value(FCommandLine::Get(), TEXT("CIDevPauseConfirm="), DevConfirm))
		{
			bDevConfirmDone = true;
			PauseConfirm = DevConfirm;
			PauseConfirmAt = Now;
			BuildEntries();
			SelectedIndex = 0;
		}
	}
#endif
	// A 1v1 found settles while the training under its card is paused (the controller's own tick stopped): the card
	// goes from here when the other side said no, the time ran out, or the match is made.
	if (Screen == EChaosImpactScreen::DuelFound)
	{
		UpdateDuelPreviews(InDeltaTime);
		if (AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			Owner->UpdateDuelOfferScreen();
		}
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect)
	{
		CharacterSelect->Tick(InDeltaTime);
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit)
	{
		ColourEdit->Tick(InDeltaTime);
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker)
	{
		MyCharaMaker->Tick(InDeltaTime);
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery)
	{
		Gallery->Tick(InDeltaTime);
		if (Gallery->ConsumeLeave())
		{
			if (AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
			{
				Owner->ShowMenuScreen(EChaosImpactScreen::MultiReady);
			}
		}
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard)
	{
		CollectionBoard->Tick(InDeltaTime);
		if (CollectionBoard->ConsumeLeave())
		{
			if (AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
			{
				Owner->ShowMenuScreen(CollectionReturnScreen);
			}
		}
	}
	if (IsBoardScreen() && RecordBoards)
	{
		RecordBoards->Tick(InDeltaTime);
		if (RecordBoards->ConsumeLeave())
		{
			if (AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
			{
				// The history goes back to the 戦績 it was opened from; the ranking to the online menu.
				if (Screen == EChaosImpactScreen::OnlineHistory)
				{
					Owner->OpenOnlineRecord();
				}
				else
				{
					Owner->ShowMenuScreen(EChaosImpactScreen::MultiReady);
				}
			}
		}
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry)
	{
		TourneyEntry->Tick(InDeltaTime);
	}
	if (Screen == EChaosImpactScreen::TourneySeat)
	{
		UpdateSeatPreviews(InDeltaTime);
		if (AChaosImpactPlayerController* Seats = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
#if !UE_BUILD_SHIPPING
			// Development (-CIDevAutoSeat): the places are taken by themselves (the keyboard, then made-up pads) a moment in.
			if (FParse::Param(FCommandLine::Get(), TEXT("CIDevAutoSeat")) && AnimationSeconds > 2.5f && Seats->GetTourneySeatsFullAt() <= 0.0)
			{
				int32 FakePad = 9001;
				for (const AChaosImpactPlayerController::FTourneySeat& Seat : Seats->GetTourneySeats())
				{
					FakePad += Seat.Device != -2 ? 1 : 0;
				}
				for (const AChaosImpactPlayerController::FTourneySeat& Seat : Seats->GetTourneySeats())
				{
					if (!Seat.bCPU && Seat.Device == -2)
					{
						const bool bKeyboardFree = !Seats->GetTourneySeats().ContainsByPredicate([](const AChaosImpactPlayerController::FTourneySeat& Each) { return Each.Device == -1; });
						Seats->PressTourneySeat(bKeyboardFree, FakePad++);
						break;
					}
				}
			}
#endif
			Seats->UpdateTourneySeats();
		}
	}
	if (Screen == EChaosImpactScreen::Settings && SettingsScreen)
	{
		SettingsScreen->Tick(InDeltaTime);
	}

	// The select screen covers the whole screen: the level behind it is not drawn at all (its pictures are filmed
	// on their own). Every other screen keeps the level as it was.
	if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		// (Not once the VS card is up: its pictures are filmed with the level's drawing.)
		const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
#if PLATFORM_ANDROID || PLATFORM_IOS
		// スマホ版: every menu that covers the screen (not the ones over the match: pause, training's, the results).
		const bool bPhoneMenu = Screen != EChaosImpactScreen::Playing && Screen != EChaosImpactScreen::Pause
			&& Screen != EChaosImpactScreen::TrainingSettings && Screen != EChaosImpactScreen::TrainingOverlay
			&& Screen != EChaosImpactScreen::MatchEnd && Screen != EChaosImpactScreen::TeamSelect && Screen != EChaosImpactScreen::DuelFound;
#else
		const bool bPhoneMenu = false;
#endif
		const bool bHideLevel = (bPhoneMenu || (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect && CharacterSelect->IsOpen())
			|| (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen())
			|| (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen())
			|| (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen())
			|| (IsBoardScreen() && RecordBoards && RecordBoards->IsOpen())
			|| (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry && TourneyEntry->IsOpen()))
			&& Owner && !Owner->IsTravelPending();
		if (Viewport->bDisableWorldRendering != bHideLevel && (bHideLevel || bLevelHiddenByMenu))
		{
			Viewport->bDisableWorldRendering = bHideLevel;
			bLevelHiddenByMenu = bHideLevel;
		}
	}

	SelectBlend.SetNumZeroed(Entries.Num());
	for (int32 Index = 0; Index < SelectBlend.Num(); ++Index)
	{
		SelectBlend[Index] = FMath::FInterpTo(SelectBlend[Index],
			Index == SelectedIndex ? 1.0f : 0.0f, InDeltaTime, 16.0f);
	}

	if (NameInput && (Screen == EChaosImpactScreen::OnlineName || Screen == EChaosImpactScreen::OnlineRoomName))
	{
		const float Scale = DesignScale(MyGeometry);
		const FVector2D Offset = (MyGeometry.GetLocalSize() - GMenuCanvas * Scale) * 0.5f;
		if (UCanvasPanelSlot* InputSlot = Cast<UCanvasPanelSlot>(NameInput->Slot))
		{
			InputSlot->SetPosition(Offset + FVector2D(440.0f, 372.0f) * Scale);
			InputSlot->SetSize(FVector2D(720.0f, 96.0f) * Scale);
		}
		if (!FMath::IsNearlyEqual(NameInputFontScale, Scale, 0.01f))
		{
			NameInputFontScale = Scale;
			NameInput->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Black"), FMath::Max(12.0f, 52.0f * Scale)));
		}
		if (bNameFocusPending)
		{
			bNameFocusPending = false;
			NameInput->SetUserFocus(GetOwningPlayer());
		}
	}
	if (Screen == EChaosImpactScreen::DuelFound || Screen == EChaosImpactScreen::MatchEnd || Screen == EChaosImpactScreen::LineCheck)
	{
		// The other player's answers change the choices (対戦する / 相手を待っています, the rematch).
		const FString Key = GetLiveEntriesKey();
		if (Key != LastLiveEntriesKey)
		{
			const bool bFirst = LastLiveEntriesKey.IsEmpty();
			LastLiveEntriesKey = Key;
			if (!bFirst)
			{
				const int32 PreviousSelection = SelectedIndex;
				RefreshEntries();
				SelectedIndex = FMath::Clamp(PreviousSelection, 0, FMath::Max(0, Entries.Num() - 1));
			}
		}
	}
#if !UE_BUILD_SHIPPING
	// Development (-CIAutoTourneyJoin): enters the first public tournament listed.
	if (Screen == EChaosImpactScreen::TourneyList && !TourneyRowListing.IsEmpty() && FParse::Param(FCommandLine::Get(), TEXT("CIAutoTourneyJoin")))
	{
		if (AChaosImpactPlayerController* AutoController = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			UE_LOG(LogTemp, Log, TEXT("Public tournament list: %d, entering the first"), TourneyRowListing.Num());
			const int32 First = TourneyRowListing[0];
			TourneyRowListing.Reset();
			AutoController->JoinRoomListing(First);
		}
	}
#endif
	if (Screen == EChaosImpactScreen::RoomList || Screen == EChaosImpactScreen::TourneyList)
	{
		if (const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
			Sessions && Sessions->GetRoomListingsVersion() != LastRoomListingsVersion)
		{
			// The list refreshes every couple of seconds; keep the selection where it was.
			LastRoomListingsVersion = Sessions->GetRoomListingsVersion();
			const int32 PreviousSelection = SelectedIndex;
			RefreshEntries();
			SelectedIndex = FMath::Clamp(PreviousSelection, 0, FMath::Max(0, Entries.Num() - 1));
		}
	}
	if (Screen == EChaosImpactScreen::OnlineStatus)
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		const FString CreateError = Sessions ? Sessions->GetCreateError() : FString();
		if (CreateError != LastCreateError)
		{
			LastCreateError = CreateError;
			RefreshEntries();
		}
	}
	if (Screen == EChaosImpactScreen::OnlineConnecting)
	{
		const auto* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const FString Error = Controller ? Controller->GetOnlineConnectionError() : FString();
		if (Error != LastCreateError)
		{
			LastCreateError = Error; RefreshEntries();
			SelectedIndex = FMath::Clamp(SelectedIndex, 0, FMath::Max(0, Entries.Num() - 1));
		}
	}

	if (Screen == EChaosImpactScreen::ControllerAssignment)
	{
		if (const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			for (int32 PlayerIndex = 0; PlayerIndex < 4; ++PlayerIndex)
			{
				const bool bJoined = Controller->IsInputAssignedToPlayer(PlayerIndex);
				if (bJoined && !bSlotJoined[PlayerIndex])
				{
					SlotJoinedAt[PlayerIndex] = Now;
				}
				bSlotJoined[PlayerIndex] = bJoined;
			}
		}
	}
}

int32 UChaosImpactMenuWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, const int32 LayerId,
	const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	CSV_SCOPED_TIMING_STAT_EXCLUSIVE(CIMenuPaint);
	const int32 BaseLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect,
		OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (IsTouchLayoutEditorOpen())
	{
		// ボタン・画面の配置: the whole screen, in its own units (as play is laid out), over everything.
		return TouchLayoutEditor->Paint(AllottedGeometry, OutDrawElements, BaseLayer + 1);
	}
	if (Screen == EChaosImpactScreen::Playing)
	{
		return BaseLayer;
	}
	const float Scale = DesignScale(AllottedGeometry);
	const FVector2D Offset = (AllottedGeometry.GetLocalSize() - GMenuCanvas * Scale) * 0.5f;
	const FGeometry DesignGeometry = AllottedGeometry.MakeChild(
		FVector2f(GMenuCanvas), FSlateLayoutTransform(Scale, FVector2f(Offset)));
	const float T = AnimationSeconds;
	const double Now = FPlatformTime::Seconds();
	if (HasTouchBackButton())
	{
		// スマホ版: the back button, over everything on the screen.
		namespace CP = ChaosImpactPaint;
		const CP::FPainter Back{DesignGeometry, OutDrawElements, BaseLayer + 400};
		const FBox2D& R = TouchBackRect;
		CP::HudShard(Back, {FVector2D(R.Min.X + 10.0, R.Min.Y), FVector2D(R.Max.X, R.Min.Y), FVector2D(R.Max.X - 10.0, R.Max.Y),
			FVector2D(R.Min.X, R.Max.Y)}, CP::NightFill, 2.5f, FVector2D(3.0, 4.0));
		const FString Word = TEXT("◀ もどる");
		CP::HudAbove(Back, 3).Text(Word, static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 12.0f,
			CP::HudFit(Word, 22.0f, static_cast<float>(R.GetSize().X) - 24.0f), CP::Paper, CP::ETextAlign::Center, TEXT("Black"));
	}
	const bool bFrontEnd = Screen != EChaosImpactScreen::TrainingOverlay
		&& Screen != EChaosImpactScreen::Pause && Screen != EChaosImpactScreen::TrainingSettings
		&& Screen != EChaosImpactScreen::MatchEnd;

	const FMenuPainter Full{AllottedGeometry, OutDrawElements, BaseLayer + 1};
	FMenuPainter P{DesignGeometry, OutDrawElements, BaseLayer + 2};

	if (Screen == EChaosImpactScreen::TrainingOverlay)
	{
		// Keep the live arena readable and place the opaque UI to the side of P1.
		Full.Box(0, 0, AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y,
			FLinearColor(0.0f, 0.0f, 0.0f, 0.14f));
		const FGeometry Panel = MakeSkewed(DesignGeometry, 32, 30, 640, 760, -0.04f);
		const FMenuPainter Side{Panel, OutDrawElements, BaseLayer + 2};
		Side.Box(0, 0, 640, 760, FLinearColor(0.008f, 0.014f, 0.027f, 0.93f));
		Side.Box(0, 0, 10, 760, Ice);
		Side.Box(630, 0, 10, 760, Fire);
		P.Text(bTrainingBallPickerOpen ? TEXT("ボールを選ぶ") : bTrainingTeamsOpen ? TEXT("チーム設定") : TEXT("TRAINING"), 66, 60, 44, Paper);
		P.Box(68, 122, 150, 8, Fire);
		P.Box(226, 122, 48, 8, Ice);
	}
	else if (Screen == EChaosImpactScreen::Pause)
	{
		const FVector2D ViewSize = AllottedGeometry.GetLocalSize();
		const float BackIn = EaseOut(T / 0.25f);
		Full.Box(0.0f, 0.0f, ViewSize.X, ViewSize.Y, FLinearColor(0.0f, 0.004f, 0.018f, 0.5f * BackIn));
		const ChaosImpactPaint::FPainter Back{DesignGeometry, OutDrawElements, BaseLayer + 1, BackIn};
		const float Slide = (1.0f - BackIn) * -160.0f;
		// (Upright: the panel nearly the whole screen, its slanted edge at the right; its height the canvas's.)
		const bool bUprightPause = IsPortraitCanvas();
		const float PanelTop = bUprightPause ? 850.0f : 800.0f;
		const float PanelFoot = bUprightPause ? 780.0f : 640.0f;
		const float PanelH = static_cast<float>(GMenuCanvas.Y);
		ChaosImpactPaint::HudPoly(Back, {FVector2D(-900.0f, 0.0), FVector2D(PanelTop + Slide, 0.0), FVector2D(PanelFoot + Slide, PanelH),
			FVector2D(-900.0f, PanelH)}, ChaosImpactPaint::MakeFill(FLinearColor(0.03f, 0.05f, 0.1f, 0.93f), FLinearColor(0.004f, 0.006f, 0.016f, 0.96f)));
		const ChaosImpactPaint::FPainter Edge = ChaosImpactPaint::HudAbove(Back, 1);
		ChaosImpactPaint::HudPoly(Edge, {FVector2D(PanelTop + Slide, 0.0), FVector2D(PanelTop + 12.0f + Slide, 0.0), FVector2D(PanelFoot + 12.0f + Slide, PanelH),
			FVector2D(PanelFoot + Slide, PanelH)}, ChaosImpactPaint::MakeFill(FMath::Lerp(Ice, Paper, 0.3f), Ice));
		ChaosImpactPaint::HudPoly(Edge, {FVector2D(PanelTop + 30.0f + Slide, 0.0), FVector2D(PanelTop + 36.0f + Slide, 0.0), FVector2D(PanelFoot + 36.0f + Slide, PanelH),
			FVector2D(PanelFoot + 30.0f + Slide, PanelH)}, ChaosImpactPaint::MakeFill(Fire, FLinearColor(0.5f, 0.02f, 0.06f, 1.0f)));
		// Faint speed streaks across the panel.
		for (int32 Streak = 0; Streak < 6; ++Streak)
		{
			const float Y = 120.0f + Streak * 131.0f;
			Edge.Box(-900.0f, Y, 1400.0f - Streak * 60.0f, 1.0f, WithAlpha(Paper, 0.035f));
		}
	}
	else if (Screen == EChaosImpactScreen::MatchEnd)
	{
		// On the podium nothing is added: any button goes on.
		if (!Entries.IsEmpty())
		{
			// The results stay visible above; only a band for the choices is added.
			const FMenuPainter Band{DesignGeometry, OutDrawElements, BaseLayer + 1, EaseOut(T / 0.3f)};
			Band.Box(-800.0f, 752.0f, 3200.0f, 118.0f, WithAlpha(Ink, 0.86f));
			Band.Box(-800.0f, 752.0f, 3200.0f, 4.0f, Gold);
		}
	}
	else
	{
		Full.Box(0, 0, AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y, Ink);
		const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const AChaosImpactTitleDemo* Demo = Screen == EChaosImpactScreen::Title && Owner ? Owner->GetTitleDemo() : nullptr;
		const float DemoAlpha = Demo && Demo->GetPicture() ? Demo->GetFadeIn() : 0.0f;
		if (DemoAlpha > 0.0f && DemoBrush.GetResourceObject() != Demo->GetPicture())
		{
			DemoBrush.SetResourceObject(Demo->GetPicture());
			DemoBrush.ImageSize = FVector2D(AChaosImpactTitleDemo::PictureWidth, AChaosImpactTitleDemo::PictureHeight);
			DemoBrush.DrawAs = ESlateBrushDrawType::Image;
		}
		PaintBackdrop(DesignGeometry, OutDrawElements, BaseLayer + 1, T, DemoAlpha > 0.0f ? &DemoBrush : nullptr, DemoAlpha,
			Screen == EChaosImpactScreen::Title ? ChaosImpactTitleIntro::GetOpen(T) : 1.0f);
	}

	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect)
	{
		const int32 SelectLayer = CharacterSelect->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, SelectLayer + 1, T);
		return SelectLayer + 2;
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit)
	{
		const int32 EditLayer = ColourEdit->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, EditLayer + 1, T);
		return EditLayer + 2;
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker)
	{
		const int32 MakerLayer = MyCharaMaker->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, MakerLayer + 1, T);
		return MakerLayer + 2;
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery)
	{
		const int32 GalleryLayer = Gallery->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, GalleryLayer + 1, T);
		return GalleryLayer + 2;
	}
	if (IsBoardScreen() && RecordBoards)
	{
		const int32 BoardLayer = RecordBoards->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, BoardLayer + 1, T);
		return BoardLayer + 2;
	}
	if (Screen == EChaosImpactScreen::MemberCards)
	{
		return PaintMemberCards(DesignGeometry, OutDrawElements, BaseLayer + 2, T);
	}
	if (Screen == EChaosImpactScreen::MovieRoom)
	{
		return PaintMovieRoom(DesignGeometry, OutDrawElements, BaseLayer + 2, T);
	}
	if (Screen == EChaosImpactScreen::ReplayList)
	{
		return PaintReplayList(DesignGeometry, OutDrawElements, BaseLayer + 2, T);
	}
	if (Screen == EChaosImpactScreen::StageSelect)
	{
		return PaintStageSelect(DesignGeometry, OutDrawElements, BaseLayer + 2, T);
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, CollectionBoard->GetPageTitle(), T);
		// (Upright: the board's 1600 x 900 page across the narrow screen, in its middle.)
		const int32 BoardLayer = CollectionBoard->Paint(IsPortraitCanvas() ? DesignGeometry.MakeChild(FVector2f(1600.0f, 900.0f),
			FSlateLayoutTransform(CollectionUprightScale, FVector2f(0.0f, CollectionUprightTop))) : DesignGeometry, OutDrawElements, BaseLayer + 4);
		PaintEnterWipe(DesignGeometry, OutDrawElements, BoardLayer + 1, T);
		return BoardLayer + 2;
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu)
	{
		const int32 ListLayer = DojoMenu->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, ListLayer + 1, T);
		return ListLayer + 2;
	}
	const bool bPhoneLocal = Screen == EChaosImpactScreen::TrainingSetup && Entries.Num() == 3 && Entries[0].Detail == TEXT("play");
	const bool bKindTiles = Screen == EChaosImpactScreen::ModeSelect || Screen == EChaosImpactScreen::PracticeSelect || Screen == EChaosImpactScreen::MyRoom;
	if (bKindTiles || (Screen == EChaosImpactScreen::VSSelect && Entries.Num() >= 4) || bPhoneLocal)
	{
		// The online menu's tiles: the chosen one drawn last (its glow over its neighbours), the bar along the bottom.
		const bool bMode = Screen == EChaosImpactScreen::ModeSelect;
		ChaosImpactModeMenu::SetPhone(IsPhoneLayout());
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, bMode ? TEXT("MODE SELECT") : Screen == EChaosImpactScreen::PracticeSelect ? TEXT("PRACTICE")
			: Screen == EChaosImpactScreen::MyRoom ? TEXT("MY ROOM") : bPhoneLocal ? TEXT("VS LOCAL") : TEXT("VS MODE"), T);
		static const TCHAR* VersusKinds[] = {TEXT("local"), TEXT("online"), TEXT("vsback"), TEXT("tourney"), TEXT("replay")};
		static const TCHAR* LocalKinds[] = {TEXT("cpuvs"), TEXT("watch"), TEXT("localback")};
		const auto TileOf = [&](const int32 Index, const FSlateRect& At)
		{
			ChaosImpactModeMenu::FTile Tile;
			Tile.Rect = At;
			Tile.Name = Entries[Index].Title;
			Tile.Kind = bKindTiles ? (Entries[Index].Detail == TEXT("quit") && IsQuitArmed() ? FString(TEXT("quitarmed")) : Entries[Index].Detail)
				: bPhoneLocal ? FString(LocalKinds[Index]) : FString(VersusKinds[Index]);
			Tile.Big = Entries[Index].Number;
			Tile.Accent = Entries[Index].Accent;
			Tile.bDisabled = Entries[Index].bDisabled;
			return Tile;
		};
		int32 TileLayer = BaseLayer + 4;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 Index = 0; Index < Entries.Num(); ++Index)
			{
				if ((Index == SelectedIndex) != (Pass == 1))
				{
					continue;
				}
				const float Blend = SelectBlend.IsValidIndex(Index) ? SelectBlend[Index] : (Index == SelectedIndex ? 1.0f : 0.0f);
				const float EntryIn = EaseOut((T - 0.1f - 0.05f * Index) / 0.35f);
				const FSlateRect At = Entries[Index].Rect.OffsetBy(FVector2D(0.0f, (1.0f - EntryIn) * 60.0f));
				ChaosImpactModeMenu::PaintTile(DesignGeometry, OutDrawElements, TileLayer, TileOf(Index, At), Blend, PressedIndex == Index, EntryIn, T);
				TileLayer += 10;
			}
		}
		// (2026-12-01, the user: the tiles' words showed through スマホをつなぐ's panel. A tile draws its words and its NEW
		// up to 91 layers over its own; what comes after the tiles (the bar, the panel, the invitation) starts above them all.)
		TileLayer += 100;
		if (Entries.IsValidIndex(SelectedIndex))
		{
			// The keys of what this player is using now.
			const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(GetOwningPlayer());
			const float BarIn = EaseOut((T - 0.35f) / 0.35f);
			const bool bTouchKeys = IsPhoneLayout() && !ChaosImpactHints::IsPad(Device);
			ChaosImpactModeMenu::PaintInfoBar(DesignGeometry, OutDrawElements, TileLayer, TileOf(SelectedIndex, Entries[SelectedIndex].Rect),
				IsPortraitCanvas() ? FSlateRect(60.0f + (1.0f - BarIn) * 60.0f, 1290.0f, 840.0f, 1400.0f)
					: FSlateRect((bMode ? (Entries.Num() > 6 ? 1075.0f : 600.0f) : 430.0f) + (1.0f - BarIn) * 80.0f, 718.0f, 1490.0f, 790.0f),
				bTouchKeys ? FString() : ChaosImpactHints::Confirm(Device), bTouchKeys ? FString() : ChaosImpactHints::Back(Device), BarIn, T);
		}
		if (bDojoInvite)
		{
			PaintDojoInvite(DesignGeometry, OutDrawElements, TileLayer + 4, static_cast<float>(FPlatformTime::Seconds() - DojoInviteAt));
			TileLayer += 160;
		}
		if (bMode && bPhonePanel)
		{
			PaintPhonePanel(DesignGeometry, OutDrawElements, TileLayer + 4);
			TileLayer += 80;
		}
		PaintEnterWipe(DesignGeometry, OutDrawElements, TileLayer + 10, T);
		return TileLayer + 12;
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry)
	{
		const int32 EntryLayer = TourneyEntry->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, EntryLayer + 1, T);
		return EntryLayer + 2;
	}
	if (Screen == EChaosImpactScreen::TourneySeat)
	{
		PaintTourneySeat(DesignGeometry, OutDrawElements, BaseLayer + 3, T);
		return BaseLayer + 20;
	}
	if (Screen == EChaosImpactScreen::Settings && SettingsScreen)
	{
		const int32 SettingsLayer = SettingsScreen->Paint(DesignGeometry, OutDrawElements, BaseLayer + 2);
		PaintEnterWipe(DesignGeometry, OutDrawElements, SettingsLayer + 1, T);
		return SettingsLayer + 2;
	}

	if (Screen == EChaosImpactScreen::Title)
	{
		// (2026-11-26) The arrival: the dark parting (the backdrop's slabs running in, bits off their edges), a ball flying in
		// onto the logo's own ball, the logo landing; then the logo living while it waits. ChaosImpactTitleIntro.
		const bool bUprightTitle = IsPortraitCanvas();
		if (!bUprightTitle)
		{
			ChaosImpactTitleIntro::PaintOpening(DesignGeometry, OutDrawElements, BaseLayer + 2, T);
		}
		if (LogoTexture)
		{
			ChaosImpactTitleIntro::FLook Look;
			Look.Logo = &LogoBrush;
			Look.White = LogoWhiteTexture ? &LogoWhiteBrush : nullptr;
			Look.Glow = LogoGlowTexture ? &LogoGlowBrush : nullptr;
			Look.LogoAt = bUprightTitle ? FVector2D(450.0, 620.0) : FVector2D(800.0, 408.0);
			Look.Width = bUprightTitle ? 800.0f : 1080.0f;
			Look.bUpright = bUprightTitle;
			Look.bTouch = IsPhoneLayout();
			ChaosImpactTitleIntro::Paint(DesignGeometry, OutDrawElements, BaseLayer + 4, T, Look);
		}
		else
		{
			P.Text(TEXT("カオスインパクト"), 800.0f, 330.0f, 96, Paper, ETextAlign::Center);
		}
	}
	else if (Screen == EChaosImpactScreen::ModeSelect)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("MODE SELECT"), T);
	}
	else if (Screen == EChaosImpactScreen::TrainingSetup && !(Entries.Num() == 3 && Entries[0].Detail == TEXT("play")))
	{
		const AChaosImpactPlayerController* SetupController = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const bool bVersus = SetupController && SetupController->GetPlayFlow() == EChaosImpactPlayFlow::VersusLocal;
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, bVersus ? TEXT("VS LOCAL") : TEXT("TRAINING"), T);
	}
	else if (Screen == EChaosImpactScreen::ControllerAssignment)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("PLAYER ENTRY"), T);
		if (const AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			const int32 Players = Controller->GetRequestedLocalPlayerCount();
			const int32 ReadyPlayers = Controller->GetAssignedPlayerCount();
			for (int32 PlayerIndex = 0; PlayerIndex < 4; ++PlayerIndex)
			{
				const float SlotIn = EaseOut((T - 0.1f - 0.06f * PlayerIndex) / 0.35f);
				FSlateRect Rect = JoinSlotRect(PlayerIndex);
				Rect = Rect.OffsetBy(FVector2D((1.0f - SlotIn) * 140.0f, 0.0f));
				const bool bRequired = PlayerIndex < Players;
				const float JoinAge = static_cast<float>(Now - SlotJoinedAt[PlayerIndex]);
				const bool bJoined = bRequired && Controller->IsInputAssignedToPlayer(PlayerIndex) && JoinAge >= 0.0f;
				const bool bNext = bRequired && !Controller->IsInputAssignedToPlayer(PlayerIndex)
					&& PlayerIndex == ReadyPlayers;
				bool bPhoneSlot = false;
				if (const UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(this))
				{
					for (int32 Phone = 0; Phone < UChaosImpactPhonePadSubsystem::MaxPhones; ++Phone)
					{
						bPhoneSlot |= Pads->GetPhone(Phone).bInUse && Pads->GetPhone(Phone).PlayerIndex == PlayerIndex;
					}
				}
				PaintJoinSlot(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, PlayerIndex, bRequired,
					bNext, bJoined, Controller->IsKeyboardMouseAssignedToPlayer(PlayerIndex), JoinAge, T, SlotIn, bPhoneSlot);
				if (bJoined)
				{
					PaintJoinBurst(DesignGeometry, OutDrawElements, BaseLayer + 5, Rect, PlayerIndex, JoinAge);
				}
			}
		}
	}
	else if (Screen == EChaosImpactScreen::SoloReady)
	{
		const float E = EaseOut(T / 0.45f);
		const FGeometry Title = MakeSkewed(DesignGeometry, 0, 240, 1600, 320, -0.2f, FMath::Lerp(1.25f, 1.0f, E));
		const FMenuPainter Big{Title, OutDrawElements, BaseLayer + 3, E};
		Big.Text(TEXT("ADVENTURE"), 800, 0, 150, Paper, ETextAlign::Center, TEXT("Black"), 5.0f, Ice);
		Big.Text(TEXT("COMING SOON"), 800, 226, 38, Ice, ETextAlign::Center, TEXT("BlackItalic"));
	}
	else if (Screen == EChaosImpactScreen::SoloStageSelect)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("SOLO STAGE SELECT"), T);
	}
	else if (Screen == EChaosImpactScreen::MultiReady)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("ONLINE"), T);
		PaintOnlinePlayerCard(DesignGeometry, OutDrawElements, BaseLayer + 3, T);
	}
	else if (Screen == EChaosImpactScreen::LineCheck)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("回線チェック"), T);
		PaintLineCheck(DesignGeometry, OutDrawElements, BaseLayer + 3, T);
	}
	else if (Screen == EChaosImpactScreen::OnlinePrivate)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("合言葉マッチ"), T);
	}
	else if (Screen == EChaosImpactScreen::TourneyList)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("トーナメント"), T);
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		if (!Sessions || Sessions->GetRoomListings().IsEmpty())
		{
			const FMenuPainter Note{DesignGeometry, OutDrawElements, BaseLayer + 3, EaseOut((T - 0.2f) / 0.3f)};
			const float MidX = IsPortraitCanvas() ? 450.0f : 800.0f;
			const float Room = IsPortraitCanvas() ? 820.0f : 1300.0f;
			Note.Text(TEXT("いま募集中の大会はありません"), MidX, IsPortraitCanvas() ? 560.0f : 330.0f, ChaosImpactPaint::HudFit(TEXT("いま募集中の大会はありません"), 34.0f, Room),
				Paper, ETextAlign::Center, TEXT("Black"));
			const FString How = IsPortraitCanvas() ? TEXT("右下の「大会を作る」から募集できます") : TEXT("右下の「大会を作る」から、開催時間とルールを決めて募集できます");
			Note.Text(How, MidX, IsPortraitCanvas() ? 624.0f : 386.0f, ChaosImpactPaint::HudFit(How, IsPhoneLayout() ? 24.0f : 20.0f, Room, TEXT("Bold")), Muted,
				ETextAlign::Center, TEXT("Bold"));
		}
	}
	// 人数選択: the スマホをつなぐ panel over it all.
	if (Screen == EChaosImpactScreen::ControllerAssignment && bPhonePanel)
	{
		PaintPhonePanel(DesignGeometry, OutDrawElements, BaseLayer + 60);
	}
	if (Screen == EChaosImpactScreen::TourneyList)
	{
		// Each tournament's row: when it starts and how it runs under its name, its places on the right.
		const FMenuPainter Rows{DesignGeometry, OutDrawElements, BaseLayer + 40, EaseOut((T - 0.15f) / 0.3f)};
		for (int32 Row = 0; Row < TourneyRowListing.Num() && Entries.IsValidIndex(Row); ++Row)
		{
			const FMenuEntry& Entry = Entries[Row];
			const float Middle = static_cast<float>(Entry.Rect.Top + Entry.Rect.Bottom) * 0.5f;
			if (IsPortraitCanvas())
			{
				// Upright: how it runs under its name (the bar has the name up top), its places at the right.
				Rows.Text(Entry.Detail, static_cast<float>(Entry.Rect.Left) + 40.0f, static_cast<float>(Entry.Rect.Bottom) - 40.0f,
					ChaosImpactPaint::HudFit(Entry.Detail, 21.0f, static_cast<float>(Entry.Rect.GetSize().X) - 180.0f, TEXT("Bold")),
					WithAlpha(Paper, Entry.bDisabled ? 0.45f : 0.9f), ETextAlign::Left, TEXT("Bold"));
				Rows.Text(Entry.Number, static_cast<float>(Entry.Rect.Right) - 40.0f, static_cast<float>(Entry.Rect.Bottom) - 46.0f, 30.0f,
					Entry.bDisabled ? Muted : Paper, ETextAlign::Right, TEXT("BlackItalic"));
				continue;
			}
			Rows.Text(Entry.Detail, static_cast<float>(Entry.Rect.Right) - 190.0f, Middle - 11.0f, 17.0f,
				WithAlpha(Paper, Entry.bDisabled ? 0.45f : 0.9f), ETextAlign::Right, TEXT("Bold"));
			Rows.Text(Entry.Number, static_cast<float>(Entry.Rect.Right) - 64.0f, Middle - 16.0f, 26.0f,
				Entry.bDisabled ? Muted : Paper, ETextAlign::Right, TEXT("BlackItalic"));
		}
	}
	if (Screen == EChaosImpactScreen::TourneyCreate)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("大会を作る"), T);
		const FMenuPainter Note{DesignGeometry, OutDrawElements, BaseLayer + 3, EaseOut((T - 0.2f) / 0.3f)};
		if (IsPortraitCanvas())
		{
			// Upright: under the rows, a line each, big enough to read.
			const TCHAR* const Lines[] = {TEXT("開始時刻に2人以上そろっていれば始まります"), TEXT("全試合1対1・2本先取"),
				TEXT("開始までは大会の部屋で練習しながら待てます"), TEXT("（作った人は部屋を開けておいてください）")};
			for (int32 Line = 0; Line < 4; ++Line)
			{
				Note.Text(Lines[Line], 450.0f, 960.0f + Line * 40.0f, ChaosImpactPaint::HudFit(Lines[Line], 24.0f, 800.0f, TEXT("Bold")), Muted, ETextAlign::Center, TEXT("Bold"));
			}
		}
		else
		{
			const float NoteSize = IsPhoneLayout() ? 22.0f : 19.0f;
			const FString First = TEXT("開始時刻に2人以上そろっていれば始まります　・　全試合1対1・2本先取");
			const FString Second = TEXT("開始までは大会の部屋で練習しながら待てます（作った人は部屋を開けておいてください）");
			Note.Text(First, 800.0f, 584.0f, ChaosImpactPaint::HudFit(First, NoteSize, 1300.0f, TEXT("Bold")), Muted, ETextAlign::Center, TEXT("Bold"));
			Note.Text(Second, 800.0f, 620.0f, ChaosImpactPaint::HudFit(Second, NoteSize, 1300.0f, TEXT("Bold")), Muted, ETextAlign::Center, TEXT("Bold"));
		}
	}
	else if (Screen == EChaosImpactScreen::OnlineRecord)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("戦績"), T);
		PaintOnlineRecord(DesignGeometry, OutDrawElements, BaseLayer + 3, T);
	}
	else if (Screen == EChaosImpactScreen::DuelFound)
	{
		PaintDuelFound(DesignGeometry, OutDrawElements, BaseLayer + 3, T);
	}
	else if (Screen == EChaosImpactScreen::VSSelect)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("VS MODE"), T);
	}
	else if (Screen == EChaosImpactScreen::OnlinePlayers)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("VS ONLINE"), T);
	}
	else if (Screen == EChaosImpactScreen::OnlineName || Screen == EChaosImpactScreen::OnlineRoomName)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2,
			Screen == EChaosImpactScreen::OnlineRoomName ? TEXT("部屋のなまえ") : TEXT("なまえ"), T);
		const float E = EaseOut((T - 0.1f) / 0.35f);
		// (Upright: the field in the middle of the narrow screen.)
		const FGeometry FieldSide = IsPortraitCanvas() ? MoveDesign(DesignGeometry, FVector2D(400.0, 340.0), FVector2D(50.0, 560.0), 1.0f) : DesignGeometry;
		const FGeometry Panel = MakeSkewed(FieldSide, 400.0f + (1.0f - E) * 120.0f, 340.0f, 800.0f, 160.0f, -0.18f);
		const FMenuPainter Field{Panel, OutDrawElements, BaseLayer + 2, E};
		Field.Box(12.0f, 14.0f, 800.0f, 160.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		Field.Box(0.0f, 0.0f, 800.0f, 160.0f, FLinearColor(0.02f, 0.027f, 0.047f, 0.97f));
		Field.Box(0.0f, 0.0f, 12.0f, 160.0f, Ice);
		Field.Box(40.0f, 136.0f, 720.0f, 6.0f, WithAlpha(Fire, 0.55f + 0.45f * FMath::Sin(T * 5.0f)));
		const FString Typed = NameInput ? NameInput->GetText().ToString() : FString();
		const FMenuPainter NameText{Panel, OutDrawElements, BaseLayer + 3, E};
		NameText.Text(Typed, 400.0f, 34.0f, 58.0f, Paper, ETextAlign::Center);
		if (NameInput && NameInput->HasKeyboardFocus() && FMath::Fmod(T, 1.0f) < 0.55f)
		{
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("Black"), 58.0f);
			const float Width = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Typed, Font).X;
			NameText.Box(400.0f + Width * 0.5f + 8.0f, 40.0f, 5.0f, 80.0f, Ice);
		}
		P.Text(FString::Printf(TEXT("%d/%d"), Typed.Len(), UChaosImpactSessionSubsystem::MaxNameLength),
			IsPortraitCanvas() ? 830.0f : 1180.0f, IsPortraitCanvas() ? 740.0f : 520.0f, 26.0f, Muted, ETextAlign::Right);
	}
	else if (Screen == EChaosImpactScreen::RoomList)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("部屋をさがす"), T);
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		const float ChipIn = EaseOut((T - 0.1f) / 0.3f);
		const FGeometry ChipSide = IsPortraitCanvas() ? MoveDesign(DesignGeometry, FVector2D(1070.0, 96.0), FVector2D(480.0, 236.0), 1.0f) : DesignGeometry;
		const FMenuPainter ChipPainter{MakeSkewed(ChipSide, 1070.0f + (1.0f - ChipIn) * 80.0f, 96.0f, 360.0f, 70.0f, -0.3f),
			OutDrawElements, BaseLayer + 2, ChipIn};
		ChipPainter.Box(0.0f, 0.0f, 360.0f, 70.0f, Fire);
		ChipPainter.Text(FString::Printf(TEXT("あいことば  %s"), Sessions ? *Sessions->GetPassword() : TEXT("")),
			180.0f, 14.0f, 30.0f, Paper, ETextAlign::Center);
		if (Sessions && Sessions->GetRoomListings().IsEmpty())
		{
			// Nothing yet: keep looking. A panel with the balls hopping, how long it has been, and a tip.
			const float In = EaseOut((T - 0.2f) / 0.3f);
			const FGeometry CardSide = IsPortraitCanvas() ? MoveDesign(DesignGeometry, FVector2D(380.0, 300.0), FVector2D(30.0, 440.0), 1.0f) : DesignGeometry;
			const FMenuPainter Card{MakeSkewed(CardSide, 380.0f, 300.0f + (1.0f - In) * 40.0f, 840.0f, 330.0f, -0.08f),
				OutDrawElements, BaseLayer + 3, In};
			Card.Box(12.0f, 14.0f, 840.0f, 330.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
			Card.Box(0.0f, 0.0f, 840.0f, 330.0f, FLinearColor(0.015f, 0.02f, 0.04f, 0.94f));
			Card.Box(0.0f, 0.0f, 840.0f, 6.0f, Fire);
			const bool bNone = Sessions->HasSearchedOnce();
			Card.Text(bNone ? TEXT("このあいことばの部屋はまだありません") : TEXT("部屋をさがしています"),
				420.0f, 30.0f, 38.0f, Paper, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
			Card.Text(bNone ? TEXT("だれかが部屋をつくると、ここに出ます") : TEXT("見つかると ここに出ます"), 420.0f, 86.0f, 22.0f, Muted,
				ETextAlign::Center);
			ChaosImpactPaint::HudWaitBalls(ChaosImpactPaint::FPainter{Card.Geometry, Card.Elements, Card.Layer + 1, Card.Alpha},
				FVector2D(420.0, 222.0), T, 36.0f);
			Card.Text(FString::Printf(TEXT("けいか %s"), *ChaosImpactPaint::HudElapsed(T)), 812.0f, 288.0f, 20.0f, Muted, ETextAlign::Right,
				TEXT("Bold"));
			Card.Text(FString::Printf(TEXT("ヒント：%s"), OnlineWaitTip(T)), 28.0f, 288.0f, 20.0f, WithAlpha(Paper, 0.8f), ETextAlign::Left);
		}
	}
	else if (Screen == EChaosImpactScreen::OnlinePassword)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("あいことば"), T);
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const bool bCreate = !Controller || Controller->IsPendingCreateRoom();
		const FLinearColor ModeColor = bCreate ? Ice : Fire;
		const float ChipIn = EaseOut((T - 0.1f) / 0.3f);
		const FGeometry ChipSide = IsPortraitCanvas() ? MoveDesign(DesignGeometry, FVector2D(1070.0, 96.0), FVector2D(480.0, 236.0), 1.0f) : DesignGeometry;
		const FGeometry Chip = MakeSkewed(ChipSide, 1070.0f + (1.0f - ChipIn) * 80.0f, 96.0f, 360.0f, 70.0f, -0.3f);
		const FMenuPainter ChipPainter{Chip, OutDrawElements, BaseLayer + 2, ChipIn};
		ChipPainter.Box(0.0f, 0.0f, 360.0f, 70.0f, ModeColor);
		ChipPainter.Text(bCreate ? TEXT("部屋をつくる") : TEXT("部屋をさがす"), 180.0f, 10.0f, 34.0f, Paper,
			ETextAlign::Center);

		for (int32 Digit = 0; Digit < 4; ++Digit)
		{
			const float CardIn = EaseOut((T - 0.12f - 0.05f * Digit) / 0.3f);
			const FSlateRect Rect = PasswordDigitRect(Digit).OffsetBy(FVector2D((1.0f - CardIn) * 100.0f, 0.0f));
			const float W = Rect.Right - Rect.Left;
			const float H = Rect.Bottom - Rect.Top;
			const bool bSelected = Digit == PasswordCursor;
			const FGeometry Card = MakeSkewed(DesignGeometry, Rect.Left, Rect.Top, W, H, -0.12f, bSelected ? 1.06f : 1.0f);
			const FMenuPainter C{Card, OutDrawElements, BaseLayer + 3, CardIn};
			FLinearColor Deep = ModeColor * 0.45f;
			Deep.A = 1.0f;
			C.Box(10.0f, 12.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
			C.Box(0.0f, 0.0f, W, H, bSelected ? Deep : FLinearColor(0.02f, 0.027f, 0.047f, 0.97f));
			C.Box(0.0f, H - 10.0f, W, 10.0f, bSelected ? ModeColor : FLinearColor(0.2f, 0.24f, 0.32f, 1.0f));
			C.Text(FString::FromInt(PasswordDigits[Digit]), W * 0.5f, 20.0f, 120.0f, Paper, ETextAlign::Center,
				TEXT("Black"), bSelected ? 4.0f : 0.0f, Ink);
			if (bSelected)
			{
				const float Pulse = 0.6f + 0.4f * FMath::Sin(T * 6.0f);
				C.Outline(-6.0f, -6.0f, W + 12.0f, H + 12.0f, WithAlpha(Paper, Pulse), 4.0f);
				const FVector2D Top(W * 0.5f, -30.0f);
				const FVector2D Bottom(W * 0.5f, H + 30.0f);
				C.Line(Top + FVector2D(-18.0f, 10.0f), Top, Paper, 5.0f);
				C.Line(Top, Top + FVector2D(18.0f, 10.0f), Paper, 5.0f);
				C.Line(Bottom + FVector2D(-18.0f, -10.0f), Bottom, Paper, 5.0f);
				C.Line(Bottom, Bottom + FVector2D(18.0f, -10.0f), Paper, 5.0f);
			}
		}
	}
	else if (Screen == EChaosImpactScreen::OnlineConnecting)
	{
		const auto* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const bool bWaiting = Controller && Controller->IsCheckingOnlineConnection();
		const float E = EaseOut(T / .25f);
		const FGeometry Band = MakeSkewed(DesignGeometry, -180.f, 300.f, 1960.f, 240.f, -.3f);
		const FMenuPainter Panel{Band, OutDrawElements, BaseLayer + 2, E};
		Panel.Box(0, 0, 1960, 240, FLinearColor(.015f, .018f, .035f, .96f));
		Panel.Box(0, 0, 1960, 7, bWaiting ? Ice : Fire);
		const FMenuPainter Label{DesignGeometry, OutDrawElements, BaseLayer + 3, E};
		// (Upright: the band and its words lower, in the middle of the narrow screen.)
		const float MidX = IsPortraitCanvas() ? 450.0f : 800.0f;
		const float Room = IsPortraitCanvas() ? 820.0f : 1400.0f;
		const FString Head = bWaiting ? TEXT("接続しています…") : TEXT("接続できませんでした");
		Label.Text(Head, MidX, 350, ChaosImpactPaint::HudFit(Head, 54.0f, Room), Paper, ETextAlign::Center, TEXT("Black"), 3, Ink);
		if (bWaiting)
		{
			ChaosImpactPaint::HudWaitBalls(ChaosImpactPaint::FPainter{Label.Geometry, Label.Elements, Label.Layer + 1, Label.Alpha},
				FVector2D(MidX, 515), T, 28);
		}
		else if (Controller)
		{
			const FString Error = Controller->GetOnlineConnectionError();
			Label.Text(Error, MidX, 458, ChaosImpactPaint::HudFit(Error, 26.0f, Room), Paper, ETextAlign::Center);
		}
	}
	else if (Screen == EChaosImpactScreen::OnlineStatus)
	{
		const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
		const FString Error = Sessions ? Sessions->GetCreateError() : FString();
		const float E = EaseOut(T / 0.35f);
		// (Upright: the band lower, in the middle of the narrow screen.)
		const float BandY = IsPortraitCanvas() ? 500.0f : 300.0f;
		const FGeometry Band = MakeSkewed(DesignGeometry, -200.0f - (1.0f - E) * 400.0f, BandY, 2000.0f, 240.0f, -0.3f);
		const FMenuPainter BandPainter{Band, OutDrawElements, BaseLayer + 2, E};
		BandPainter.Box(0.0f, 0.0f, 2000.0f, 240.0f, FLinearColor(0.015f, 0.018f, 0.035f, 0.92f));
		BandPainter.Box(0.0f, 0.0f, 2000.0f, 8.0f, Error.IsEmpty() ? Ice : Fire);
		BandPainter.Box(0.0f, 232.0f, 2000.0f, 8.0f, Error.IsEmpty() ? Fire : Fire);
		const FMenuPainter Label{DesignGeometry, OutDrawElements, BaseLayer + 3, E};
		const float MidX = IsPortraitCanvas() ? 450.0f : 800.0f;
		const float Room = IsPortraitCanvas() ? 820.0f : 1400.0f;
		const FString Head = Error.IsEmpty() ? FString(TEXT("部屋をつくっています")) : Error;
		const float Shift = BandY - 300.0f;
		Label.Text(Head, MidX, 326.0f + Shift, ChaosImpactPaint::HudFit(Head, 54.0f, Room), Error.IsEmpty() ? Paper : Fire, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
		Label.Text(FString::Printf(TEXT("あいことば  %s"), Sessions ? *Sessions->GetPassword() : TEXT("")),
			MidX, 410.0f + Shift, 30.0f, Muted, ETextAlign::Center);
		if (Error.IsEmpty())
		{
			const FString Tip = FString::Printf(TEXT("ヒント：%s"), OnlineWaitTip(T));
			Label.Text(Tip, MidX, 462.0f + Shift, ChaosImpactPaint::HudFit(Tip, IsPhoneLayout() ? 26.0f : 22.0f, Room), WithAlpha(Paper, 0.8f), ETextAlign::Center);
			// The balls hopping under the band (their hop clear of the words).
			ChaosImpactPaint::HudWaitBalls(ChaosImpactPaint::FPainter{Label.Geometry, Label.Elements, Label.Layer + 1, Label.Alpha},
				FVector2D(MidX, 660.0 + Shift), T, 30.0f);
		}
	}
	else if (Screen == EChaosImpactScreen::Pause)
	{
		const float PauseIn = EaseOut((T - 0.05f) / 0.3f);
		const ChaosImpactPaint::FPainter PauseTitle{DesignGeometry, OutDrawElements, BaseLayer + 3, PauseIn};
		// (Upright: PAUSE lower, under the phone's edge; no keys named by touch.)
		const bool bUprightPause = IsPortraitCanvas();
		const float TitleX = bUprightPause ? 70.0f : 150.0f;
		const float TitleY = bUprightPause ? 110.0f : 62.0f;
		ChaosImpactPaint::HudText3D(PauseTitle, TEXT("PAUSE"), TitleX - (1.0f - PauseIn) * 60.0f, TitleY, 94.0f, Paper, ChaosImpactPaint::ETextAlign::Left,
			TEXT("BlackItalic"), 5.0f);
		PauseTitle.Box(TitleX + 6.0f, TitleY + 144.0f, 130.0f, 7.0f, Ice);
		PauseTitle.Box(TitleX + 140.0f, TitleY + 144.0f, 64.0f, 7.0f, Fire);
		const FString Context = GetPauseContext();
		if (!Context.IsEmpty())
		{
			PauseTitle.Text(Context, TitleX + 6.0f, TitleY + 160.0f, ChaosImpactPaint::HudFit(Context, 22.0f, bUprightPause ? 720.0f : 560.0f), Gold,
				ChaosImpactPaint::ETextAlign::Left, TEXT("Black"));
		}
		if (!IsPhoneLayout())
		{
			PauseTitle.Text(ChaosImpactHints::Text(GetOwningPlayer(), TEXT("{Confirm}：決定　　{Back}：もどる")), 96.0f, 852.0f, 17.0f, WithAlpha(Paper, 0.55f),
				ChaosImpactPaint::ETextAlign::Left, TEXT("Bold"));
		}
		if (!PauseConfirm.IsEmpty())
		{
			// 本当に〜よろしいですか？ on a card of its own, the answers under it.
			FString Question;
			FString Note;
			GetPauseConfirmText(Question, Note);
			const float Age = static_cast<float>(FPlatformTime::Seconds() - PauseConfirmAt);
			const float CardIn = EaseOut(Age / 0.22f);
			Full.Box(0.0f, 0.0f, AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y, FLinearColor(0.0f, 0.0f, 0.02f, 0.6f * CardIn));
			// (Upright: in the middle of the screen; the answers moved with it, BuildEntries.)
			const FGeometry Card = MakeSkewed(IsPortraitCanvas() ? MoveDesign(DesignGeometry, FVector2D(430.0, 330.0), FVector2D(80.0, 660.0), 1.0f) : DesignGeometry,
				430.0f, 330.0f + (1.0f - CardIn) * 24.0f, 740.0f, 290.0f, -0.08f);
			const FMenuPainter C{Card, OutDrawElements, BaseLayer + 4, CardIn};
			const ChaosImpactPaint::FPainter CardBody{Card, OutDrawElements, BaseLayer + 4, CardIn};
			C.Box(14.0f, 16.0f, 740.0f, 290.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
			ChaosImpactPaint::HudPoly(CardBody, {FVector2D(0.0, 0.0), FVector2D(740.0, 0.0), FVector2D(740.0, 290.0), FVector2D(0.0, 290.0)},
				ChaosImpactPaint::MakeFill(FLinearColor(0.05f, 0.07f, 0.13f, 0.99f), FLinearColor(0.008f, 0.012f, 0.03f, 0.99f)));
			const FMenuPainter CardUp{Card, OutDrawElements, BaseLayer + 5, CardIn};
			ChaosImpactPaint::HudPoly(ChaosImpactPaint::FPainter{Card, OutDrawElements, BaseLayer + 5, CardIn},
				{FVector2D(0.0, 0.0), FVector2D(740.0, 0.0), FVector2D(740.0, 8.0), FVector2D(0.0, 8.0)},
				ChaosImpactPaint::MakeFill(FMath::Lerp(Fire, Paper, 0.3f), Fire));
			CardUp.Box(0.0f, 0.0f, 10.0f, 290.0f, Fire);
			CardUp.Outline(0.0f, 0.0f, 740.0f, 290.0f, WithAlpha(Paper, 0.16f), 2.0f);
			const FMenuPainter C2{Card, OutDrawElements, BaseLayer + 6, CardIn};
			C2.Text(TEXT("CONFIRM"), 40.0f, 24.0f, 18.0f, WithAlpha(Fire, 0.95f), ETextAlign::Left, TEXT("BlackItalic"));
			// (Sized to fit the card.)
			const float QuestionSize = FMath::Min(40.0f, 34.0f * 640.0f / FMath::Max(ChaosImpactPaint::HudMeasure(Question, 34.0f, TEXT("Black")), 1.0f));
			C2.Text(Question, 370.0f, 66.0f + (40.0f - QuestionSize) * 0.5f, QuestionSize, Paper, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
			if (!Note.IsEmpty())
			{
				C2.Text(Note, 370.0f, 130.0f, ChaosImpactPaint::HudFit(Note, 22.0f, 640.0f, TEXT("Bold")), WithAlpha(Paper, 0.72f), ETextAlign::Center, TEXT("Bold"));
			}
		}
	}
	else if (Screen == EChaosImpactScreen::MatchRules)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("RULE"), T);
		if (const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			namespace CP = ChaosImpactPaint;
			const FChaosImpactMatchRules& Rules = Controller->GetPendingMatchRules();
			const int32 Humans = ChaosImpactMatch::GetCompetingHumans(Rules, Controller->GetMatchHumanCount());
			const int32 CPUs = Rules.bTournament ? Rules.Tournament.CPUs.Num() : Rules.CPUCount;
			const int32 People = Rules.bTournament ? Controller->GetMatchHumanCount() : Humans;
			const int32 Total = People + CPUs;
			const FLinearColor ModeColor = Rules.IsParty() ? ChaosImpactParty::GetRuleColor(Rules) : Rules.bTournament || Rules.bCrashBall ? Violet
				: Rules.bDuel ? Ice : Rules.IsTeamBattle() ? Gold : Fire;
			// How the rows change, beside the title.
			const bool bUprightPage = IsPortraitCanvas();
			// (Upright: the rows end lower; the count and the card go under them, moved and sized as they are drawn.)
			const int32 RuleRows = Controller->CanChooseFusionRule() ? 6 : 4;
			const float RowsBottom = 236.0f + RuleRows * (RuleRows > 4 ? 88.0f : 94.0f);
			const FGeometry SumSide = bUprightPage ? MoveDesign(DesignGeometry, FVector2D(62.0, 578.0), FVector2D(40.0, RowsBottom + 18.0f), 0.96f) : DesignGeometry;
			const FGeometry RuleSide = bUprightPage ? MoveDesign(DesignGeometry, FVector2D(920.0, 196.0), FVector2D(450.0 - 570.0 * 0.82 * 0.5, RowsBottom + 160.0f),
				0.82f) : DesignGeometry;
			if (!bModePicker && !bBallSwitch)
			{
				const FString Hint = IsPhoneLayout() ? TEXT("◀ ▶ をタップで変更　・　ルール名をタップで一覧") : TEXT("◀ ▶ で変更　・　ルールは決定で一覧から選べます");
				P.Text(Hint, bUprightPage ? 836.0f : 880.0f, bUprightPage ? 196.0f : 156.0f, ChaosImpactPaint::HudFit(Hint, 18.0f, bUprightPage ? 700.0f : 500.0f, TEXT("Bold")),
					Muted, ETextAlign::Right, TEXT("Bold"));
			}

			// Under the rows: who plays, as a sum (not while the list of kinds is open over the page).
			if (!bModePicker && !bBallSwitch)
			{
				const float In = EaseOut((T - 0.25f) / 0.35f);
				constexpr float SW = 818.0f;
				constexpr float SH = 112.0f;
				const CP::FPainter S{MakeSkewed(SumSide, 62.0f - (1.0f - In) * 60.0f, 578.0f, SW, SH, -0.12f), OutDrawElements, BaseLayer + 3, In};
				S.Box(8.0f, 9.0f, SW, SH, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
				CP::HudPoly(S, {FVector2D(0.0, 0.0), FVector2D(SW, 0.0), FVector2D(SW, SH), FVector2D(0.0, SH)},
					CP::MakeFill(FLinearColor(0.04f, 0.055f, 0.1f, 0.94f), FLinearColor(0.008f, 0.012f, 0.026f, 0.96f)));
				const CP::FPainter ST = CP::HudAbove(S, 2);
				if (Rules.bSpectate && !Rules.bTournament)
				{
					ST.Text(TEXT("観戦"), 32.0f, 16.0f, 18.0f, Ice, CP::ETextAlign::Left, TEXT("Black"));
					const FString Watch = FString::Printf(TEXT("CPU %d人の試合をカメラで見る"), CPUs);
					CP::HudText3D(CP::HudAbove(ST, 1), Watch, 32.0f, 46.0f, CP::HudFit(Watch, 32.0f, SW - 64.0f), Paper, CP::ETextAlign::Left, TEXT("Black"), 2.0f);
				}
				else
				{
					struct FPart
					{
						const TCHAR* Label;
						int32 Count;
						FLinearColor Color;
					};
					const FPart Parts[] = {{TEXT("プレイヤー"), People, Ice}, {TEXT("CPU"), CPUs, CPUs > 0 ? Fire : Muted}, {TEXT("合計"), Total, Gold}};
					const TCHAR* Signs[] = {TEXT("＋"), TEXT("＝")};
					for (int32 Part = 0; Part < 3; ++Part)
					{
						const float X = 40.0f + Part * 270.0f;
						ST.Text(Parts[Part].Label, X, 16.0f, 17.0f, Muted, CP::ETextAlign::Left, TEXT("Bold"));
						CP::HudText3D(CP::HudAbove(ST, 1), FString::Printf(TEXT("%d"), Parts[Part].Count), X, 36.0f, 52.0f, Parts[Part].Color,
							CP::ETextAlign::Left, TEXT("BlackItalic"), 3.0f);
						ST.Text(TEXT("人"), X + CP::HudMeasure(FString::FromInt(Parts[Part].Count), 52.0f, TEXT("BlackItalic")) + 10.0f, 66.0f, 22.0f, Paper,
							CP::ETextAlign::Left, TEXT("Black"));
						if (Part < 2)
						{
							ST.Text(Signs[Part], X + 210.0f, 44.0f, 34.0f, WithAlpha(Paper, 0.5f), CP::ETextAlign::Center, TEXT("Black"));
						}
					}
				}
			}

			// On the right: the kind of match chosen, what it is and how it is won (クラッシュボール has its own guide).
			if (bModePicker || bBallSwitch)
			{
			}
			else if (Rules.bCrashBall)
			{
				PaintCrashRuleGuide(RuleSide, OutDrawElements, BaseLayer + 2, T);
			}
			else
			{
				const float In = EaseOut((T - 0.18f) / 0.35f);
				constexpr float CW = 570.0f;
				constexpr float CH = 494.0f;
				const FGeometry CardSpace = MakeSkewed(RuleSide, 920.0f + (1.0f - In) * 80.0f, 196.0f, CW, CH, -0.06f);
				const CP::FPainter C{CardSpace, OutDrawElements, BaseLayer + 2, In};
				C.Box(14.0f, 16.0f, CW, CH, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
				FLinearColor Deep = ModeColor * 0.2f;
				Deep.A = 0.96f;
				CP::HudPoly(C, {FVector2D(0.0, 0.0), FVector2D(CW, 0.0), FVector2D(CW, CH), FVector2D(0.0, CH)},
					CP::MakeFill(Deep, FLinearColor(0.008f, 0.01f, 0.025f, 0.97f)));
				const CP::FPainter CU = CP::HudAbove(C, 1);
				CP::HudPoly(CU, {FVector2D(0.0, 0.0), FVector2D(CW, 0.0), FVector2D(CW, 8.0), FVector2D(0.0, 8.0)},
					CP::MakeFill(FMath::Lerp(ModeColor, Paper, 0.35f), ModeColor));
				CU.Outline(0.0f, 0.0f, CW, CH, WithAlpha(Paper, 0.12f), 1.0f);
				const CP::FPainter CT = CP::HudAbove(C, 3);
				const FString English = ChaosImpactRuleCard::GetEnglish(Rules);
				CT.Text(English, 34.0f, 26.0f, 18.0f, ModeColor, CP::ETextAlign::Left, TEXT("BlackItalic"));
				const FString Kind = ChaosImpactMatch::DescribeRule(Rules).Replace(TEXT("  "), TEXT(" "));
				CP::HudText3D(CP::HudAbove(CT, 1), Kind, 34.0f, 52.0f, CP::HudFit(Kind, 44.0f, CW - 68.0f), Paper, CP::ETextAlign::Left, TEXT("Black"), 3.0f);
				// The emblem.
				PaintModeEmblem(CP::HudAbove(C, 2), Rules, FVector2D(CW * 0.5f, 196.0), 72.0f, WithAlpha(FMath::Lerp(ModeColor, Paper, 0.3f), 0.85f), T);
				// How it goes, three points.
				const TArray<FString> Points = ChaosImpactRuleCard::GetPoints(Rules, Total);
				for (int32 Index = 0; Index < Points.Num(); ++Index)
				{
					const float Y = 298.0f + Index * 42.0f;
					CT.Disc(FVector2D(44.0, Y + 14.0), 5.0f, ModeColor);
					CT.Text(Points[Index], 62.0f, Y, CP::HudFit(Points[Index], 21.0f, CW - 96.0f, TEXT("Bold")), Index == 0 ? Paper : WithAlpha(Paper, 0.8f),
						CP::ETextAlign::Left, TEXT("Bold"));
				}
				const FString Stage = TEXT("ステージは次の画面で選びます");
				CT.Box(34.0f, CH - 60.0f, CW - 68.0f, 1.0f, WithAlpha(Paper, 0.14f));
				CT.Text(Stage, 34.0f, CH - 46.0f, CP::HudFit(Stage, 18.0f, CW - 68.0f, TEXT("Bold")), Muted, CP::ETextAlign::Left, TEXT("Bold"));
			}
			if (bBallSwitch)
			{
				// ボールスイッチ: the page dimmed under it, a heading, how many are on, and how to use it.
				const float Veil = EaseOut(static_cast<float>(FPlatformTime::Seconds() - BallSwitchAt) / 0.2f);
				FMenuPainter{AllottedGeometry, OutDrawElements, BaseLayer + 7}.Box(0.0f, 0.0f, AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y,
					FLinearColor(0.0f, 0.004f, 0.02f, 0.9f * Veil));
				const CP::FPainter Head{DesignGeometry, OutDrawElements, BaseLayer + 8, Veil};
				const float HeadX = bUprightPage ? 60.0f : 110.0f;
				CP::HudText3D(Head, TEXT("ボールスイッチ"), HeadX, bUprightPage ? 100.0f : 92.0f, 54.0f, Paper, CP::ETextAlign::Left, TEXT("Black"), 3.0f);
				const int32 On = ChaosImpactBallSwitch::CountOn(Rules);
				const int32 All = ChaosImpactBallSwitch::GetSwitchable().Num();
				const FString Count = FString::Printf(TEXT("オン %d / %d"), On, All);
				const float ChipX = HeadX + CP::HudMeasure(TEXT("ボールスイッチ"), 54.0f) + 36.0f;
				const float ChipY = bUprightPage ? 120.0f : 112.0f;
				CP::RoundedBox(Head, ChipX, ChipY, CP::HudMeasure(Count, 22.0f) + 36.0f, 40.0f, 20.0f, On > 0 ? FLinearColor(0.12f, 0.6f, 0.32f, 1.0f) : Fire);
				CP::HudAbove(Head, 1).Text(Count, ChipX + 18.0f, ChipY + 5.0f, 22.0f, Paper, CP::ETextAlign::Left, TEXT("Black"));
				// Leaving with nothing on was just refused: the note flashes.
				const double Denied = FPlatformTime::Seconds() - BallSwitchDeniedAt;
				const bool bNormalOff = !ChaosImpactBallSwitch::IsOn(Rules, EChaosImpactBallType::Normal);
				const FString Note = On == 0 ? TEXT("すべてオフ：1種類以上オンにしないと戻れません")
					: bNormalOff ? TEXT("ノーマルがオフ：オンにした特殊ボールだけが出てきます")
					: TEXT("オフにしたボールは出てきません（デュエル・トーナメントのスロットにも）");
				const FLinearColor NoteColor = On == 0 ? (Denied < 1.2 && FMath::Fmod(Denied, 0.3) < 0.15 ? Paper : Fire) : bNormalOff ? Gold : Muted;
				if (bUprightPage)
				{
					Head.Text(Note, 60.0f, 196.0f, CP::HudFit(Note, 18.0f, 780.0f, TEXT("Bold")), NoteColor, CP::ETextAlign::Left, TEXT("Bold"));
				}
				else
				{
					Head.Text(Note, 1490.0f, 112.0f, CP::HudFit(Note, 18.0f, 740.0f, TEXT("Bold")), NoteColor, CP::ETextAlign::Right, TEXT("Bold"));
				}
				if (!IsPhoneLayout())
				{
					Head.Text(ChaosImpactHints::Text(GetOwningPlayer(), TEXT("{DPad|矢印}：えらぶ　　{Confirm}：オン・オフ　　{Back}：もどる")), 1490.0f, 160.0f,
						17.0f, Muted, CP::ETextAlign::Right, TEXT("Bold"));
				}
			}
			if (bModePicker)
			{
				// The list of every kind: the page dimmed under it, a heading, and each row's kind on its left.
				const float Veil = EaseOut(static_cast<float>(FPlatformTime::Seconds() - ModePickerAt) / 0.2f);
				FMenuPainter{AllottedGeometry, OutDrawElements, BaseLayer + 7}.Box(0.0f, 0.0f, AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y,
					FLinearColor(0.0f, 0.004f, 0.02f, 0.9f * Veil));
				const CP::FPainter Head{DesignGeometry, OutDrawElements, BaseLayer + 8, Veil};
				CP::HudText3D(Head, TEXT("ルールをえらぶ"), bUprightPage ? 60.0f : 110.0f, 100.0f, 54.0f, Paper, CP::ETextAlign::Left, TEXT("Black"), 3.0f);
				if (!IsPhoneLayout())
				{
					Head.Text(ChaosImpactHints::Text(GetOwningPlayer(), TEXT("{DPad|矢印}：えらぶ　　{Confirm}：決定　　{Back}：もどる")), 1490.0f, 128.0f, 17.0f,
						Muted, CP::ETextAlign::Right, TEXT("Bold"));
				}
				const TCHAR* Kinds[] = {TEXT("バトル"), TEXT("バトルロイヤル"), TEXT("そのほか"), TEXT("パーティ"), TEXT("大会")};
				static_assert(UE_ARRAY_COUNT(Kinds) == ModePickerRows);
				for (int32 GridRow = 0; GridRow < ModePickerRows; ++GridRow)
				{
					if (bUprightPage)
					{
						// (Upright: the kind's name over its tiles.)
						const float HeadTop = ModePickerHeadY[GridRow];
						Head.Box(60.0f, HeadTop + 6.0f, 6.0f, 28.0f, ModePickerRowColor(GridRow));
						Head.Text(Kinds[GridRow], 78.0f, HeadTop + 2.0f, 24.0f, ModePickerRowColor(GridRow), CP::ETextAlign::Left, TEXT("Black"));
						continue;
					}
					const float Top = ModePickerTop + GridRow * ModePickerStep;
					const float Shift = GridRow * ModePickerStep * 0.1f;
					Head.Box(110.0f - Shift, Top + 8.0f, 6.0f, ModePickerTile - 16.0f, ModePickerRowColor(GridRow));
					Head.Text(Kinds[GridRow], 128.0f - Shift, Top + ModePickerTile * 0.5f - 16.0f, CP::HudFit(Kinds[GridRow], 24.0f, 150.0f),
						ModePickerRowColor(GridRow), CP::ETextAlign::Left, TEXT("Black"));
				}
			}
		}
	}
	else if (Screen == EChaosImpactScreen::StageSelect)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("STAGE SELECT"), T);
		if (const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			// The rules just chosen, as a reminder of what the stage is for.
			const FChaosImpactMatchRules& Rules = Controller->GetPendingMatchRules();
			const float ChipIn = EaseOut((T - 0.1f) / 0.3f);
			const FGeometry ChipSide = IsPortraitCanvas() ? MoveDesign(DesignGeometry, FVector2D(770.0, 96.0), FVector2D(110.0, 1400.0), 1.0f) : DesignGeometry;
			const FMenuPainter Chip{MakeSkewed(ChipSide, 770.0f + (1.0f - ChipIn) * 80.0f, 96.0f, 680.0f, 70.0f, -0.3f),
				OutDrawElements, BaseLayer + 2, ChipIn};
			Chip.Box(0.0f, 0.0f, 680.0f, 70.0f, FLinearColor(0.012f, 0.016f, 0.03f, 0.92f));
			Chip.Box(0.0f, 0.0f, 10.0f, 70.0f, Rules.bSpectate ? Ice : Gold);
			const FString About = Rules.bTournament || Rules.bDuel
				? FString::Printf(TEXT("%s%s"), *ChaosImpactMatch::DescribeRule(Rules), Rules.bTournament ? TEXT(" ・ ランダム：試合ごとに抽選") : TEXT(""))
				: FString::Printf(TEXT("%s%s ・ %d分 ・ CPU %d人%s"), Rules.bSpectate ? TEXT("観戦 ・ ") : TEXT(""),
					*ChaosImpactMatch::DescribeRule(Rules), Rules.Minutes, Rules.CPUCount,
					Rules.CPUCount > 0 ? *FString::Printf(TEXT("（%s）"), ChaosImpactMatch::GetCPULevelName(Rules.CPULevel)) : TEXT(""));
			Chip.Text(About, 346.0f, 18.0f, ChaosImpactPaint::HudFit(About, 24.0f, 640.0f, TEXT("Bold")), Paper, ETextAlign::Center, TEXT("Bold"));
		}
	}
	else if (Screen == EChaosImpactScreen::TeamSelect)
	{
		PaintHeader(DesignGeometry, OutDrawElements, BaseLayer + 2, TEXT("TEAM SELECT"), T);
		PaintTeamCards(DesignGeometry, OutDrawElements, BaseLayer + 3, T);
	}
	else if (Screen == EChaosImpactScreen::TrainingSettings)
	{
		P.Text(TEXT("TRAINING SETTINGS"), 800, 92, 62, Paper, ETextAlign::Center);
		P.Box(610, 186, 190, 8, Ice);
		P.Box(800, 186, 190, 8, Fire);
	}

	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Screen == EChaosImpactScreen::Title)
		{
			break;
		}
		const FMenuEntry& Entry = Entries[Index];
		const float Blend = SelectBlend.IsValidIndex(Index)
			? SelectBlend[Index] : (Index == SelectedIndex ? 1.0f : 0.0f);
		const float EntryIn = bFrontEnd ? EaseOut((T - 0.12f - 0.05f * Index) / 0.35f) : 1.0f;
		const FSlateRect Rect = Entry.Rect.OffsetBy(FVector2D((1.0f - EntryIn) * 120.0f, 0.0f));
		const bool bPressed = PressedIndex == Index;
		if (Screen == EChaosImpactScreen::TrainingOverlay && Entry.Detail == TEXT("ball_type"))
		{
			const ChaosImpactPaint::FPainter Tile{DesignGeometry,OutDrawElements,BaseLayer + 4};
			const ChaosImpactPaint::FPainter TileText{DesignGeometry,OutDrawElements,BaseLayer + 5};
			const float X = Rect.Left, Y = Rect.Top, W = Rect.GetSize().X, H = Rect.GetSize().Y;
			const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
			const bool bCurrent = Owner && static_cast<int32>(Owner->GetTrainingSummonBallType()) == FCString::Atoi(*Entry.Number);
			Tile.Box(X,Y,W,H,FMath::Lerp(FLinearColor(0.015f,0.023f,0.035f,1),FLinearColor(0.07f,0.11f,0.18f,1),Blend));
			Tile.Outline(X,Y,W,H,Index == SelectedIndex ? Paper : bCurrent ? Gold : WithAlpha(Paper,0.25f),Index == SelectedIndex || bCurrent ? 3 : 1);
			// (The ball and its name both inside the tile.)
			const FVector2D At(X + W * 0.5f,Y + 27);
			Tile.Disc(At + FVector2D(2,3),17,Ink);
			Tile.Disc(At,17,Entry.Accent); Tile.Ring(At,18,Paper,2);
			Tile.Disc(At + FVector2D(-5,-6),4,WithAlpha(Paper,0.7f));
			TileText.Text(Entry.Title,X + W * 0.5f,Y + 50,ChaosImpactPaint::HudFit(Entry.Title,20.0f,W - 12.0f),Paper,ChaosImpactPaint::ETextAlign::Center);
			if (bCurrent) { TileText.Text(TEXT("✓"),X + W - 22,Y + 8,22,Gold,ChaosImpactPaint::ETextAlign::Center); }
		}
		else if ((Screen == EChaosImpactScreen::ModeSelect || Screen == EChaosImpactScreen::VSSelect
			|| Screen == EChaosImpactScreen::OnlinePrivate) && (Index < 2 || (Screen == EChaosImpactScreen::VSSelect && Index >= 3)))
		{
			PaintCard(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, Entry.Number, Entry.Title,
				Entry.Accent, Blend, bPressed, EntryIn, T, 118.0f, 0);
		}
		else if (Screen == EChaosImpactScreen::MultiReady && !Entry.Number.IsEmpty())
		{
			PaintOnlineTile(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, Entry.Number, Entry.Title, Entry.Detail, Entry.Accent,
				Entry.bDisabled ? 0.0f : Blend, bPressed, Entry.bDisabled, EntryIn, T);
		}
		else if (Screen == EChaosImpactScreen::MultiReady && (Index == 4 || Index == 5 || Index == 7 || Index == 8))
		{
			// The bottom row: 戻る, カラーエディット, 回線チェック, なまえ (with the name chosen now).
			const FString Kind = Index == 5 ? TEXT("back") : Index == 7 ? TEXT("colour_edit") : Index == 8 ? TEXT("linecheck") : TEXT("name");
			PaintOnlineBar(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, Kind, Entry.Title, Entry.Accent, Blend, bPressed, EntryIn);
		}
		else if (Screen == EChaosImpactScreen::StageSelect && IsDuelStageSelect() && Index <= ChaosImpactMatch::DuelStageCount)
		{
			if (DuelShots.IsValidIndex(Index) && DuelShots[Index])
			{
				PaintStageShotCard(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, DuelShotBrushes[Index],
					Entry.Number, Entry.Title, Entry.Accent, Blend, bPressed, EntryIn, T);
			}
			else
			{
				PaintCard(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, Entry.Number, Entry.Title,
					Entry.Accent, Blend, bPressed, EntryIn, T, (Rect.Right - Rect.Left) < 400.0f ? 44.0f : 56.0f, 0);
			}
		}
		else if (Screen == EChaosImpactScreen::StageSelect && !IsDuelStageSelect() && Index < ChaosImpactMatch::StageCount)
		{
			if (StageShots.IsValidIndex(Index) && StageShots[Index])
			{
				PaintStageShotCard(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, StageShotBrushes[Index],
					Entry.Number, Entry.Title, Entry.Accent, Blend, bPressed, EntryIn, T);
			}
			else
			{
				const float BigFontSize = (Rect.Bottom - Rect.Top) < 320.0f ? 40.0f : 64.0f;
				PaintCard(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, Entry.Number, Entry.Title,
					Entry.Accent, Blend, bPressed, EntryIn, T, BigFontSize, 0);
				PaintStageMap(DesignGeometry, OutDrawElements, BaseLayer + 4, Rect, Index, Blend, EntryIn);
			}
		}
		else if (Screen == EChaosImpactScreen::MatchRules && bBallSwitch && Entry.Detail == TEXT("ball"))
		{
			// A ball: its ball (greyed and struck through when off), its name, ON / OFF.
			namespace CP = ChaosImpactPaint;
			const EChaosImpactBallType Kind = static_cast<EChaosImpactBallType>(FCString::Atoi(*Entry.Number));
			const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
			const bool bOn = !Owner || ChaosImpactBallSwitch::IsOn(Owner->GetPendingMatchRules(), Kind);
			const float TileIn = EaseOut(static_cast<float>(FPlatformTime::Seconds() - BallSwitchAt - 0.015 * Index) / 0.25f);
			const float B = EaseOut(Blend);
			const float W = static_cast<float>(Rect.GetSize().X);
			const float H = static_cast<float>(Rect.GetSize().Y);
			const FLinearColor Color = ChaosImpactBallTypes::GetColor(Kind);
			const FGeometry Card = MakeSkewed(DesignGeometry, static_cast<float>(Rect.Left), static_cast<float>(Rect.Top) - 8.0f * B, W, H, -0.06f,
				(1.0f + 0.03f * B) * (bPressed ? 0.96f : 1.0f));
			const CP::FPainter Tile{Card, OutDrawElements, BaseLayer + 9, TileIn};
			Tile.Box(8.0f, 10.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
			FLinearColor Deep = Color * (bOn ? 0.22f + 0.18f * B : 0.05f);
			Deep.A = 0.97f;
			CP::HudPoly(Tile, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
				CP::MakeFill(bOn ? Deep : FLinearColor(0.04f, 0.045f, 0.06f, 0.97f), FLinearColor(0.008f, 0.01f, 0.025f, 0.97f)));
			const CP::FPainter Up = CP::HudAbove(Tile, 1);
			Up.Box(0.0f, 0.0f, W, 6.0f, bOn ? Color : WithAlpha(Muted, 0.5f));
			const FVector2D Ball(W * 0.5f, H * 0.4f);
			if (bOn)
			{
				Up.Disc(Ball, 52.0f + 6.0f * B * (0.5f + 0.5f * FMath::Sin(T * 4.0f)), WithAlpha(Color, 0.2f + 0.15f * B));
			}
			const CP::FPainter Icon{Card, OutDrawElements, BaseLayer + 11, TileIn * (bOn ? 1.0f : 0.35f)};
			UChaosImpactChargeWidget::PaintBallIcon(Icon, Ball, 38.0f, true, Kind, 0.0f, T);
			const CP::FPainter Top = CP::HudAbove(Tile, 6);
			if (!bOn)
			{
				Top.Line(Ball + FVector2D(-46.0, 46.0), Ball + FVector2D(46.0, -46.0), FLinearColor(0.95f, 0.2f, 0.25f, 0.9f), 7.0f);
			}
			const FString Name = Entry.Title;
			Top.Text(Name, W * 0.5f, H - 74.0f, CP::HudFit(Name, 22.0f, W - 24.0f), bOn ? Paper : Muted, CP::ETextAlign::Center, TEXT("Black"));
			const FString State = bOn ? TEXT("ON") : TEXT("OFF");
			const float SW = 64.0f;
			CP::RoundedBox(Top, W * 0.5f - SW * 0.5f, H - 40.0f, SW, 26.0f, 13.0f, bOn ? FLinearColor(0.12f, 0.62f, 0.32f, 1.0f) : FLinearColor(0.3f, 0.32f, 0.38f, 1.0f));
			CP::HudAbove(Top, 1).Text(State, W * 0.5f, H - 38.0f, 16.0f, Paper, CP::ETextAlign::Center, TEXT("BlackItalic"));
			if (B > 0.01f)
			{
				CP::HudAbove(Top, 2).Outline(-5.0f, -5.0f, W + 10.0f, H + 10.0f, WithAlpha(Paper, B * (0.6f + 0.3f * FMath::Sin(T * 5.0f))), 3.0f);
			}
		}
		else if (Screen == EChaosImpactScreen::MatchRules && bBallSwitch)
		{
			PaintBar(DesignGeometry, OutDrawElements, BaseLayer + 9, Rect, Entry.Title, Entry.Accent, Blend, bPressed, Entry.bDisabled, 1.0f, T);
		}
		else if (Screen == EChaosImpactScreen::MatchRules && bModePicker && Entry.Detail == TEXT("mode"))
		{
			const float TileIn = EaseOut(static_cast<float>(FPlatformTime::Seconds() - ModePickerAt - 0.02 * Index) / 0.25f);
			const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
			const int32 Mode = FCString::Atoi(*Entry.Number);
			PaintModeTile(DesignGeometry, OutDrawElements, BaseLayer + 9, Rect, Mode, Entry.Title, Entry.Accent, Blend, bPressed, Entry.bDisabled,
				Owner && Owner->GetMatchModeChoice() == Mode, Owner ? Owner->GetMatchModeBlocker(AChaosImpactPlayerController::GetChoiceMode(Mode)) : FString(),
				TileIn, T);
		}
		else if (Screen == EChaosImpactScreen::MatchRules && bModePicker)
		{
			PaintBar(DesignGeometry, OutDrawElements, BaseLayer + 9, Rect, Entry.Title, Entry.Accent, Blend, bPressed, Entry.bDisabled, 1.0f, T);
		}
		else if (Screen == EChaosImpactScreen::MatchRules && (Index < 4 || Index == 7 || Index == 8))
		{
			PaintRuleRow(DesignGeometry, OutDrawElements, BaseLayer + 4, Rect, Entry.Title, Entry.Number, Entry.Accent, Blend, bPressed,
				Entry.bDisabled, Entry.Detail == TEXT("fixed"), EntryIn, T);
		}
		else if ((Screen == EChaosImpactScreen::TrainingSetup && Index < 4)
			|| (Screen == EChaosImpactScreen::OnlinePlayers && Index < 2))
		{
			PaintCard(DesignGeometry, OutDrawElements, BaseLayer + 3, Rect, Entry.Number, Entry.Title,
				Entry.Accent, Blend, bPressed, EntryIn, T, 170.0f, Index + 1);
		}
		else if (Screen == EChaosImpactScreen::RoomList && Entry.Detail != TEXT("refresh") && Entry.Detail != TEXT("back"))
		{
			// A room: name, host, members, connection bars, and why it cannot be joined when it cannot.
			const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
			const float W = static_cast<float>(Rect.GetSize().X);
			const float H = static_cast<float>(Rect.GetSize().Y);
			const FMenuPainter Row{MakeSkewed(DesignGeometry, static_cast<float>(Rect.Left), static_cast<float>(Rect.Top), W, H, -0.12f),
				OutDrawElements, BaseLayer + 4, EntryIn};
			Row.Box(10.0f, 10.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
			Row.Box(0.0f, 0.0f, W, H, FMath::Lerp(FLinearColor(0.02f, 0.027f, 0.047f, 0.95f),
				FLinearColor(0.05f, 0.09f, 0.16f, 0.98f), Blend));
			Row.Box(0.0f, 0.0f, 12.0f + 10.0f * Blend, H, Entry.bDisabled ? Muted : Entry.Accent);
			// (Fitted: an upright row is narrower. Taller rows put the words lower and bigger.)
			const bool bTall = H >= 110.0f;
			const float NameRoom = W - 44.0f - (bTall ? 200.0f : 260.0f);
			Row.Text(Entry.Title, 44.0f, bTall ? 14.0f : 6.0f, ChaosImpactPaint::HudFit(Entry.Title, bTall ? 38.0f : 34.0f, NameRoom), Entry.bDisabled ? Muted : Paper,
				ETextAlign::Left, TEXT("Black"));
			const FString Host = FString::Printf(TEXT("ホスト  %s"), *Entry.Detail);
			Row.Text(Host, 46.0f, bTall ? 72.0f : 48.0f, ChaosImpactPaint::HudFit(Host, bTall ? 24.0f : 20.0f, NameRoom, TEXT("Bold")), Muted, ETextAlign::Left, TEXT("Bold"));
			Row.Text(Entry.Number, W - 210.0f, bTall ? 70.0f : 20.0f, 32.0f, Entry.bDisabled ? Muted : Paper, ETextAlign::Right, TEXT("Bold"));
			if (Sessions && Sessions->GetRoomListings().IsValidIndex(Index))
			{
				const FChaosImpactRoomListing& Listing = Sessions->GetRoomListings()[Index];
				const int32 Level = Listing.PingMs <= 40 ? 4 : Listing.PingMs <= 80 ? 3 : Listing.PingMs <= 150 ? 2 : 1;
				const FLinearColor SignalColor = Level == 4 ? FLinearColor(0.2f, 0.95f, 0.45f)
					: Level == 3 ? FLinearColor(0.65f, 0.95f, 0.3f) : Level == 2 ? Gold : Fire;
				for (int32 Bar = 0; Bar < 4; ++Bar)
				{
					const float BarHeight = 12.0f + Bar * 11.0f;
					Row.Box(W - 170.0f + Bar * 16.0f, H - 16.0f - BarHeight, 11.0f, BarHeight,
						Bar < Level ? SignalColor : WithAlpha(Paper, 0.16f));
				}
				if (Entry.bDisabled)
				{
					Row.Box(W - 104.0f, 22.0f, 92.0f, 36.0f, Fire);
					Row.Text(Sessions->GetJoinBlocker(Listing), W - 58.0f, 24.0f, 24.0f, Paper, ETextAlign::Center, TEXT("Black"));
				}
				else if (Sessions->WouldJoinAsSpectator(Listing))
				{
					// Mid-match or closed: joins to watch.
					Row.Box(W - 104.0f, 22.0f, 92.0f, 36.0f, Gold);
					Row.Text(TEXT("観戦"), W - 58.0f, 24.0f, 24.0f, Ink, ETextAlign::Center, TEXT("Black"));
				}
			}
			if (Blend > 0.01f)
			{
				Row.Outline(-4.0f, -4.0f, W + 8.0f, H + 8.0f, WithAlpha(Paper, 0.6f * Blend), 3.0f);
			}
		}
		else if (Screen == EChaosImpactScreen::MatchEnd && Entry.Detail == TEXT("row"))
		{
			// The row itself is drawn with the results: only the cursor on it.
			if (Blend > 0.01f)
			{
				const FMenuPainter RowCursor{DesignGeometry, OutDrawElements, BaseLayer + 4, Blend};
				const float W = static_cast<float>(Rect.GetSize().X);
				const float H = static_cast<float>(Rect.GetSize().Y);
				RowCursor.Outline(static_cast<float>(Rect.Left) - 4.0f, static_cast<float>(Rect.Top) - 4.0f, W + 8.0f, H + 8.0f,
					WithAlpha(Paper, 0.6f + 0.3f * FMath::Sin(T * 6.0f)), 3.0f);
				RowCursor.Text(TEXT("▶"), static_cast<float>(Rect.Left) - 30.0f, static_cast<float>(Rect.Top) + H * 0.5f - 13.0f, 20.0f, Paper);
			}
		}
		else if (Screen == EChaosImpactScreen::MatchEnd && (Entry.Detail == TEXT("awards") || Entry.Detail == TEXT("stats")))
		{
			// A tab at the screen's edge: a chevron pointing the way, with the page's name down it.
			const bool bForward = Entry.Detail == TEXT("awards");
			const float W = static_cast<float>(Rect.GetSize().X);
			const float H = static_cast<float>(Rect.GetSize().Y);
			const float X = static_cast<float>(Rect.Left);
			const float Y = static_cast<float>(Rect.Top);
			const FMenuPainter Tab{DesignGeometry, OutDrawElements, BaseLayer + 4};
			Tab.Box(X, Y, W, H, FMath::Lerp(WithAlpha(Ink, 0.82f), FLinearColor(0.05f, 0.09f, 0.16f, 0.95f), Blend));
			Tab.Box(bForward ? X + W - 5.0f : X, Y, 5.0f, H, Entry.Accent);
			const float Direction = bForward ? 1.0f : -1.0f;
			const float Nudge = Direction * 6.0f * (0.5f + 0.5f * FMath::Sin(T * 5.0f));
			const FVector2D Tip(X + W * 0.5f + 12.0f * Direction + Nudge, Y + 56.0f);
			const FLinearColor ChevronColor = FMath::Lerp(Entry.Accent, Paper, Blend * 0.6f);
			Tab.Line(Tip + FVector2D(-22.0f * Direction, -28.0f), Tip, ChevronColor, 7.0f);
			Tab.Line(Tip, Tip + FVector2D(-22.0f * Direction, 28.0f), ChevronColor, 7.0f);
			for (int32 Letter = 0; Letter < Entry.Title.Len(); ++Letter)
			{
				Tab.Text(Entry.Title.Mid(Letter, 1), X + W * 0.5f, Y + 104.0f + Letter * 28.0f, 21.0f, Paper, ETextAlign::Center, TEXT("Black"));
			}
			if (Blend > 0.01f)
			{
				Tab.Outline(X - 3.0f, Y - 3.0f, W + 6.0f, H + 6.0f, WithAlpha(Paper, 0.7f * Blend), 3.0f);
			}
		}
		else if (Screen == EChaosImpactScreen::Pause && PauseConfirm.IsEmpty())
		{
			const float ItemIn = EaseOut((T - 0.08f - 0.04f * Index) / 0.3f);
			const FSlateRect ItemRect = Rect.OffsetBy(FVector2D((1.0f - ItemIn) * -80.0f, 0.0f));
			PaintPauseItem(DesignGeometry, OutDrawElements, BaseLayer + 4, ItemRect, Entry.Title, Entry.Accent, Blend, bPressed,
				Entry.bDisabled, ItemIn, T, Index + 1);
		}
		else
		{
			PaintBar(DesignGeometry, OutDrawElements, BaseLayer + (Screen == EChaosImpactScreen::Pause ? 8 : 4), Rect, Entry.Title, Entry.Accent,
				Blend, bPressed, Entry.bDisabled, EntryIn, T);
		}
	}

	if (bFrontEnd && Screen != EChaosImpactScreen::Title)
	{
		PaintEnterWipe(DesignGeometry, OutDrawElements, BaseLayer + 6, T);
	}
	if (SecretChoice != INDEX_NONE)
	{
		namespace CP = ChaosImpactPaint;
		const float In = EaseOut(static_cast<float>(FPlatformTime::Seconds() - SecretChoiceAt) / 0.25f);
		const CP::FPainter Shade{AllottedGeometry, OutDrawElements, BaseLayer + 8, In};
		Shade.Box(0.0f, 0.0f, AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y, FLinearColor(0.0f, 0.005f, 0.02f, 0.82f));
		const CP::FPainter Card{DesignGeometry, OutDrawElements, BaseLayer + 9, In}, Word{DesignGeometry, OutDrawElements, BaseLayer + 10, In};
		CP::HudText3D(Word, TEXT("どちらで遊ぶ？"), 800.0f, 214.0f, 54.0f, CP::Paper, CP::ETextAlign::Center, TEXT("BlackItalic"), 3.0f);
		const TCHAR* const Names[] = {TEXT("RPG"), TEXT("バトルロイヤル")};
		const TCHAR* const Notes[] = {TEXT("冒険と戦いの試作版"), TEXT("60人・ボールで最後の1チームへ")};
		const FLinearColor Tints[] = {CP::Ice, CP::Fire};
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FBox2D R = SecretChoiceRect(Index);
			const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y), W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
			const bool bOn = SecretChoice == Index;
			FLinearColor Deep = Tints[Index] * 0.25f;
			Deep.A = 0.97f;
			CP::HudPoly(Card, {FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H)},
				bOn ? CP::MakeFill(Tints[Index] * FLinearColor(0.7f, 0.7f, 0.7f, 1.0f), Deep) : CP::MakeFill(FLinearColor(0.05f, 0.07f, 0.13f, 0.96f), FLinearColor(0.01f, 0.014f, 0.03f, 0.96f)));
			Word.Box(X, Y, W, 6.0f, Tints[Index]);
			if (bOn) { Word.Outline(X, Y, W, H, CP::Gold, 3.0f); }
			Word.Text(Names[Index], X + W * 0.5f, Y + 92.0f, CP::HudFit(Names[Index], 50.0f, W - 40.0f, TEXT("Black")), CP::Paper, CP::ETextAlign::Center, TEXT("Black"), 2.0f, CP::Ink);
			Word.Text(Notes[Index], X + W * 0.5f, Y + 176.0f, CP::HudFit(Notes[Index], 22.0f, W - 40.0f, TEXT("Bold")), CP::WithAlpha(CP::Paper, 0.85f), CP::ETextAlign::Center, TEXT("Bold"));
		}
		const FString Hint = ChaosImpactHints::Text(GetOwningPlayer(), TEXT("← →：えらぶ　　{Confirm}：はじめる　　{Back}：閉じる"));
		Word.Text(Hint, 800.0f, 660.0f, CP::HudFit(Hint, 20.0f, 1000.0f, TEXT("Bold")), CP::WithAlpha(CP::Paper, 0.7f), CP::ETextAlign::Center, TEXT("Bold"));
		return BaseLayer + 11;
	}
	return BaseLayer + 7;
}

void UChaosImpactMenuWidget::Navigate(const FKey Key)
{
	// (Nothing moves under モード選択's スマホをつなぐ panel.)
	if (Screen == EChaosImpactScreen::ModeSelect && bPhonePanel)
	{
		return;
	}
	if (Entries.IsEmpty())
	{
		return;
	}
	if (Key != EKeys::Tab && HandlePasswordKey(Key))
	{
		return;
	}
	const bool bLeft = Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left;
	const bool bRight = Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right;
	if (Screen == EChaosImpactScreen::MatchRules && bBallSwitch && Key != EKeys::Tab)
	{
		// Two rows of nine, then もどる, すべてオン, すべてオフ along the bottom (entries Tiles + 1,
		// Tiles, Tiles + 2).
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		const int32 Tiles = Entries.Num() - 3;
		const int32 Bottom[] = {Tiles + 1, Tiles, Tiles + 2};
		constexpr int32 Columns = BallSwitchColumns;
		if (SelectedIndex < Tiles)
		{
			const int32 Row = SelectedIndex / Columns;
			int32 Column = SelectedIndex % Columns;
			if (bLeft || bRight)
			{
				const int32 RowLength = FMath::Min(Columns, Tiles - Row * Columns);
				Column = (Column + (bRight ? 1 : RowLength - 1)) % RowLength;
				SelectedIndex = Row * Columns + Column;
			}
			else if (bUp)
			{
				SelectedIndex = Row == 0 ? Tiles + 1 : Column;
			}
			else
			{
				SelectedIndex = Row == 0 ? FMath::Min(Columns + Column, Tiles - 1) : Bottom[Column <= 1 ? 0 : Column <= 4 ? 1 : 2];
			}
			if (SelectedIndex < Tiles)
			{
				LastBallSwitchTile = SelectedIndex;
			}
		}
		else if (bLeft || bRight)
		{
			const int32 At = SelectedIndex == Tiles + 1 ? 0 : SelectedIndex == Tiles ? 1 : 2;
			SelectedIndex = Bottom[(At + (bRight ? 1 : 2)) % 3];
		}
		else
		{
			SelectedIndex = bUp ? FMath::Clamp(LastBallSwitchTile >= Columns ? LastBallSwitchTile : LastBallSwitchTile + Columns, 0, Tiles - 1)
				: FMath::Clamp(LastBallSwitchTile % Columns, 0, Tiles - 1);
		}
		return;
	}
	if (Screen == EChaosImpactScreen::MatchRules && bModePicker && Key != EKeys::Tab && Entries.IsValidIndex(SelectedIndex))
	{
		// The tiles as they stand on the screen (rows by their height; whatever the rows hold, upright or not, もどる its own
		// row): sideways within the row (round), up and down to the row above or below (round), to the tile nearest across.
		// (2026-11-23: the rows were counted by hand and fell out of step when 大会 came in: ルビーラッシュ could not be reached.)
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		TArray<float> RowTops;
		for (const FMenuEntry& Entry : Entries)
		{
			if (!RowTops.ContainsByPredicate([&Entry](const float Top) { return FMath::Abs(Top - Entry.Rect.Top) < 20.0f; }))
			{
				RowTops.Add(Entry.Rect.Top);
			}
		}
		RowTops.Sort();
		const auto RowOf = [&RowTops](const FMenuEntry& Entry)
		{
			for (int32 Row = 0; Row < RowTops.Num(); ++Row)
			{
				if (FMath::Abs(RowTops[Row] - Entry.Rect.Top) < 20.0f) { return Row; }
			}
			return 0;
		};
		const auto InRow = [&](const int32 Row)
		{
			TArray<int32> Out;
			for (int32 Index = 0; Index < Entries.Num(); ++Index)
			{
				if (RowOf(Entries[Index]) == Row) { Out.Add(Index); }
			}
			Out.Sort([this](const int32 A, const int32 B) { return Entries[A].Rect.Left < Entries[B].Rect.Left; });
			return Out;
		};
		const FMenuEntry& From = Entries[SelectedIndex];
		const int32 Row = RowOf(From);
		if (bLeft || bRight)
		{
			const TArray<int32> Here = InRow(Row);
			const int32 At = FMath::Max(0, Here.IndexOfByKey(SelectedIndex));
			SelectedIndex = Here[(At + (bRight ? 1 : Here.Num() - 1)) % Here.Num()];
		}
		else
		{
			const TArray<int32> There = InRow((Row + (bUp ? RowTops.Num() - 1 : 1)) % RowTops.Num());
			const float Across = (From.Rect.Left + From.Rect.Right) * 0.5f;
			int32 Best = There.IsEmpty() ? SelectedIndex : There[0];
			for (const int32 Index : There)
			{
				const float Centre = (Entries[Index].Rect.Left + Entries[Index].Rect.Right) * 0.5f;
				const float BestCentre = (Entries[Best].Rect.Left + Entries[Best].Rect.Right) * 0.5f;
				Best = FMath::Abs(Centre - Across) < FMath::Abs(BestCentre - Across) ? Index : Best;
			}
			SelectedIndex = Best;
		}
		return;
	}
	if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		Controller && (bLeft || bRight))
	{
		// Rule rows change their value sideways; team select moves P1 between teams.
		if (Screen == EChaosImpactScreen::TourneyCreate && SelectedIndex >= 1 && SelectedIndex <= 5)
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				Controller->AdjustTourneySetting(SelectedIndex, bRight ? 1 : -1);
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiValue);
				BuildEntries();
			}
			return;
		}
		if (Screen == EChaosImpactScreen::MatchRules && !bModePicker && !bBallSwitch && (SelectedIndex <= 3 || SelectedIndex == 7 || SelectedIndex == 8))
		{
			if (Entries[SelectedIndex].bDisabled)
			{
				return;
			}
			Controller->AdjustMatchRule(SelectedIndex == 7 ? 4 : SelectedIndex == 8 ? 5 : SelectedIndex, bRight ? 1 : -1);
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiValue);
			BuildEntries();
			return;
		}
		if (Screen == EChaosImpactScreen::TeamSelect)
		{
			Controller->ChangeOwnTeam(bRight ? 1 : -1);
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiValue);
			return;
		}
	}
	const bool bBack = Key == EKeys::Up || Key == EKeys::Left
		|| Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Left;
	if (Screen == EChaosImpactScreen::TrainingOverlay && bTrainingTeamsOpen && (bLeft || bRight))
	{
		if (auto* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			if (SelectedIndex == 0) { Owner->ToggleTrainingTeams(); }
			else if (SelectedIndex >= 1 && SelectedIndex <= 8 && !Entries[SelectedIndex].bDisabled)
			{ Owner->CycleTrainingTeam(SelectedIndex >= 5,(SelectedIndex-1)%4,bRight ? 1 : -1); }
			BuildEntries();
		}
		return;
	}
	if (Screen == EChaosImpactScreen::TrainingOverlay && bTrainingBallPickerOpen && Key != EKeys::Tab)
	{
		const int32 Back = ChaosImpactBallTypes::SharedCount;
		if (SelectedIndex == Back)
		{
			const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
			SelectedIndex = Owner ? static_cast<int32>(Owner->GetTrainingSummonBallType()) : 0;
		}
		else if (bLeft || bRight)
		{
			// Round its own row (the last row may be short).
			const int32 RowStart = (SelectedIndex / TrainingBallColumns) * TrainingBallColumns;
			const int32 InRow = FMath::Min(TrainingBallColumns, Back - RowStart);
			SelectedIndex = RowStart + (SelectedIndex - RowStart + (bRight ? 1 : InRow - 1)) % InRow;
		}
		else if (bBack) { SelectedIndex = SelectedIndex < TrainingBallColumns ? Back : SelectedIndex - TrainingBallColumns; }
		else
		{
			// Down: the tile below; from above a short last row's gap, that row's last tile; from the last row, 戻る.
			const int32 LastRow = (Back - 1) / TrainingBallColumns;
			SelectedIndex = SelectedIndex / TrainingBallColumns >= LastRow ? Back : FMath::Min(SelectedIndex + TrainingBallColumns, Back - 1);
		}
	}
	else if (Screen == EChaosImpactScreen::ReplayList && Key != EKeys::Tab)
	{
		NavigateReplayList(Key);
	}
	else if (Screen == EChaosImpactScreen::MatchEnd && Key != EKeys::Tab)
	{
		NavigateResults(Key);
	}
	else if ((Screen == EChaosImpactScreen::ModeSelect || Screen == EChaosImpactScreen::PracticeSelect || Screen == EChaosImpactScreen::MyRoom
		|| Screen == EChaosImpactScreen::MovieRoom) && Key != EKeys::Tab)
	{
		// (2026-11-25) Laid out freely: to the nearest tile the way pressed.
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		const bool bDown = Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down;
		SelectedIndex = SpatialMove(SelectedIndex, bLeft, bRight, bUp, bDown);
	}
	else if (Screen == EChaosImpactScreen::MultiReady && Key != EKeys::Tab && Entries.Num() == 12)
	{
		// Rows: 8人 (0), 1v1 (1), 合言葉 (2) over トーナメント (6) / 戦績 (3), ランキング (10), みんなのカラー (9), プロフィール (11) /
		// 戻る (5), カラーエディット (7), 回線チェック (8), なまえ (4).
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		const int32 ToRight[] = {1, 2, 0, 10, 5, 7, 0, 8, 4, 11, 9, 3};
		const int32 ToLeft[] = {2, 0, 1, 11, 8, 4, 1, 5, 7, 10, 3, 9};
		const int32 Down[] = {3, 10, 6, 5, 2, 0, 11, 0, 1, 8, 7, 4};
		const int32 Up[] = {5, 8, 4, 0, 11, 3, 2, 10, 9, 1, 1, 6};
		SelectedIndex = bRight ? ToRight[SelectedIndex] : bLeft ? ToLeft[SelectedIndex] : bUp ? Up[SelectedIndex] : Down[SelectedIndex];
	}
	else if (Screen == EChaosImpactScreen::LineCheck && Key != EKeys::Tab)
	{
		SelectedIndex = 1 - FMath::Clamp(SelectedIndex, 0, 1);
	}
	else if (Screen == EChaosImpactScreen::ModeSelect && Key != EKeys::Tab)
	{
		// A spatial grid: Solo/Multi above Back/Training.
		const bool bHorizontal = Key == EKeys::Left || Key == EKeys::Right
			|| Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right;
		const int32 Horizontal[] = {1, 0, 3, 2};
		const int32 Vertical[] = {3, 2, 1, 0};
		SelectedIndex = bHorizontal ? Horizontal[SelectedIndex] : Vertical[SelectedIndex];
	}
	else if (Screen == EChaosImpactScreen::StageSelect && Key != EKeys::Tab)
	{
		// The small cards three to a row (the last of them おまかせ), このステージで決定 under them, the way back under that.
		const bool bHorizontal = Key == EKeys::Left || Key == EKeys::Right
			|| Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right;
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		const AChaosImpactPlayerController* CardOwner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		const int32 Stages = CardOwner ? CardOwner->GetStageCardCount() : ChaosImpactMatch::StageCount + 1;
		const int32 Back = Stages;
		const int32 Go = Stages + 1;
		constexpr int32 Cols = StageSelectLayout::Columns;
		if (SelectedIndex < Stages)
		{
			LastStageCard = SelectedIndex;
			if (bHorizontal)
			{
				const bool bToLeft = Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left;
				const int32 RowStart = (SelectedIndex / Cols) * Cols;
				const int32 RowCount = FMath::Min(Cols, Stages - RowStart);
				SelectedIndex = RowStart + (SelectedIndex - RowStart + (bToLeft ? RowCount - 1 : 1)) % RowCount;
			}
			else if (bUp)
			{
				SelectedIndex = SelectedIndex >= Cols ? SelectedIndex - Cols : Back;
			}
			else
			{
				SelectedIndex = SelectedIndex + Cols < Stages ? SelectedIndex + Cols : Go;
			}
		}
		else if (SelectedIndex == Go)
		{
			// (Up: back to the card the cursor came down from.)
			SelectedIndex = bHorizontal || !bUp ? Back : FMath::Clamp(LastStageCard, 0, Stages - 1);
		}
		else
		{
			SelectedIndex = bHorizontal || bUp ? Go : FMath::Clamp(LastStageCard % Cols, 0, Stages - 1);
		}
	}
	else if (Screen == EChaosImpactScreen::VSSelect && Key != EKeys::Tab && Entries.Num() >= 5)
	{
		// ローカル / 通信 / トーナメント (リプレイ under it) across, the back button under them; upright, one column (ローカル,
		// 通信, トーナメント, リプレイ, the back button).
		const bool bHorizontal = Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right;
		const bool bForward = Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right;
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		if (IsPortraitCanvas())
		{
			if (!bHorizontal)
			{
				const int32 Column[] = {0, 1, 3, 4, 2};
				int32 At = 0;
				for (int32 Place = 0; Place < 5; ++Place) { At = Column[Place] == SelectedIndex ? Place : At; }
				SelectedIndex = Column[(At + (bUp ? 4 : 1)) % 5];
			}
		}
		else if (bHorizontal && SelectedIndex != 2)
		{
			const int32 Across[] = {0, 1, 3};
			const int32 At = SelectedIndex >= 3 ? 2 : SelectedIndex;
			SelectedIndex = Across[(At + (bForward ? 1 : 2)) % 3];
		}
		else if (!bHorizontal)
		{
			SelectedIndex = SelectedIndex == 3 ? (bUp ? 2 : 4) : SelectedIndex == 4 ? (bUp ? 3 : 2) : SelectedIndex == 2 ? (bUp ? 0 : 0) : 2;
		}
	}
	else if (Screen == EChaosImpactScreen::VSSelect && Key != EKeys::Tab && Entries.Num() == 4)
	{
		// ローカル / 通信 / トーナメント across, the back button under them.
		const bool bHorizontal = Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right;
		const bool bForward = Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right;
		const int32 Across[] = {0, 1, 3};
		if (bHorizontal && SelectedIndex != 2)
		{
			const int32 At = SelectedIndex == 3 ? 2 : SelectedIndex;
			SelectedIndex = Across[(At + (bForward ? 1 : 2)) % 3];
		}
		else if (!bHorizontal)
		{
			SelectedIndex = SelectedIndex == 2 ? 0 : 2;
		}
	}
	else if ((Screen == EChaosImpactScreen::VSSelect || Screen == EChaosImpactScreen::SoloStageSelect
		|| Screen == EChaosImpactScreen::OnlinePrivate) && Key != EKeys::Tab)
	{
		// 左右でステージ1と2を行き来し、下入力で戻るボタンへ移動
		const bool bHorizontal = Key == EKeys::Left || Key == EKeys::Right
			|| Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right;
		SelectedIndex = bHorizontal
			? (SelectedIndex == 0 ? 1 : SelectedIndex == 1 ? 0 : 2)
			: (SelectedIndex == 2 ? 0 : 2);
	}
	else if (Screen == EChaosImpactScreen::MatchRules && !bModePicker && !bBallSwitch && Entries.Num() >= 7 && Key != EKeys::Tab)
	{
		// The rows (0 to 3, the fixed ones passed over) above; under them, left to right as drawn: 戻る (5), ボールスイッチ (6),
		// 決定 (4). Sideways along the bottom row; down from the rows to where the bottom row was left, up from it to the rows.
		const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
		const bool bSideways = bLeft || bRight;
		static const int32 Bottom[] = {5, 6, 4};
		const int32 BottomAt = SelectedIndex == 5 ? 0 : SelectedIndex == 6 ? 1 : SelectedIndex == 4 ? 2 : INDEX_NONE;
		// The rows top to bottom: 0 to 3, then 合体ボール (entry 7) where it is shown. From is a place in that order (-1: above
		// them all; Order.Num(): below).
		TArray<int32, TInlineAllocator<7>> Order = {0, 1, 2, 3};
		if (Entries.IsValidIndex(7))
		{
			Order.Add(7);
		}
		// (The BGM row and its 試聴, under it in the order.)
		if (Entries.IsValidIndex(9))
		{
			Order.Add(8);
			Order.Add(9);
		}
		const auto NextRow = [this, &Order](const int32 FromEntry, const int32 Step)
		{
			int32 From = FromEntry < 0 ? -1 : FromEntry >= 4 && FromEntry != 7 && FromEntry != 8 && FromEntry != 9 ? Order.Num() : Order.IndexOfByKey(FromEntry);
			for (int32 Tries = 0; Tries < Order.Num(); ++Tries)
			{
				From += Step;
				if (!Order.IsValidIndex(From))
				{
					return static_cast<int32>(INDEX_NONE);
				}
				if (!Entries[Order[From]].bDisabled)
				{
					return Order[From];
				}
			}
			return static_cast<int32>(INDEX_NONE);
		};
		if (BottomAt != INDEX_NONE)
		{
			if (bSideways)
			{
				SelectedIndex = Bottom[(BottomAt + (bRight ? 1 : 2)) % 3];
			}
			else
			{
				RulesBottomCursor = SelectedIndex;
				const int32 Row = bUp ? NextRow(4, -1) : NextRow(-1, 1);
				SelectedIndex = Row != INDEX_NONE ? Row : SelectedIndex;
			}
			if (SelectedIndex == 4 || SelectedIndex == 5 || SelectedIndex == 6)
			{
				RulesBottomCursor = SelectedIndex;
			}
		}
		else if (!bSideways)
		{
			const int32 Row = NextRow(SelectedIndex, bUp ? -1 : 1);
			const int32 Back = RulesBottomCursor == 5 || RulesBottomCursor == 6 ? RulesBottomCursor : 4;
			SelectedIndex = Row != INDEX_NONE ? Row : Back;
		}
	}
	else
	{
		SelectedIndex = (SelectedIndex + Entries.Num() + (bBack ? -1 : 1)) % Entries.Num();
		// The rules' greyed-out row (CPUの強さ with no CPUs) is passed over.
		if (Screen == EChaosImpactScreen::MatchRules && Entries[SelectedIndex].bDisabled)
		{
			SelectedIndex = (SelectedIndex + Entries.Num() + (bBack ? -1 : 1)) % Entries.Num();
		}
	}
	PressedIndex = INDEX_NONE;
	DisarmSelection();
}

bool UChaosImpactMenuWidget::IsResultsChoice(const int32 Index) const
{
	return Entries.IsValidIndex(Index) && Entries[Index].Detail != TEXT("row") && Entries[Index].Detail != TEXT("awards")
		&& Entries[Index].Detail != TEXT("stats");
}

void UChaosImpactMenuWidget::SwitchResultsTab(const int32 Tab)
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	UChaosImpactResultsView* Results = Controller ? Controller->GetResultsView() : nullptr;
	if (!Results || Results->GetPage() != 1 || (Tab != 0 && !UChaosImpactResultsView::bAwardsEnabled))
	{
		return;
	}
	Results->SetStatsTab(Tab);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiTab);
	BuildEntries();
	SelectBlend.Init(0.0f, Entries.Num());
	PressedIndex = INDEX_NONE;
	// On the awards the cursor is on the arrow back; back on the numbers, on the row it was on.
	SelectedIndex = 0;
	if (Tab == 0)
	{
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			if (Entries[Index].Detail == TEXT("row") && FCString::Atoi(*Entries[Index].Number) == ResultsRowCursor)
			{
				SelectedIndex = Index;
			}
		}
	}
}

void UChaosImpactMenuWidget::NavigateResults(const FKey Key)
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const UChaosImpactResultsView* Results = Controller ? Controller->GetResultsView() : nullptr;
	const bool bUp = Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up;
	const bool bDown = Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down;
	const bool bLeft = Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left;
	const bool bRight = Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right;
	TArray<int32> Rows;
	TArray<int32> Choices;
	int32 Arrow = INDEX_NONE;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Entries[Index].Detail == TEXT("row"))
		{
			Rows.Add(Index);
		}
		else if (IsResultsChoice(Index))
		{
			Choices.Add(Index);
		}
		else
		{
			Arrow = Index;
		}
	}
	const int32 Row = Rows.IndexOfByKey(SelectedIndex);
	const int32 Choice = Choices.IndexOfByKey(SelectedIndex);
	const bool bOnArrow = SelectedIndex == Arrow && Arrow != INDEX_NONE;
	const auto Sideways = [this, &Choices, Choice, bRight]()
	{
		if (!Choices.IsEmpty())
		{
			SelectedIndex = Choices[(FMath::Max(Choice, 0) + (bRight ? 1 : Choices.Num() - 1)) % Choices.Num()];
		}
	};
	if (!Results || Results->GetStatsTab() == 0)
	{
		// The numbers: up and down through the rows (and on down to the choices); right from a row goes to the awards.
		if (Row != INDEX_NONE)
		{
			if (bRight)
			{
				SwitchResultsTab(1);
			}
			else if (bUp && Row > 0)
			{
				SelectedIndex = Rows[Row - 1];
			}
			else if (bDown)
			{
				SelectedIndex = Row + 1 < Rows.Num() ? Rows[Row + 1] : Choices.IsEmpty() ? SelectedIndex : Choices[0];
			}
		}
		else if (bOnArrow)
		{
			if (bRight)
			{
				SwitchResultsTab(1);
			}
			else if (bLeft && Rows.IsValidIndex(ResultsRowCursor))
			{
				SelectedIndex = Rows[ResultsRowCursor];
			}
			else if (bDown && !Choices.IsEmpty())
			{
				SelectedIndex = Choices.Last();
			}
		}
		else if (bUp && !Rows.IsEmpty())
		{
			SelectedIndex = Rows[FMath::Clamp(ResultsRowCursor, 0, Rows.Num() - 1)];
		}
		else if (bLeft || bRight)
		{
			Sideways();
		}
	}
	else
	{
		// The awards: left goes back (from the arrow, or past the first choice).
		if (bOnArrow)
		{
			if (bLeft)
			{
				SwitchResultsTab(0);
			}
			else if (bDown && !Choices.IsEmpty())
			{
				SelectedIndex = Choices[0];
			}
		}
		else if (bUp && Arrow != INDEX_NONE)
		{
			SelectedIndex = Arrow;
		}
		else if (bLeft && Choice <= 0)
		{
			SwitchResultsTab(0);
		}
		else if (bLeft || bRight)
		{
			Sideways();
		}
	}
	if (Entries.IsValidIndex(SelectedIndex) && Entries[SelectedIndex].Detail == TEXT("row"))
	{
		ResultsRowCursor = FCString::Atoi(*Entries[SelectedIndex].Number);
	}
}

FString UChaosImpactMenuWidget::GetPauseContext() const
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const AChaosImpactGameState* Room = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	if (!Controller)
	{
		return FString();
	}
	if (Controller->IsOnlineRoom() && Room)
	{
		if (Room->Matchmade == EChaosImpactMatchmade::Duel)
		{
			return TEXT("ランダムマッチ  1v1");
		}
		if (Room->Matchmade == EChaosImpactMatchmade::Random)
		{
			return TEXT("ランダムマッチ  8人");
		}
		if (Room->IsMatchmade())
		{
			return TEXT("ランクマッチ");
		}
		const FString Name = Room->RoomName.IsEmpty() ? FString::Printf(TEXT("あいことば %s"), *Room->RoomPassword) : Room->RoomName;
		return FString::Printf(TEXT("%s  ・  %s"), Room->IsTournament() && Room->Tournament.IsLeague() ? TEXT("リーグ戦")
			: Room->bPublicTournament || Room->IsTournament() ? TEXT("トーナメント") : TEXT("合言葉マッチ"), *Name);
	}
	if (Controller->IsSearchingForRoom())
	{
		return TEXT("オンライン  ・  対戦相手をさがしています");
	}
	if (Controller->IsSoloWorldMap())
	{
		return TEXT("アドベンチャー  ・  ワールドマップ");
	}
	if (Controller->IsSoloMode())
	{
		return TEXT("アドベンチャー");
	}
	if (Controller->IsTrainingMode())
	{
		return TEXT("トレーニング");
	}
	return FString();
}

void UChaosImpactMenuWidget::GetPauseConfirmText(FString& OutQuestion, FString& OutNote) const
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const AChaosImpactGameState* Room = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	const bool bHost = Controller && Controller->IsOnlineRoomHost();
	OutNote.Reset();
	if (PauseConfirm == TEXT("leave"))
	{
		if (Room && Room->bPublicTournament)
		{
			OutQuestion = bHost ? TEXT("本当に大会を中止してもよろしいですか？") : TEXT("本当に大会から抜けてもよろしいですか？");
			OutNote = bHost ? TEXT("参加者全員が大会から抜けます") : Room->IsTournament() ? TEXT("このあとの試合はすべて不戦敗になります") : TEXT("");
		}
		else if (bHost && Room && !Room->IsMatchmade())
		{
			OutQuestion = TEXT("本当に部屋を解散してもよろしいですか？");
			OutNote = Room->IsTournament() ? TEXT("トーナメントは中止され、全員が部屋から抜けます") : TEXT("メンバー全員が部屋から抜けます");
		}
		else
		{
			OutQuestion = TEXT("本当に部屋から抜けてもよろしいですか？");
			OutNote = Room && Room->IsTournament() ? TEXT("このあとの試合はすべて不戦敗になります") : TEXT("");
		}
	}
	else if (PauseConfirm == TEXT("close_recruit"))
	{
		OutQuestion = TEXT("メンバーの募集を終了しますか？");
		OutNote = TEXT("このあとルールを決めます（募集はあとで再開できます）");
	}
	else if (PauseConfirm == TEXT("surrender"))
	{
		OutQuestion = TEXT("本当に降参しますか？");
		OutNote = Room && Room->IsDuel() ? TEXT("この試合は負けになります") : TEXT("この試合から抜けます");
	}
	else if (PauseConfirm == TEXT("stop_search"))
	{
		OutQuestion = TEXT("さがすのをやめますか？");
		OutNote = TEXT("オンラインメニューへ戻ります");
	}
	else if (PauseConfirm == TEXT("online_menu"))
	{
		OutQuestion = TEXT("オンラインメニューへ戻りますか？");
		OutNote = TEXT("さがすのをやめます");
	}
	else if (PauseConfirm == TEXT("goto_title"))
	{
		OutQuestion = TEXT("タイトル画面へ戻りますか？");
	}
	else if (PauseConfirm == TEXT("goto_mode"))
	{
		OutQuestion = TEXT("モード選択へ戻りますか？");
	}
}

namespace
{
	/** The 訓練場 invitation's card is laid out for 1600 x 900: kept in the middle of an upright screen too. */
	FVector2D InviteShift()
	{
		return (GMenuCanvas - FVector2D(1600.0, 900.0)) * 0.5;
	}
}

FBox2D UChaosImpactMenuWidget::DojoInviteButton(const int32 Index)
{
	const float Left = Index == 0 ? 470.0f : 820.0f;
	return FBox2D(FVector2D(Left, 730.0f) + InviteShift(), FVector2D(Left + 310.0f, 796.0f) + InviteShift());
}

void UChaosImpactMenuWidget::CloseDojoInvite(const bool bGo)
{
	bDojoInvite = false;
	ChaosImpactSfx::Play2D(this, bGo ? EChaosImpactSfx::UiConfirm : EChaosImpactSfx::UiBack);
	if (bGo)
	{
		if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			Controller->OpenDojo();
		}
	}
	else
	{
		// Left on the mode select, on 練習 (where 訓練場 is).
		SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([](const FMenuEntry& Entry) { return Entry.Detail == TEXT("practice"); }));
	}
}

bool UChaosImpactMenuWidget::HandleDojoInviteKey(const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	// (A press as it opens is not taken.)
	if (FPlatformTime::Seconds() - DojoInviteAt < 0.45)
	{
		return true;
	}
	// The menus' decide and back (a Switch's swapped only on a Switch controller, as the buttons drawn say).
	const FKey MenuKey = ChaosImpactSettings::ToMenuKey(Key, InKeyEvent.GetInputDeviceId().GetId());
	if (Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::A || Key == EKeys::D || Key == EKeys::Gamepad_DPad_Left
		|| Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Left || Key == EKeys::Gamepad_LeftStick_Right)
	{
		DojoInviteChoice = 1 - DojoInviteChoice;
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiSelect);
	}
	else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || MenuKey == EKeys::Gamepad_FaceButton_Bottom)
	{
		CloseDojoInvite(DojoInviteChoice == 0);
	}
	else if (Key == EKeys::Escape || Key == EKeys::BackSpace || MenuKey == EKeys::Gamepad_FaceButton_Right)
	{
		CloseDojoInvite(false);
	}
	return true;
}

void UChaosImpactMenuWidget::PaintDojoInvite(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	namespace CP = ChaosImpactPaint;
	const float In = EaseOut(Time / 0.35f);
	const FLinearColor Teal(0.08f, 0.86f, 0.78f, 1.0f);
	// The menu dimmed under it.
	CP::FPainter{Design, Elements, Layer, In}.Box(-400.0f, -300.0f, 2400.0f, 2400.0f, FLinearColor(0.0f, 0.005f, 0.02f, 0.72f));
	// The card, rising in a little.
	const float Rise = (1.0f - In) * 40.0f;
	const float CX = 400.0f + static_cast<float>(InviteShift().X);
	const float CY = 86.0f + static_cast<float>(InviteShift().Y) + Rise;
	const float CW = 800.0f;
	const float CH = 736.0f;
	const CP::FPainter Card{Design, Elements, Layer + 1, In};
	CP::RoundedBox(Card, CX + 10.0f, CY + 14.0f, CW, CH, 34.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
	CP::RoundedBox(Card, CX - 6.0f, CY - 6.0f, CW + 12.0f, CH + 12.0f, 38.0f, WithAlpha(Teal, 0.9f));
	CP::RoundedBox(CP::HudAbove(Card, 1), CX, CY, CW, CH, 32.0f, FLinearColor(0.035f, 0.06f, 0.13f, 0.98f));
	// Faint stripes across it, leaning.
	const CP::FPainter Stripes = CP::HudAbove(Card, 2);
	for (int32 Band = 0; Band < 9; ++Band)
	{
		const float X = CX + 40.0f + Band * 90.0f + FMath::Fmod(Time * 18.0f, 90.0f);
		if (X + 60.0f < CX + CW - 30.0f)
		{
			CP::HudPoly(Stripes, {FVector2D(X + 30.0f, CY + 20.0f), FVector2D(X + 60.0f, CY + 20.0f), FVector2D(X + 30.0f, CY + CH - 20.0f),
				FVector2D(X, CY + CH - 20.0f)}, CP::SolidFill(WithAlpha(Teal, 0.035f)), 1);
		}
	}
	// The ribbon across the top: the words, dark on white.
	const CP::FPainter Ribbon = CP::HudAbove(Card, 3);
	CP::HudPoly(Ribbon, {FVector2D(CX + 60.0f, CY + 26.0f), FVector2D(CX + CW - 60.0f, CY + 26.0f), FVector2D(CX + CW - 30.0f, CY + 70.0f),
		FVector2D(CX + CW - 60.0f, CY + 114.0f), FVector2D(CX + 60.0f, CY + 114.0f), FVector2D(CX + 30.0f, CY + 70.0f)},
		CP::MakeFill(Paper, FLinearColor(0.82f, 0.88f, 0.95f, 1.0f)), 4);
	CP::HudPoly(Ribbon, {FVector2D(CX + 30.0f, CY + 70.0f), FVector2D(CX + 60.0f, CY + 26.0f), FVector2D(CX + 74.0f, CY + 26.0f), FVector2D(CX + 44.0f, CY + 70.0f),
		FVector2D(CX + 74.0f, CY + 114.0f), FVector2D(CX + 60.0f, CY + 114.0f)}, CP::SolidFill(Teal), 1);
	CP::HudPoly(Ribbon, {FVector2D(CX + CW - 30.0f, CY + 70.0f), FVector2D(CX + CW - 60.0f, CY + 26.0f), FVector2D(CX + CW - 74.0f, CY + 26.0f),
		FVector2D(CX + CW - 44.0f, CY + 70.0f), FVector2D(CX + CW - 74.0f, CY + 114.0f), FVector2D(CX + CW - 60.0f, CY + 114.0f)}, CP::SolidFill(Teal), 1);
	const FString Head = TEXT("「訓練場」で あそんでみよう！");
	CP::HudAbove(Ribbon, 1).Text(Head, CX + CW * 0.5f, CY + 42.0f, CP::HudFit(Head, 36.0f, CW - 200.0f), CP::Navy, CP::ETextAlign::Center, TEXT("Black"));
	// The picture: the lessons' own clips, in a frame.
	const float VW = 620.0f;
	const float VH = VW * 9.0f / 16.0f;
	const float VX = CX + (CW - VW) * 0.5f;
	const float VY = CY + 140.0f;
	const CP::FPainter Frame = CP::HudAbove(Card, 3);
	CP::RoundedBox(Frame, VX - 8.0f, VY - 8.0f, VW + 16.0f, VH + 16.0f, 16.0f, WithAlpha(Teal, 0.95f));
	CP::RoundedBox(CP::HudAbove(Frame, 1), VX - 3.0f, VY - 3.0f, VW + 6.0f, VH + 6.0f, 12.0f, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
	if (DojoInviteMenu)
	{
		// (The list is laid out on the menu's 1600 x 900: drawn scaled into the frame, nothing of it outside.)
		const FGeometry Small = Design.MakeChild(FVector2f(1600.0f, 900.0f), FSlateLayoutTransform(VW / 1600.0f, FVector2f(VX, VY)));
		Elements.PushClip(FSlateClippingZone(Design.ToPaintGeometry(FVector2f(VW, VH), FSlateLayoutTransform(FVector2f(VX, VY)))));
		DojoInviteMenu->Paint(Small, Elements, Layer + 6);
		Elements.PopClip();
	}
	// What it is, and how far this player has come.
	const FString Line = TEXT("ルールと操作を、動画つきのレッスンで 学べる");
	const CP::FPainter Words = CP::HudAbove(Card, 4);
	Words.Text(Line, CX + CW * 0.5f, VY + VH + 22.0f, CP::HudFit(Line, 26.0f, CW - 80.0f), Paper, CP::ETextAlign::Center, TEXT("Black"));
	int32 Lessons = 0;
	int32 Cleared = 0;
	const TArray<FChaosImpactDojoCategory>& Groups = ChaosImpactDojo::GetCategories();
	for (int32 Group = 0; Group < Groups.Num(); ++Group)
	{
		Lessons += Groups[Group].Lessons.Num();
		Cleared += ChaosImpactDojo::CountCleared(Group);
	}
	const FString Progress = FString::Printf(TEXT("クリア %d / %d レッスン"), Cleared, Lessons);
	Words.Text(Progress, CX + CW * 0.5f, VY + VH + 64.0f, 17.0f, WithAlpha(Teal, 0.95f), CP::ETextAlign::Center, TEXT("Bold"));
	// The two choices.
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(GetOwningPlayer());
	const TCHAR* Labels[] = {TEXT("訓練場へ行く"), TEXT("あとで")};
	// (Played by touch: no keys on them, they are tapped.)
	const bool bKeyless = IsPhoneLayout() && !ChaosImpactHints::IsPad(Device);
	const FString Keys[] = {bKeyless ? FString() : ChaosImpactHints::Confirm(Device), bKeyless ? FString() : ChaosImpactHints::Back(Device)};
	const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * 5.0f);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FBox2D Box = DojoInviteButton(Index);
		const bool bOn = Index == DojoInviteChoice;
		const float BX = static_cast<float>(Box.Min.X);
		const float BY = static_cast<float>(Box.Min.Y) + Rise - (bOn ? 3.0f : 0.0f);
		const float BW = static_cast<float>(Box.GetSize().X);
		const float BH = static_cast<float>(Box.GetSize().Y);
		const CP::FPainter Button = CP::HudAbove(Card, 5);
		if (bOn)
		{
			CP::RoundedBox(Button, BX - 6.0f - 4.0f * Pulse, BY - 6.0f - 4.0f * Pulse, BW + 12.0f + 8.0f * Pulse, BH + 12.0f + 8.0f * Pulse, BH * 0.5f + 8.0f,
				WithAlpha(Teal, 0.3f + 0.2f * Pulse));
		}
		CP::RoundedBox(CP::HudAbove(Button, 1), BX, BY + 5.0f, BW, BH, BH * 0.5f, WithAlpha(CP::Navy, 0.8f));
		CP::RoundedBox(CP::HudAbove(Button, 2), BX, BY, BW, BH, BH * 0.5f, bOn ? (Index == 0 ? Teal : Paper) : FLinearColor(0.08f, 0.12f, 0.22f, 1.0f));
		const FLinearColor Ink2 = bOn ? CP::Navy : Paper;
		if (Keys[Index].IsEmpty())
		{
			const float LabelSize = CP::HudFit(Labels[Index], 26.0f, BW - 40.0f);
			CP::HudAbove(Button, 4).Text(Labels[Index], BX + BW * 0.5f, BY + (BH - LabelSize * 1.38f) * 0.5f, LabelSize, Ink2, CP::ETextAlign::Center, TEXT("Black"));
			continue;
		}
		const float KeyW = CP::HudMeasure(Keys[Index], 15.0f) + 18.0f;
		const float LabelSize = CP::HudFit(Labels[Index], 24.0f, BW - KeyW - 60.0f);
		const float LabelW = CP::HudMeasure(Labels[Index], LabelSize);
		const float StartX = BX + (BW - KeyW - 12.0f - LabelW) * 0.5f;
		CP::RoundedBox(CP::HudAbove(Button, 3), StartX, BY + (BH - 26.0f) * 0.5f, KeyW, 26.0f, 7.0f, bOn ? WithAlpha(CP::Navy, 0.85f) : FMath::Lerp(CP::Navy, Ice, 0.45f));
		CP::HudAbove(Button, 4).Text(Keys[Index], StartX + KeyW * 0.5f, BY + (BH - 15.0f * 1.38f) * 0.5f, 15.0f, Paper, CP::ETextAlign::Center, TEXT("Black"));
		CP::HudAbove(Button, 4).Text(Labels[Index], StartX + KeyW + 12.0f, BY + (BH - LabelSize * 1.38f) * 0.5f, LabelSize, Ink2, CP::ETextAlign::Left, TEXT("Black"));
	}
}

bool UChaosImpactMenuWidget::CloseBallSwitchIfAnyOn()
{
	// Not with every ball switched off: told so (the note flashes) and kept open.
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	if (Controller && ChaosImpactBallSwitch::IsNoneOn(Controller->GetPendingMatchRules()))
	{
		BallSwitchDeniedAt = FPlatformTime::Seconds();
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		return false;
	}
	OpenBallSwitch(false);
	return true;
}

void UChaosImpactMenuWidget::OpenBallSwitch(const bool bOpen)
{
	bBallSwitch = bOpen;
	BallSwitchAt = FPlatformTime::Seconds();
	RefreshEntries();
	SelectedIndex = bOpen ? FMath::Clamp(LastBallSwitchTile, 0, Entries.Num() - 1) : 6;
	if (!bOpen)
	{
		RulesBottomCursor = 6;
	}
	ChaosImpactSfx::Play2D(this, bOpen ? EChaosImpactSfx::UiOpen : EChaosImpactSfx::UiBack);
}

void UChaosImpactMenuWidget::OpenModePicker(const bool bOpen)
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	bModePicker = bOpen;
	ModePickerAt = FPlatformTime::Seconds();
	RefreshEntries();
	if (bOpen)
	{
		// The cursor starts on the kind chosen now.
		const FString Current = FString::FromInt(Controller ? Controller->GetMatchModeChoice() : 0);
		SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([&Current](const FMenuEntry& Entry) { return Entry.Number == Current; }));
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiOpen);
	}
	else
	{
		SelectedIndex = 1;
	}
}

void UChaosImpactMenuWidget::DisarmSelection()
{
	if (ArmedIndex != INDEX_NONE && ArmedIndex != SelectedIndex)
	{
		ArmedIndex = INDEX_NONE;
		BuildEntries();
	}
}

void UChaosImpactMenuWidget::ConfirmSelection()
{
	AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	if (!Controller || !Entries.IsValidIndex(SelectedIndex))
	{
		return;
	}
	// モード選択's スマホをつなぐ panel: 決定 is its とじる.
	if (Screen == EChaosImpactScreen::ModeSelect && bPhonePanel)
	{
		SetPhonePanel(false);
		return;
	}
	// The title still arriving: a press skips to its end (and does not go on yet).
	if (Screen == EChaosImpactScreen::Title && AnimationSeconds < ChaosImpactTitleIntro::SettledAt)
	{
		ScreenStartedAt = FPlatformTime::Seconds() - ChaosImpactTitleIntro::SettledAt;
		AnimationSeconds = ChaosImpactTitleIntro::SettledAt;
		TitleSoundsAt = ChaosImpactTitleIntro::SettledAt;
		if (AChaosImpactTitleDemo* Demo = Controller->GetTitleDemo())
		{
			Demo->SkipIntro();
		}
		return;
	}
	if (Screen == EChaosImpactScreen::ReplayList)
	{
		// (Its own sound for each: choosing, playing, saving, asking, deleting.)
		ConfirmReplayList();
		return;
	}
	ChaosImpactSfx::Play2D(this, Entries[SelectedIndex].bDisabled ? EChaosImpactSfx::UiDeny
		: Screen == EChaosImpactScreen::Title ? EChaosImpactSfx::UiStart : EChaosImpactSfx::UiConfirm);
	switch (Screen)
	{
	case EChaosImpactScreen::Title:
		Controller->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
		break;
	case EChaosImpactScreen::ModeSelect:
	{
		const FString Kind = Entries[SelectedIndex].Detail;
		if (Kind == TEXT("adventure"))
		{
			// アドベンチャー (ソロ) starts from its own title (the file select).
			Controller->OpenSoloFromMenu();
		}
		else if (Kind == TEXT("vs")) { Controller->ShowMenuScreen(EChaosImpactScreen::VSSelect); }
		else if (Kind == TEXT("practice")) { Controller->ShowMenuScreen(EChaosImpactScreen::PracticeSelect); }
		else if (Kind == TEXT("myroom")) { Controller->ShowMenuScreen(EChaosImpactScreen::MyRoom); }
		else if (Kind == TEXT("settingsbar")) { Controller->OpenSettings(); }
		else if (Kind == TEXT("phone")) { SetPhonePanel(true); }
		else if (Kind == TEXT("quit"))
		{
			// ゲーム終了: once more within a few seconds to really quit.
			if (IsQuitArmed())
			{
				UKismetSystemLibrary::QuitGame(this, Controller, EQuitPreference::Quit, false);
			}
			else
			{
				QuitArmedAt = FPlatformTime::Seconds();
			}
		}
		else { Controller->ShowMenuScreen(EChaosImpactScreen::Title); }
		break;
	}
	case EChaosImpactScreen::MovieRoom:
	{
		const FString Kind = Entries[SelectedIndex].Detail;
		if (Kind.StartsWith(TEXT("movie_")))
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				Controller->OpenMovie(FCString::Atoi(*Kind.RightChop(6)));
			}
		}
		else
		{
			GoBack();
		}
		break;
	}
	case EChaosImpactScreen::MemberCards:
	{
		const FString Kind = Entries[SelectedIndex].Detail;
		if (Kind == TEXT("mc_prev")) { StepMemberCard(-1); }
		else if (Kind == TEXT("mc_next")) { StepMemberCard(1); }
		else { Controller->CloseMemberCards(); }
		break;
	}
	case EChaosImpactScreen::PracticeSelect:
	{
		const FString Kind = Entries[SelectedIndex].Detail;
		if (Kind == TEXT("training")) { Controller->BeginTrainingSetup(); }
		else if (Kind == TEXT("dojo")) { Controller->OpenDojo(); }
		else { GoBack(); }
		break;
	}
	case EChaosImpactScreen::MyRoom:
	{
		const FString Kind = Entries[SelectedIndex].Detail;
		MyRoomReturnTile = SelectedIndex;
		if (Kind == TEXT("colour")) { Controller->OpenColourEdit(EChaosImpactScreen::MyRoom); }
		else if (Kind == TEXT("movie")) { Controller->ShowMenuScreen(EChaosImpactScreen::MovieRoom); }
		else if (Kind == TEXT("mychara")) { Controller->ShowMenuScreen(EChaosImpactScreen::MyCharaMaker); }
		else if (Kind == TEXT("profile") || Kind == TEXT("trophy") || Kind == TEXT("dex") || Kind == TEXT("mastery") || Kind == TEXT("shop"))
		{
			using ETab = UChaosImpactCollectionBoard::ETab;
			PendingCollectionTab = static_cast<int32>(Kind == TEXT("profile") ? ETab::Profile : Kind == TEXT("trophy") ? ETab::Achievements
				: Kind == TEXT("dex") ? ETab::CharacterDex : Kind == TEXT("shop") ? ETab::Shop : ETab::Mastery);
			CollectionReturnScreen = EChaosImpactScreen::MyRoom;
			Controller->ShowMenuScreen(EChaosImpactScreen::Collection);
		}
		else { GoBack(); }
		break;
	}

	case EChaosImpactScreen::SoloStageSelect:
		if (SelectedIndex == 0)
		{
			Controller->OpenSoloLevel(1); // ステージ 1 開始
		}
		else if (SelectedIndex == 1)
		{
			Controller->OpenSoloLevel(2); // ステージ 2 開始
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::TrainingSetup:
		if (Entries[SelectedIndex].Detail == TEXT("spectate"))
		{
			Controller->BeginLocalSpectate();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("play"))
		{
			Controller->PrepareTrainingControllerAssignment(1);
		}
		else if (SelectedIndex >= 0 && SelectedIndex < 4 && Entries[SelectedIndex].Detail != TEXT("back"))
		{
			Controller->PrepareTrainingControllerAssignment(SelectedIndex + 1);
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::VSSelect:
		if (SelectedIndex == 0) { Controller->BeginVersusLocal(); }
		else if (SelectedIndex == 1) { Controller->BeginVersusOnline(); }
		else if (SelectedIndex == 3) { Controller->BeginLocalTourney(); }
		else if (SelectedIndex == 4) { Controller->ShowMenuScreen(EChaosImpactScreen::ReplayList); }
		else { GoBack(); }
		break;
	case EChaosImpactScreen::OnlinePlayers:
		if (SelectedIndex == 0 || SelectedIndex == 1)
		{
			Controller->PrepareTrainingControllerAssignment(SelectedIndex + 1);
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::OnlineConnecting:
		if (!Controller->IsCheckingOnlineConnection() && SelectedIndex == 0) { Controller->BeginVersusOnline(); }
		else { Controller->CancelOnlineConnection(); }
		break;
	case EChaosImpactScreen::ControllerAssignment:
		if (Entries.IsValidIndex(SelectedIndex) && Entries[SelectedIndex].Detail == TEXT("phone"))
		{
			SetPhonePanel(true);
		}
		else if (Entries.IsValidIndex(SelectedIndex) && Entries[SelectedIndex].Detail == TEXT("phone_close"))
		{
			SetPhonePanel(false);
		}
		else if (SelectedIndex == 0)
		{
			Controller->ConfirmControllerAssignments();
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::SoloReady:
		if (SelectedIndex == 1) { Controller->BeginTrainingSetup(); }
		else { Controller->ShowMenuScreen(EChaosImpactScreen::ModeSelect); }
		break;
	case EChaosImpactScreen::MultiReady:
		if (Entries[SelectedIndex].bDisabled)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		}
		else if (SelectedIndex == 0 || SelectedIndex == 1)
		{
			Controller->BeginMatchQueue(SelectedIndex == 0 ? EChaosImpactQueueMode::Random : EChaosImpactQueueMode::Duel);
		}
		else if (SelectedIndex == 2)
		{
			Controller->OpenOnlinePrivate();
		}
		else if (SelectedIndex == 3)
		{
			Controller->OpenOnlineRecord();
		}
		else if (SelectedIndex == 4)
		{
			Controller->BeginOnlineRename();
		}
		else if (SelectedIndex == 6)
		{
			Controller->OpenTourneyList();
		}
		else if (SelectedIndex == 7)
		{
			Controller->OpenColourEdit(EChaosImpactScreen::MultiReady);
		}
		else if (SelectedIndex == 9)
		{
			Controller->OpenGallery();
		}
		else if (SelectedIndex == 10)
		{
			Controller->OpenOnlineRanking();
		}
		else if (SelectedIndex == 11)
		{
			// The プロフィールカード's page, back to here after.
			PendingCollectionTab = static_cast<int32>(UChaosImpactCollectionBoard::ETab::Profile);
			CollectionReturnScreen = EChaosImpactScreen::MultiReady;
			Controller->ShowMenuScreen(EChaosImpactScreen::Collection);
		}
		else if (SelectedIndex == 8)
		{
			Controller->OpenLineCheck();
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::TourneyList:
		if (Entries[SelectedIndex].bDisabled)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("create"))
		{
			Controller->OpenTourneyCreate();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("refresh"))
		{
			Controller->RefreshTourneyList();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("back"))
		{
			GoBack();
		}
		else if (TourneyRowListing.IsValidIndex(SelectedIndex))
		{
			Controller->JoinRoomListing(TourneyRowListing[SelectedIndex]);
		}
		break;
	case EChaosImpactScreen::TourneyCreate:
		if (SelectedIndex == 0)
		{
			Controller->EditTourneyTitle();
		}
		else if (SelectedIndex >= 1 && SelectedIndex <= 5)
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				Controller->AdjustTourneySetting(SelectedIndex, 1);
				BuildEntries();
			}
		}
		else if (Entries[SelectedIndex].Detail == TEXT("create"))
		{
			Controller->CreatePublicTourney();
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::OnlinePrivate:
		if (SelectedIndex == 0 || SelectedIndex == 1)
		{
			Controller->BeginOnlineFlow(SelectedIndex == 0);
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::OnlineRecord:
		if (SelectedIndex == 1 || SelectedIndex == 2)
		{
			Controller->OpenOnlineHistory(SelectedIndex == 1);
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::LineCheck:
		if (Entries[SelectedIndex].Detail == TEXT("again"))
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				if (UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this))
				{
					Sessions->StartLineCheck();
				}
				RefreshEntries();
			}
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::DuelFound:
		if (Entries.IsValidIndex(SelectedIndex) && !Entries[SelectedIndex].bDisabled)
		{
			Controller->AnswerDuelOffer(Entries[SelectedIndex].Detail == TEXT("accept"));
		}
		break;
	case EChaosImpactScreen::OnlineName:
		if (SelectedIndex == 0) { SubmitName(); } else { GoBack(); }
		break;
	case EChaosImpactScreen::OnlinePassword:
		if (SelectedIndex == 0) { SubmitPassword(); } else { GoBack(); }
		break;
	case EChaosImpactScreen::OnlineRoomName:
		if (SelectedIndex == 0) { SubmitRoomNameEntry(); } else { GoBack(); }
		break;
	case EChaosImpactScreen::RoomList:
		if (Entries[SelectedIndex].Detail == TEXT("refresh"))
		{
			Controller->RefreshRoomList();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("back"))
		{
			GoBack();
		}
		else if (!Entries[SelectedIndex].bDisabled)
		{
			Controller->JoinRoomListing(SelectedIndex);
		}
		break;
	case EChaosImpactScreen::OnlineStatus:
		Controller->CancelOnlineStatus();
		break;
	case EChaosImpactScreen::MatchRules:
		if (bBallSwitch)
		{
			const FString Choice = Entries[SelectedIndex].Detail;
			if (Choice == TEXT("ball"))
			{
				const EChaosImpactBallType Kind = static_cast<EChaosImpactBallType>(FCString::Atoi(*Entries[SelectedIndex].Number));
				const bool bOn = ChaosImpactBallSwitch::IsOn(Controller->GetPendingMatchRules(), Kind);
				Controller->SetBallSwitchOn(Kind, !bOn);
				ChaosImpactSfx::Play2D(this, bOn ? EChaosImpactSfx::UiBack : EChaosImpactSfx::UiConfirm);
				BuildEntries();
			}
			else if (Choice == TEXT("all_off"))
			{
				Controller->SetAllBallsOff();
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiBack);
				BuildEntries();
			}
			else if (Choice == TEXT("all_on"))
			{
				Controller->SetAllBallsOn();
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiConfirm);
				BuildEntries();
			}
			else
			{
				CloseBallSwitchIfAnyOn();
			}
			break;
		}
		if (bModePicker)
		{
			if (Entries[SelectedIndex].Detail == TEXT("mode"))
			{
				if (Entries[SelectedIndex].bDisabled)
				{
					ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
					break;
				}
				Controller->SetMatchModeChoice(FCString::Atoi(*Entries[SelectedIndex].Number));
			}
			OpenModePicker(false);
		}
		else if (SelectedIndex == 1)
		{
			// The kind of match: every one listed to pick from.
			OpenModePicker(true);
		}
		else if (SelectedIndex <= 3 || SelectedIndex == 7 || SelectedIndex == 8)
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				Controller->AdjustMatchRule(SelectedIndex == 7 ? 4 : SelectedIndex == 8 ? 5 : SelectedIndex, 1);
				BuildEntries();
			}
		}
		else if (SelectedIndex == 9)
		{
			// 試聴: the song shown plays (ランダム: one of them, a different one each time), or stops.
			const int32 Chosen = Controller->GetPendingMatchRules().BattleSong;
			if (UChaosImpactMusic::GetBattlePreview(Controller) >= 0)
			{
				UChaosImpactMusic::SetBattlePreview(Controller, INDEX_NONE);
			}
			else
			{
				UChaosImpactMusic::SetBattlePreview(Controller, Chosen >= 0 ? Chosen : UChaosImpactMusic::PickNextBattleSong());
			}
			BuildEntries();
		}
		else if (SelectedIndex == 4)
		{
			UChaosImpactMusic::SetBattlePreview(Controller, INDEX_NONE);
			Controller->OpenStageSelect();
		}
		else if (SelectedIndex == 6)
		{
			OpenBallSwitch(true);
		}
		else
		{
			GoBack();
		}
		break;
	case EChaosImpactScreen::StageSelect:
	{
		const int32 Stages = Controller->GetStageCardCount();
		if (SelectedIndex < Stages)
		{
			if (bPointerConfirm && !bStagePressOnPreview)
			{
				// A tap on another card shows it large; one more (or このステージで決定) chooses it.
				StagePreview = SelectedIndex;
				StagePreviewAt = FPlatformTime::Seconds();
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiSelect);
				break;
			}
			Controller->ChooseStage(SelectedIndex);
		}
		else if (SelectedIndex == Stages + 1)
		{
			Controller->ChooseStage(FMath::Clamp(StagePreview, 0, Stages - 1));
		}
		else
		{
			GoBack();
		}
		break;
	}
	case EChaosImpactScreen::TeamSelect:
		if (SelectedIndex == 0)
		{
			Controller->RequestStartTeamMatch();
		}
		else if (SelectedIndex == 1)
		{
			Controller->OpenMatchRules(EChaosImpactScreen::Playing);
		}
		break;
	case EChaosImpactScreen::MatchEnd:
	{
		const FString Choice = Entries[SelectedIndex].Detail;
		if (Choice == TEXT("row"))
		{
			// Only this person's line in the graph (again: everyone's).
			ResultsRowCursor = FCString::Atoi(*Entries[SelectedIndex].Number);
			if (UChaosImpactResultsView* Results = Controller->GetResultsView())
			{
				Results->ToggleGraphFocus(ResultsRowCursor);
			}
		}
		else if (Choice == TEXT("awards") || Choice == TEXT("stats"))
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				SwitchResultsTab(Choice == TEXT("awards") ? 1 : 0);
			}
		}
		else if (Choice == TEXT("lobby"))
		{
			Controller->ReturnToLobbyFromResults();
		}
		else if (Choice == TEXT("rematch_vote"))
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				Controller->RequestRematch();
			}
		}
		else if (Choice == TEXT("search_again") || Choice == TEXT("online_menu"))
		{
			if (!Entries[SelectedIndex].bDisabled)
			{
				Controller->LeaveMatchmadeResults(Choice == TEXT("search_again"));
			}
		}
		else if (Choice == TEXT("rematch"))
		{
			Controller->RetryVersusMatch();
		}
		else if (Choice == TEXT("replay_save"))
		{
			if (UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(this); Replays && !Entries[SelectedIndex].bDisabled)
			{
				const bool bSaved = Replays->SaveLast() == UChaosImpactReplaySubsystem::ESaveResult::Saved;
				ChaosImpactSfx::Play2D(this, bSaved ? EChaosImpactSfx::UiReady : EChaosImpactSfx::UiDeny);
				const int32 Keep = SelectedIndex;
				BuildEntries();
				SelectedIndex = FMath::Clamp(Keep, 0, FMath::Max(Entries.Num() - 1, 0));
			}
		}
		else if (Choice == TEXT("rules"))
		{
			Controller->OpenMatchRules(EChaosImpactScreen::MatchEnd);
		}
		else
		{
			Controller->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
		}
		break;
	}
	case EChaosImpactScreen::Pause:
		// Gameplay keeps running behind the online pause menu, so a throw click or dash press
		// right as it opens must not activate anything.
		if ((Controller->IsOnlineRoom() || Controller->IsSearchingForRoom())
			&& FPlatformTime::Seconds() - ScreenStartedAt < 0.25)
		{
			break;
		}
		if (Entries[SelectedIndex].Detail == TEXT("confirm_no"))
		{
			// Not after all: back to the menu, on the choice that was asked about.
			const FString Asked = PauseConfirm;
			PauseConfirm.Reset();
			BuildEntries();
			SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([&Asked](const FMenuEntry& Entry) { return Entry.Detail == Asked; }));
			break;
		}
		if (Entries[SelectedIndex].Detail == TEXT("confirm_yes"))
		{
			// Yes: what was asked about goes ahead (below, as if chosen).
			const FString Asked = PauseConfirm;
			PauseConfirm.Reset();
			BuildEntries();
			const int32 Asking = Entries.IndexOfByPredicate([&Asked](const FMenuEntry& Entry) { return Entry.Detail == Asked; });
			if (Asking == INDEX_NONE)
			{
				break;
			}
			SelectedIndex = Asking;
		}
		else
		{
			// Leaving the room, giving the match up, stopping the search, or (online) heading for the title: asked first.
			const FString Choice = Entries[SelectedIndex].Detail;
			const bool bOnline = Controller->IsOnlineRoom() || Controller->IsSearchingForRoom()
				|| Controller->GetPlayFlow() == EChaosImpactPlayFlow::VersusOnline;
			// (Ending the room's recruitment too: the list moves under the cursor as members come and go.)
			if (Choice == TEXT("leave") || Choice == TEXT("surrender") || Choice == TEXT("stop_search") || Choice == TEXT("close_recruit")
				|| (Choice == TEXT("online_menu") && Controller->IsSearchingForRoom())
				|| (bOnline && (Choice == TEXT("goto_title") || Choice == TEXT("goto_mode"))))
			{
				PauseConfirm = Choice;
				PauseConfirmAt = FPlatformTime::Seconds();
				BuildEntries();
				SelectedIndex = 0;
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiOpen);
				break;
			}
		}
		if (Controller->HandleWorldMapPauseChoice(Entries[SelectedIndex].Detail))
		{
			break;
		}
		if (Entries[SelectedIndex].Detail == TEXT("solo_retry"))
		{
			Controller->RetrySoloLevel();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("solo_stage_select"))
		{
			Controller->ShowMenuScreen(EChaosImpactScreen::SoloStageSelect);
		}
		if (Entries[SelectedIndex].Detail == TEXT("settings"))
		{
			Controller->OpenSettings();
			break;
		}
		else if (Entries[SelectedIndex].Detail == TEXT("resume"))
		{
			Controller->ResumeGameplay();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("start_match"))
		{
			Controller->OpenMatchRules(EChaosImpactScreen::Playing);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("close_recruit"))
		{
			Controller->CloseRecruitment();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("reopen_recruit"))
		{
			Controller->ReopenRecruitment();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("rename_room"))
		{
			Controller->BeginRoomRename();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("change_character"))
		{
			Controller->BeginRoomCharacterChange();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("change_name"))
		{
			Controller->BeginRoomPlayerRename();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("member_cards"))
		{
			Controller->OpenMemberCards(true);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("leave"))
		{
			Controller->LeaveOnlineRoom();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("surrender"))
		{
			Controller->Surrender();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("colour_edit"))
		{
			Controller->OpenColourEdit(EChaosImpactScreen::Pause);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("online_menu"))
		{
			Controller->StopRoomSearch();
			Controller->ShowMenuScreen(EChaosImpactScreen::MultiReady);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("stop_search"))
		{
			// (Back to the online menu: the training under the search was only somewhere to wait.)
			Controller->StopRoomSearch();
			Controller->ShowMenuScreen(EChaosImpactScreen::MultiReady);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("training_settings"))
		{
			Controller->ResumeGameplay();
			Controller->ToggleTrainingOverlay();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("training_retry"))
		{
			Controller->RetryTraining();
		}
		else if (Entries[SelectedIndex].Detail == TEXT("goto_mode") || Entries[SelectedIndex].Detail == TEXT("goto_title"))
		{
			Controller->ShowMenuScreen(Entries[SelectedIndex].Detail == TEXT("goto_mode")
				? EChaosImpactScreen::ModeSelect : EChaosImpactScreen::Title);
		}
		else if (Entries[SelectedIndex].Detail == TEXT("dojo_retry") || Entries[SelectedIndex].Detail == TEXT("dojo_list"))
		{
			if (AChaosImpactDojo* Dojo = AChaosImpactDojo::Find(Controller->GetWorld()))
			{
				if (Entries[SelectedIndex].Detail == TEXT("dojo_retry"))
				{
					Controller->ResumeGameplay();
					Dojo->RetryLesson();
				}
				else
				{
					Dojo->ReturnToList();
				}
			}
		}
		break;
	case EChaosImpactScreen::TrainingSettings:
		if (SelectedIndex == 0)
		{
			Controller->CycleTrainingPlayerCount();
			BuildEntries();
		}
		else if (SelectedIndex == 1)
		{
			Controller->ToggleTrainingTargets();
			BuildEntries();
		}
		else if (SelectedIndex == 2)
		{
			Controller->ToggleTrainingCPU();
			BuildEntries();
		}
		else if (SelectedIndex == 3)
		{
			Controller->ApplyTrainingSettings();
		}
		else
		{
			Controller->ShowMenuScreen(EChaosImpactScreen::Pause);
		}
		break;
	case EChaosImpactScreen::TrainingOverlay:
		if (bTrainingTeamsOpen)
		{
			if (SelectedIndex == 0) { Controller->ToggleTrainingTeams(); }
			else if (SelectedIndex >= 1 && SelectedIndex <= 8)
			{ Controller->CycleTrainingTeam(SelectedIndex >= 5,(SelectedIndex-1)%4); }
			else { bTrainingTeamsOpen = false; SelectedIndex = 6; }
			BuildEntries(); break;
		}
		if (bTrainingBallPickerOpen)
		{
			if (SelectedIndex < ChaosImpactBallTypes::SharedCount) { Controller->SetTrainingSummonBallType(ChaosImpactBallTypes::FromIndex(SelectedIndex)); }
			CloseTrainingBallPicker(); break;
		}
		if (SelectedIndex == 0)
		{
			Controller->CycleTrainingPlayerCount();
			BuildEntries();
		}
		else if (SelectedIndex == 1)
		{
			Controller->ToggleTrainingTargets();
			BuildEntries();
		}
		else if (SelectedIndex == 2)
		{
			Controller->ToggleTrainingCPU();
			BuildEntries();
		}
		else if (SelectedIndex == 3)
		{
			OpenTrainingBallPicker();
		}
		else if (SelectedIndex == 4)
		{
			Controller->SummonTrainingBall();
		}
		else if (SelectedIndex == 5)
		{
			Controller->ToggleTrainingShoulderCamera();
			BuildEntries();
		}
		else if (SelectedIndex == 6)
		{
			bTrainingTeamsOpen = true; SelectedIndex = 0; BuildEntries();
		}
		else if (SelectedIndex == 7)
		{
			Controller->RetryTraining();
		}
		else
		{
			Controller->CloseTrainingOverlay();
		}
		break;
	default:
		break;
	}
}

void UChaosImpactMenuWidget::GoBack()
{
	// モード選択's スマホをつなぐ panel: もどる closes it (and stays on the mode menu).
	if (Screen == EChaosImpactScreen::ModeSelect && bPhonePanel)
	{
		SetPhonePanel(false);
		return;
	}
	// A back pressed on the screen before this one (closing it) can arrive here too, through the other way keys come
	// in: it must not go back a second time (the settings to the mode select, then on to the title).
	if (FPlatformTime::Seconds() - ScreenStartedAt < 0.2)
	{
		return;
	}
	// The same for a back that closes something within the screen (a list in the rules, the training menu's pickers),
	// where the screen itself does not change: the next back waits a moment, so one press never goes two steps.
	if (FPlatformTime::Seconds() - LastBackAt < 0.2)
	{
		return;
	}
	LastBackAt = FPlatformTime::Seconds();
	UE_LOG(LogChaosImpact, Verbose, TEXT("Menu back on screen %d"), static_cast<int32>(Screen));
	// A 1v1 found is answered with its own buttons only (a stray back must not end the search).
	if (Screen == EChaosImpactScreen::DuelFound)
	{
		return;
	}
	if (Screen == EChaosImpactScreen::TrainingOverlay && bTrainingTeamsOpen)
	{ bTrainingTeamsOpen = false; SelectedIndex = 6; BuildEntries(); ChaosImpactSfx::Play2D(this,EChaosImpactSfx::UiBack); return; }
	if (Screen == EChaosImpactScreen::TrainingOverlay && bTrainingBallPickerOpen)
	{ CloseTrainingBallPicker(); ChaosImpactSfx::Play2D(this,EChaosImpactSfx::UiBack); return; }
	if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
	{
		if (Screen != EChaosImpactScreen::Title)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiBack);
		}
		switch (Screen)
		{
		case EChaosImpactScreen::MemberCards:
			Controller->CloseMemberCards();
			break;
		case EChaosImpactScreen::MovieRoom:
			Controller->ShowMenuScreen(EChaosImpactScreen::MyRoom);
			break;
		case EChaosImpactScreen::ReplayList:
			if (bReplayConfirm)
			{
				// (削除's question: back is やめる.)
				bReplayConfirm = false;
				RefreshEntries();
				SelectedIndex = FMath::Max(0, ReplayEntryOf(TEXT("rp_side")));
				break;
			}
			Controller->ShowMenuScreen(EChaosImpactScreen::VSSelect);
			break;
		case EChaosImpactScreen::Pause:
			if (!PauseConfirm.IsEmpty())
			{
				const FString Asked = PauseConfirm;
				PauseConfirm.Reset();
				BuildEntries();
				SelectedIndex = FMath::Max(0, Entries.IndexOfByPredicate([&Asked](const FMenuEntry& Entry) { return Entry.Detail == Asked; }));
				break;
			}
			Controller->ResumeGameplay();
			break;
		case EChaosImpactScreen::TrainingSettings:
			Controller->ShowMenuScreen(EChaosImpactScreen::Pause);
			break;
		case EChaosImpactScreen::Settings:
			Controller->CloseSettings();
			break;
		case EChaosImpactScreen::TrainingOverlay:
			Controller->CloseTrainingOverlay();
			break;
		case EChaosImpactScreen::ModeSelect:
			Controller->ShowMenuScreen(EChaosImpactScreen::Title);
			break;
		case EChaosImpactScreen::SoloStageSelect:
			Controller->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
			break;
		case EChaosImpactScreen::SoloReady:
		case EChaosImpactScreen::VSSelect:
		case EChaosImpactScreen::PracticeSelect:
		case EChaosImpactScreen::MyRoom:
			Controller->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
			break;
		case EChaosImpactScreen::Collection:
			Controller->ShowMenuScreen(CollectionReturnScreen);
			break;
		case EChaosImpactScreen::TrainingSetup:
			Controller->ShowMenuScreen(Controller->GetPlayFlow() == EChaosImpactPlayFlow::VersusLocal
				? EChaosImpactScreen::VSSelect : EChaosImpactScreen::PracticeSelect);
			break;
		case EChaosImpactScreen::OnlinePlayers:
			Controller->ShowMenuScreen(EChaosImpactScreen::VSSelect);
			break;
		case EChaosImpactScreen::OnlineConnecting:
			Controller->CancelOnlineConnection();
			break;
		case EChaosImpactScreen::MultiReady:
			Controller->ShowMenuScreen(EChaosImpactScreen::OnlinePlayers);
			break;
		case EChaosImpactScreen::ControllerAssignment:
			if (bPhonePanel)
			{
				SetPhonePanel(false);
				break;
			}
			Controller->ShowMenuScreen(Controller->GetControllerAssignmentReturnScreen());
			break;
		case EChaosImpactScreen::OnlineName:
			if (Controller->IsRenamingPlayer())
			{
				Controller->CancelRoomPlayerRename();
			}
			else
			{
				Controller->ShowMenuScreen(EChaosImpactScreen::MultiReady);
			}
			break;
		case EChaosImpactScreen::OnlinePassword:
			Controller->ShowMenuScreen(EChaosImpactScreen::OnlinePrivate);
			break;
		case EChaosImpactScreen::OnlinePrivate:
		case EChaosImpactScreen::OnlineRecord:
		case EChaosImpactScreen::LineCheck:
		case EChaosImpactScreen::OnlineRanking:
			Controller->ShowMenuScreen(EChaosImpactScreen::MultiReady);
			break;
		case EChaosImpactScreen::OnlineHistory:
			Controller->OpenOnlineRecord();
			break;
		case EChaosImpactScreen::TourneyList:
			Controller->CloseTourneyList();
			break;
		case EChaosImpactScreen::TourneyCreate:
			Controller->OpenTourneyList();
			break;
		case EChaosImpactScreen::OnlineRoomName:
			if (Controller->IsEditingTourneyTitle())
			{
				Controller->SubmitRoomName(FString());
			}
			else if (Controller->IsRenamingRoom())
			{
				Controller->CancelRoomRename();
			}
			else
			{
				Controller->ShowMenuScreen(EChaosImpactScreen::OnlinePassword);
			}
			break;
		case EChaosImpactScreen::RoomList:
			Controller->CloseRoomList();
			break;
		case EChaosImpactScreen::OnlineStatus:
			Controller->CancelOnlineStatus();
			break;
		case EChaosImpactScreen::MatchRules:
			if (bBallSwitch)
			{
				CloseBallSwitchIfAnyOn();
				break;
			}
			if (bModePicker)
			{
				OpenModePicker(false);
				break;
			}
			Controller->CancelMatchRules();
			break;
		case EChaosImpactScreen::StageSelect:
			Controller->CancelStageSelect();
			break;
		default:
			break;
		}
	}
}

FBox2D UChaosImpactMenuWidget::SecretChoiceRect(const int32 Index) const
{
	return FBox2D(FVector2D(300.0 + Index * 520.0, 330.0), FVector2D(780.0 + Index * 520.0, 620.0));
}

void UChaosImpactMenuWidget::ConfirmSecretChoice()
{
	AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const int32 Choice = SecretChoice;
	SecretChoice = INDEX_NONE;
	if (Controller)
	{
		if (Choice == 1) { Controller->OpenBattleRoyaleIsland(); }
		else { Controller->OpenExplorationMap(TEXT("?CIRPGTitle=1")); }
	}
}

FReply UChaosImpactMenuWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsTouchLayoutEditorOpen())
	{
		return FReply::Handled();
	}
	// (The 訓練場 invitation answers its keys itself, through HandleAnyUserKeyDown: nothing moves under it.)
	if (Screen == EChaosImpactScreen::ModeSelect && bDojoInvite)
	{
		return FReply::Handled();
	}
	// モード選択's スマホをつなぐ panel: 決定 or もどる closes it; nothing under it moves.
	if (Screen == EChaosImpactScreen::ModeSelect && bPhonePanel)
	{
		const FKey PanelKey = ChaosImpactSettings::ToMenuKey(InKeyEvent.GetKey(), InKeyEvent.GetInputDeviceId().GetId());
		if (!InKeyEvent.IsRepeat() && (PanelKey == EKeys::Enter || PanelKey == EKeys::SpaceBar || PanelKey == EKeys::Escape || PanelKey == EKeys::BackSpace
			|| PanelKey == EKeys::Gamepad_FaceButton_Bottom || PanelKey == EKeys::Gamepad_FaceButton_Right))
		{
			SetPhonePanel(false);
		}
		return FReply::Handled();
	}
	const FKey Key = ChaosImpactSettings::ToMenuKey(InKeyEvent.GetKey(), InKeyEvent.GetInputDeviceId().GetId());
	if (SecretChoice != INDEX_NONE)
	{
		if (!InKeyEvent.IsRepeat())
		{
			if (Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right
				|| Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down) { SecretChoice = 1 - SecretChoice; }
			else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom) { ConfirmSecretChoice(); }
			else if (Key == EKeys::Escape || Key == EKeys::BackSpace || Key == EKeys::Gamepad_FaceButton_Right) { SecretChoice = INDEX_NONE; }
		}
		return FReply::Handled();
	}
	// The exploration map's hidden way in (OpenWorld/, removable): on the title, up up down down left right left right B A
	// (the arrow keys or the pad's D-pad, then B and A).
	if (Screen == EChaosImpactScreen::Title && !InKeyEvent.IsRepeat())
	{
		static int32 SecretStep = 0;
		const FKey Raw = InKeyEvent.GetKey();
		const auto Is = [&Raw](const FKey& A, const FKey& B) { return Raw == A || Raw == B; };
		const bool Steps[] = {Is(EKeys::Up, EKeys::Gamepad_DPad_Up), Is(EKeys::Up, EKeys::Gamepad_DPad_Up),
			Is(EKeys::Down, EKeys::Gamepad_DPad_Down), Is(EKeys::Down, EKeys::Gamepad_DPad_Down),
			Is(EKeys::Left, EKeys::Gamepad_DPad_Left), Is(EKeys::Right, EKeys::Gamepad_DPad_Right),
			Is(EKeys::Left, EKeys::Gamepad_DPad_Left), Is(EKeys::Right, EKeys::Gamepad_DPad_Right),
			Is(EKeys::B, EKeys::Gamepad_FaceButton_Right), Is(EKeys::A, EKeys::Gamepad_FaceButton_Bottom)};
		SecretStep = Steps[SecretStep] ? SecretStep + 1 : (Steps[0] ? 1 : 0);
		if (SecretStep == UE_ARRAY_COUNT(Steps))
		{
			SecretStep = 0;
			if (AChaosImpactPlayerController::HasBattleRoyaleIsland())
			{
				SecretChoice = 0;
				SecretChoiceAt = FPlatformTime::Seconds();
				return FReply::Handled();
			}
			if (AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
				Controller && Controller->OpenExplorationMap(TEXT("?CIRPGTitle=1")))
			{
				return FReply::Handled();
			}
		}
	}
	// (Escape and Backspace go back from the entry screen; they claim no place.)
	if (Screen == EChaosImpactScreen::ControllerAssignment && !Key.IsGamepadKey()
		&& !InKeyEvent.IsRepeat() && Key != EKeys::Escape && Key != EKeys::BackSpace)
	{
		if (AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			const bool bWasJoined = Controller->IsKeyboardMouseJoined();
			if (Controller->RegisterKeyboardMouseJoin() && !bWasJoined)
			{
				// The first keyboard press only claims the next open player slot.
				return FReply::Handled();
			}
		}
	}
	if (Screen == EChaosImpactScreen::ControllerAssignment && Key.IsGamepadKey()
		&& !InKeyEvent.IsRepeat())
	{
		if (AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			const int32 InputDeviceId = InKeyEvent.GetInputDeviceId().GetId();
			const bool bWasJoined = Controller->IsControllerJoined(InputDeviceId);
			if (Controller->RegisterControllerJoin(
				InputDeviceId, static_cast<int32>(InKeyEvent.GetUserIndex()))
				&& !bWasJoined)
			{
				// The press that joins a controller must not also activate the
				// currently selected Start/Back entry. Once everyone is READY,
				// subsequent presses from P1's assigned pad control the menu normally.
				return FReply::Handled();
			}
		}
	}
	if (!IsMenuKeyAllowed(this, Key))
	{
		return FReply::Handled();
	}
	if (HandlePasswordKey(Key))
	{
		return FReply::Handled();
	}
	if (Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Left || Key == EKeys::Right
		|| Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down
		|| Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Tab)
	{
		Navigate(Key);
	}
	else if (!InKeyEvent.IsRepeat())
	{
		if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
		{
			ConfirmSelection();
		}
		else if (Key == EKeys::BackSpace || Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right
			|| (ChaosImpactSettings::IsActionKey(GetOwningPlayer(), EChaosImpactAction::TrainingMenu, Key)
				&& Screen == EChaosImpactScreen::TrainingOverlay)
			|| (ChaosImpactSettings::IsActionKey(GetOwningPlayer(), EChaosImpactAction::Pause, Key)
				&& (Screen == EChaosImpactScreen::Pause || Screen == EChaosImpactScreen::TrainingSettings)))
		{
			GoBack();
		}
	}
	return FReply::Handled();
}

FReply UChaosImpactMenuWidget::NativeOnPreviewKeyDown(
	const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// Directional-pad navigation is normally consumed by Slate's focus navigation.
	// Intercept it before that step so the custom spatial menu receives every direction.
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down
		|| Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right)
	{
		return NativeOnKeyDown(InGeometry, InKeyEvent);
	}
	// The name field would otherwise swallow Escape; B also leaves while it has focus.
	if (Screen == EChaosImpactScreen::OnlineName && !InKeyEvent.IsRepeat()
		&& (Key == EKeys::Escape
			|| ChaosImpactSettings::ToMenuKey(Key, InKeyEvent.GetInputDeviceId().GetId()) == EKeys::Gamepad_FaceButton_Right))
	{
		GoBack();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UChaosImpactMenuWidget::NativeOnAnalogValueChanged(
	const FGeometry& InGeometry, const FAnalogInputEvent& InAnalogEvent)
{
	const FKey Key = InAnalogEvent.GetKey();
	if (!IsMenuKeyAllowed(this, Key))
	{
		return FReply::Handled();
	}
	if (Key != EKeys::Gamepad_LeftX && Key != EKeys::Gamepad_LeftY)
	{
		return Super::NativeOnAnalogValueChanged(InGeometry, InAnalogEvent);
	}

	const float Value = InAnalogEvent.GetAnalogValue();
	const double Now = FPlatformTime::Seconds();
	if (FMath::Abs(Value) >= 0.62f && Now - LastAnalogNavigationAt >= 0.20)
	{
		if (Key == EKeys::Gamepad_LeftX)
		{
			Navigate(Value > 0.0f ? EKeys::Gamepad_DPad_Right : EKeys::Gamepad_DPad_Left);
		}
		else
		{
			Navigate(Value > 0.0f ? EKeys::Gamepad_DPad_Up : EKeys::Gamepad_DPad_Down);
		}
		LastAnalogNavigationAt = Now;
	}
	return FReply::Handled();
}

int32 UChaosImpactMenuWidget::HitTestEntry(const FGeometry& Geometry, const FVector2D& ScreenPosition) const
{
	const float Scale = DesignScale(Geometry);
	const FVector2D Offset = (Geometry.GetLocalSize() - GMenuCanvas * Scale) * 0.5f;
	const FVector2D Point = (Geometry.AbsoluteToLocal(ScreenPosition) - Offset) / Scale;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Entries[Index].Rect.ContainsPoint(Point))
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

FReply UChaosImpactMenuWidget::NativeOnKeyChar(const FGeometry& InGeometry, const FCharacterEvent& InCharEvent)
{
	// Letters typed for a nickname (the keys themselves are handled before this).
	if (IsSettingsActive() && SettingsScreen->HandleCharacter(InCharEvent.GetCharacter()))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect && CharacterSelect->IsOpen()
		&& CharacterSelect->HandleCharacter(InCharEvent.GetCharacter()))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen() && ColourEdit->HandleCharacter(InCharEvent.GetCharacter()))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen() && MyCharaMaker->HandleCharacter(InCharEvent.GetCharacter()))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen() && Gallery->HandleCharacter(InCharEvent.GetCharacter()))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry && TourneyEntry->IsOpen() && TourneyEntry->HandleCharacter(InCharEvent.GetCharacter()))
	{
		return FReply::Handled();
	}
	return Super::NativeOnKeyChar(InGeometry, InCharEvent);
}

FReply UChaosImpactMenuWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (IsTouchLayoutEditorOpen())
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen())
	{
		Gallery->HandleWheel(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	if (IsBoardScreen() && RecordBoards && RecordBoards->IsOpen())
	{
		RecordBoards->HandleWheel(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu && DojoMenu->IsOpen())
	{
		DojoMenu->HandleWheel(InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard && CollectionBoard->IsOpen())
	{
		CollectionBoard->HandleWheel(ToCollectionPoint(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition())), InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen()
		&& MyCharaMaker->HandleWheel(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetWheelDelta(),
			InMouseEvent.IsControlDown()))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit
		&& ColourEdit->HandleWheel(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetWheelDelta(),
			InMouseEvent.IsControlDown()))
	{
		return FReply::Handled();
	}
	if (IsSettingsActive())
	{
		SettingsScreen->HandleWheel(InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::ReplayList)
	{
		ScrollReplayRows(InMouseEvent.GetWheelDelta() > 0.0f ? -1 : 1);
		return FReply::Handled();
	}
	return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
}

FSlateRect UChaosImpactMenuWidget::TeamCardRect(const int32 Team, const int32 Teams, const int32 Places, const bool bCrashBall)
{
	// As tall as its places need (the header, a row each, the line at its foot), in the middle of the room there is.
	constexpr float Left = 110.0f, Right = 1490.0f, Top = 244.0f, Bottom = 700.0f, Gap = 60.0f;
	const int32 Count = FMath::Max(Teams, 1);
	const float Width = (Right - Left - Gap * (Count - 1)) / Count;
	const float X = Left + Team * (Width + Gap);
	const float Height = FMath::Clamp(122.0f + FMath::Max(Places, 1) * 68.0f + (bCrashBall ? 74.0f : 46.0f), 300.0f, Bottom - Top);
	const float Y = Top + (Bottom - Top - Height) * 0.5f;
	return FSlateRect(X, Y, X + Width, Y + Height);
}

FSlateRect UChaosImpactMenuWidget::TeamCardRectNow(const int32 Team) const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	if (!Match || !Match->IsTeamBattle())
	{
		return FSlateRect();
	}
	const int32 Teams = Match->Rules.TeamCount;
	const int32 Places = ChaosImpactMatch::GetTeamCapacity(Teams, Match->GetCompetitors(false).Num() + Match->Rules.CPUCount);
	return TeamCardRect(Team, Teams, Places, Match->Rules.bCrashBall);
}

AChaosImpactPlayerController* UChaosImpactMenuWidget::GetTeamMouseController() const
{
	const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const UGameInstance* Instance = GetGameInstance();
	const int32 Index = Owner ? Owner->GetLocalPlayerIndexForDevice(true, 0) : INDEX_NONE;
	const ULocalPlayer* Local = Instance && Instance->GetLocalPlayers().IsValidIndex(Index) ? Instance->GetLocalPlayers()[Index] : nullptr;
	return Local ? Cast<AChaosImpactPlayerController>(Local->GetPlayerController(GetWorld())) : nullptr;
}

int32 UChaosImpactMenuWidget::PaintTeamCards(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
	const float T) const
{
	namespace CP = ChaosImpactPaint;
	using CP::ETextAlign;
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	if (!Match || !Match->IsTeamBattle())
	{
		return Layer;
	}
	const int32 Teams = Match->Rules.TeamCount;
	const TArray<AChaosImpactPlayerState*> Humans = Match->GetCompetitors(false);
	const int32 Capacity = ChaosImpactMatch::GetTeamCapacity(Teams, Humans.Num() + Match->Rules.CPUCount);
	// Players on this machine, in local player order, so their rows can be marked P1-P4.
	TArray<const APlayerState*, TInlineAllocator<4>> LocalStates;
	if (const UGameInstance* OwningGameInstance = GetGameInstance())
	{
		for (const ULocalPlayer* LocalPlayer : OwningGameInstance->GetLocalPlayers())
		{
			const APlayerController* LocalController = LocalPlayer ? LocalPlayer->GetPlayerController(GetWorld()) : nullptr;
			LocalStates.Add(LocalController ? LocalController->PlayerState.Get() : nullptr);
		}
	}
	// Where the CPUs will go: the smallest team first, as the game puts them once the teams are confirmed.
	TArray<int32> Counts, Cpus;
	Counts.Init(0, Teams);
	Cpus.Init(0, Teams);
	for (const AChaosImpactPlayerState* Member : Humans)
	{
		++Counts[FMath::Clamp(Member->TeamIndex, 0, Teams - 1)];
	}
	for (int32 Cpu = 0; Cpu < Match->Rules.CPUCount; ++Cpu)
	{
		int32 Smallest = 0;
		for (int32 Team = 1; Team < Teams; ++Team)
		{
			Smallest = Counts[Team] + Cpus[Team] < Counts[Smallest] + Cpus[Smallest] ? Team : Smallest;
		}
		++Cpus[Smallest];
	}
	// Who changed team since the last frame (for the flash on the card they joined), and how long the frame was.
	const double PaintNow = FPlatformTime::Seconds();
	const float FrameSeconds = FMath::Clamp(static_cast<float>(PaintNow - TeamPaintedAt), 0.0f, 0.1f);
	TeamPaintedAt = PaintNow;
	TArray<double> JoinedAt;
	JoinedAt.Init(-100.0, Teams);
	for (const AChaosImpactPlayerState* Member : Humans)
	{
		const int32 Now = FMath::Clamp(Member->TeamIndex, 0, Teams - 1);
		TPair<int32, double>* Last = TeamLastChange.Find(Member);
		if (!Last)
		{
			TeamLastChange.Add(Member, TPair<int32, double>(Now, -100.0));
		}
		else if (Last->Key != Now)
		{
			*Last = TPair<int32, double>(Now, PaintNow);
		}
		const TPair<int32, double>& Change = TeamLastChange.FindChecked(Member);
		JoinedAt[Now] = FMath::Max(JoinedAt[Now], Change.Value);
	}
	const AChaosImpactPlayerController* MouseController = GetTeamMouseController();
	const APlayerState* MouseState = MouseController ? MouseController->PlayerState.Get() : nullptr;
	const AChaosImpactPlayerController* Owner = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const bool bMouse = MouseState && (!Owner || !Owner->IsPrimaryUsingGamepad() || LocalStates.Num() > 1);
	// The mouse's hints: alone, only while the keyboard and mouse are what is being used.
	const bool bMouseHints = bMouse && (LocalStates.Num() > 1 || !ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(Owner)));

	// What to do, in one line under the heading.
	{
		const float In = CP::EaseOut((T - 0.05f) / 0.3f);
		const CP::FPainter Strip{Design, Elements, Layer, In};
		const CP::FPainter StripText{Design, Elements, Layer + 1, In};
		const FString Line = FString::Printf(TEXT("◀ ▶ でチームをえらぶ（それぞれのコントローラーで）%s　・　CPU %d人は人数の少ないチームに入ります"),
			bMouseHints ? TEXT("・クリックでも入れます") : TEXT(""), Match->Rules.CPUCount);
		const float Size = CP::HudFit(Line, 21.0f, 1300.0f, TEXT("Bold"));
		const float Width = CP::HudMeasure(Line, Size, TEXT("Bold")) + 60.0f;
		CP::RoundedBox(Strip, 800.0f - Width * 0.5f, 190.0f, Width, 38.0f, 19.0f, CP::WithAlpha(CP::Ink, 0.8f));
		StripText.Text(Line, 800.0f, 190.0f + (38.0f - Size * 1.32f) * 0.5f, Size, CP::WithAlpha(CP::Paper, 0.85f), ETextAlign::Center, TEXT("Bold"));
	}

	for (int32 Team = 0; Team < Teams; ++Team)
	{
		const float In = CP::EaseOut((T - 0.1f - 0.07f * Team) / 0.38f);
		const FSlateRect Rect = TeamCardRect(Team, Teams, Capacity, Match->Rules.bCrashBall);
		const float W = Rect.GetSize().X, H = Rect.GetSize().Y;
		const FGeometry Card = CP::MakeSkewed(Design, Rect.Left, Rect.Top + (1.0f - In) * 90.0f, W, H, -0.05f);
		const CP::FPainter Shadow{Card, Elements, Layer, In};
		const CP::FPainter Body{Card, Elements, Layer + 1, In};
		const CP::FPainter Mid{Card, Elements, Layer + 2, In};
		const CP::FPainter Front{Card, Elements, Layer + 3, In};
		const CP::FPainter Top{Card, Elements, Layer + 4, In};
		const FLinearColor TeamColor = ChaosImpactMatch::GetTeamColor(Team);
		FLinearColor Deep = TeamColor * 0.22f;
		Deep.A = 1.0f;
		const bool bHover = bMouse && Rect.ContainsPoint(TeamMousePoint);
		const bool bMouseHere = MouseState && Humans.ContainsByPredicate([MouseState, Team](const AChaosImpactPlayerState* Member)
			{ return Member == MouseState && Member->TeamIndex == Team; });
		const float Glow = 0.5f + 0.5f * FMath::Sin(T * 2.4f + Team * 1.3f);

		// The card: a soft shadow, dark body washed with the team's colour from the top, a frame that lights on hover.
		CP::RoundedBox(Shadow, 12.0f, 16.0f, W, H, 24.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		CP::RoundedBox(Shadow, -4.0f, -4.0f, W + 8.0f, H + 8.0f, 27.0f, CP::WithAlpha(TeamColor, bHover ? 0.85f : 0.22f + 0.12f * Glow));
		CP::RoundedBox(Body, 0.0f, 0.0f, W, H, 24.0f, FLinearColor(0.016f, 0.022f, 0.045f, 0.98f));
		CP::HudTriangles(Mid, {FVector2D(0.0f, 100.0f), FVector2D(W, 100.0f), FVector2D(W, H * 0.72f), FVector2D(0.0f, H * 0.72f)},
			{CP::WithAlpha(TeamColor, 0.26f), CP::WithAlpha(TeamColor, 0.26f), CP::WithAlpha(TeamColor, 0.0f), CP::WithAlpha(TeamColor, 0.0f)},
			{0, 1, 2, 0, 2, 3});

		// The header: the team's colour, deep on the left to bright on the right, slanted stripes, its name big.
		CP::RoundedBox(Mid, 0.0f, 0.0f, W, 104.0f, 24.0f, FMath::Lerp(Deep, TeamColor, 0.45f));
		CP::HudTriangles(Front, {FVector2D(0.0f, 22.0f), FVector2D(W, 22.0f), FVector2D(W, 104.0f), FVector2D(0.0f, 104.0f)},
			{CP::WithAlpha(Deep, 0.0f), CP::WithAlpha(TeamColor, 0.55f), CP::WithAlpha(TeamColor, 0.3f), CP::WithAlpha(Deep, 0.4f)},
			{0, 1, 2, 0, 2, 3});
		CP::RoundedBox(Front, 8.0f, 7.0f, W - 16.0f, 34.0f, 16.0f, CP::WithAlpha(CP::Paper, 0.12f));
		// Someone just joined: the header flashes white and the frame burns brighter for a moment.
		const float Joined = FMath::Exp(-6.0f * static_cast<float>(PaintNow - JoinedAt[Team]));
		if (Joined > 0.01f)
		{
			CP::RoundedBox(Top, 0.0f, 0.0f, W, 104.0f, 24.0f, CP::WithAlpha(CP::Paper, 0.55f * Joined));
			CP::RoundedBox(Shadow, -8.0f * Joined - 4.0f, -8.0f * Joined - 4.0f, W + 16.0f * Joined + 8.0f, H + 16.0f * Joined + 8.0f, 28.0f,
				CP::WithAlpha(TeamColor, 0.8f * Joined));
		}
		{
			const FGeometry Stripes = CP::MakeSkewed(Card, W - 230.0f, 10.0f, 210.0f, 84.0f, -0.45f);
			const CP::FPainter S{Stripes, Elements, Layer + 3, In};
			for (int32 Stripe = 0; Stripe < 6; ++Stripe)
			{
				S.Box(30.0f + Stripe * 28.0f, 0.0f, 11.0f, 84.0f, CP::WithAlpha(CP::Paper, 0.06f + 0.05f * Glow));
			}
		}
		Front.Box(0.0f, 100.0f, W, 5.0f, TeamColor);
		const FString TeamName = ChaosImpactMatch::GetTeamName(Team);
		Top.Text(FString::Printf(TEXT("TEAM %d"), Team + 1), 26.0f, 10.0f, 15.0f, CP::WithAlpha(CP::Paper, 0.8f), ETextAlign::Left, TEXT("BlackItalic"));
		Top.Text(TeamName, 24.0f, 28.0f, CP::HudFit(TeamName, 46.0f, W - 170.0f, TEXT("BlackItalic")), CP::Paper, ETextAlign::Left, TEXT("BlackItalic"), 3.0f, CP::Ink);
		// How many people are in it.
		{
			const FString Count = FString::Printf(TEXT("%d/%d"), Counts[Team], Capacity);
			CP::RoundedBox(Front, W - 118.0f, 30.0f, 98.0f, 46.0f, 14.0f, CP::WithAlpha(CP::Ink, 0.6f));
			const float CountPop = 1.0f + 0.45f * FMath::Exp(-9.0f * static_cast<float>(PaintNow - JoinedAt[Team]));
			Top.Text(Count, W - 69.0f, 34.0f - 14.0f * (CountPop - 1.0f), 28.0f * CountPop, Counts[Team] >= Capacity ? CP::Fire : CP::Gold,
				ETextAlign::Center, TEXT("BlackItalic"));
		}

		// Its places: the people in it, then the CPUs that will fill it, then any room left.
		const bool bCrash = Match->Rules.bCrashBall;
		const float RowTop = 122.0f;
		const float Room = H - RowTop - (bCrash ? 74.0f : (bHover && !bMouseHere ? 46.0f : 16.0f));
		const float RowGap = 8.0f;
		const float RowH = FMath::Min(60.0f, (Room - RowGap * (Capacity - 1)) / FMath::Max(Capacity, 1));
		TArray<const AChaosImpactPlayerState*> Members;
		for (const AChaosImpactPlayerState* Member : Humans)
		{
			if (FMath::Clamp(Member->TeamIndex, 0, Teams - 1) == Team)
			{
				Members.Add(Member);
			}
		}
		for (int32 Row = 0; Row < Capacity; ++Row)
		{
			const float Y = RowTop + Row * (RowH + RowGap);
			const float RowIn = CP::EaseOut((T - 0.25f - 0.07f * Team - 0.05f * Row) / 0.3f);
			const CP::FPainter RBack{Card, Elements, Layer + 2, In * RowIn};
			const CP::FPainter RMid{Card, Elements, Layer + 3, In * RowIn};
			const CP::FPainter RTop{Card, Elements, Layer + 4, In * RowIn};
			const float X = 16.0f + (1.0f - RowIn) * 40.0f, RW = W - 32.0f;
			if (Members.IsValidIndex(Row))
			{
				const AChaosImpactPlayerState* Member = Members[Row];
				const FVector2D Target(Rect.Left + X, Rect.Top + Y);
				FVector2D& Shown = TeamRowShown.FindOrAdd(Member, Target);
				Shown = FMath::Lerp(Shown, Target, 1.0f - FMath::Exp(-13.0f * FrameSeconds));
				const FVector2D Off = Shown - Target;
				const bool bMoving = Off.SizeSquared() > 4.0f;
				const float Since = static_cast<float>(PaintNow - TeamLastChange.FindChecked(Member).Value);
				const FGeometry RowCard = CP::MakeSkewed(Design, Rect.Left + static_cast<float>(Off.X), Rect.Top + (1.0f - In) * 90.0f + static_cast<float>(Off.Y),
					W, H, -0.05f);
				const int32 RowLayer = bMoving ? Layer + 8 : Layer + 2;
				const CP::FPainter HBack{RowCard, Elements, RowLayer, In * RowIn};
				const CP::FPainter HMid{RowCard, Elements, RowLayer + 1, In * RowIn};
				const CP::FPainter HTop{RowCard, Elements, RowLayer + 2, In * RowIn};
				const int32 LocalIndex = LocalStates.IndexOfByKey(Member);
				const bool bLocal = LocalIndex >= 0;
				const AChaosImpactCharacter* Character = Cast<AChaosImpactCharacter>(Member->GetPawn());
				const FString Name = Character ? Character->GetOverheadDisplayName() : Member->GetPlayerName();
				HBack.Box(X, Y, RW, RowH, bLocal ? CP::WithAlpha(FMath::Lerp(Deep, TeamColor, 0.55f), 0.95f) : FLinearColor(0.045f, 0.06f, 0.1f, 0.98f));
				HMid.Box(X, Y, 7.0f, RowH, TeamColor);
				CP::HudTriangles(HMid, {FVector2D(X + 7.0f, Y), FVector2D(X + RW * 0.6f, Y), FVector2D(X + RW * 0.6f, Y + RowH * 0.45f), FVector2D(X + 7.0f, Y + RowH * 0.45f)},
					{CP::WithAlpha(CP::Paper, 0.12f), CP::WithAlpha(CP::Paper, 0.0f), CP::WithAlpha(CP::Paper, 0.0f), CP::WithAlpha(CP::Paper, 0.04f)}, {0, 1, 2, 0, 2, 3});
				if (Since < 0.4f)
				{
					HTop.Box(X, Y, RW, RowH, CP::WithAlpha(CP::Paper, 0.45f * (1.0f - Since / 0.4f)));
				}
				float NameX = X + 22.0f;
				if (bLocal)
				{
					const FLinearColor Accent = CP::PlayerAccents[LocalIndex % 4];
					CP::RoundedBox(HMid, X + 18.0f, Y + (RowH - 30.0f) * 0.5f, 50.0f, 30.0f, 9.0f, Accent);
					HTop.Text(FString::Printf(TEXT("P%d"), LocalIndex + 1), X + 43.0f, Y + (RowH - 30.0f) * 0.5f + 1.0f, 20.0f, CP::Ink,
						ETextAlign::Center, TEXT("BlackItalic"));
					HTop.Outline(X, Y, RW, RowH, CP::WithAlpha(CP::Paper, 0.45f + 0.4f * FMath::Sin(T * 6.0f + LocalIndex)), 2.0f);
					// The arrows that move it, nudging the way it can go.
					const float Nudge = 3.0f * FMath::Sin(T * 5.0f);
					HTop.Text(TEXT("◀"), X - 14.0f - Nudge, Y + (RowH - 18.0f * 1.32f) * 0.5f, 18.0f, CP::Paper, ETextAlign::Center, TEXT("Black"));
					HTop.Text(TEXT("▶"), X + RW + 14.0f + Nudge, Y + (RowH - 18.0f * 1.32f) * 0.5f, 18.0f, CP::Paper, ETextAlign::Center, TEXT("Black"));
					NameX = X + 80.0f;
				}
				const FString Fighter = ChaosImpactRoster::Get(Member->CharacterIndex).Name;
				const float FighterSize = CP::HudFit(Fighter, 15.0f, RW * 0.38f, TEXT("Bold"));
				const float FighterW = CP::HudMeasure(Fighter, FighterSize, TEXT("Bold"));
				const float NameSize = CP::HudFit(Name, FMath::Min(26.0f, RowH * 0.5f), X + RW - FighterW - 22.0f - NameX, TEXT("Black"));
				HTop.Text(Name, NameX, Y + (RowH - NameSize * 1.32f) * 0.5f, NameSize, CP::Paper, ETextAlign::Left, TEXT("Black"), 1.0f, CP::Ink);
				HTop.Text(Fighter, X + RW - 14.0f, Y + (RowH - FighterSize * 1.32f) * 0.5f, FighterSize, CP::WithAlpha(CP::Paper, 0.6f), ETextAlign::Right, TEXT("Bold"));
			}
			else if (Row < Members.Num() + Cpus[Team])
			{
				RBack.Box(X, Y, RW, RowH, FLinearColor(0.03f, 0.04f, 0.07f, 0.95f));
				RMid.Box(X, Y, 7.0f, RowH, CP::WithAlpha(TeamColor, 0.45f));
				RTop.Text(TEXT("CPU"), X + 22.0f, Y + (RowH - 22.0f * 1.32f) * 0.5f, FMath::Min(22.0f, RowH * 0.45f), CP::WithAlpha(CP::Paper, 0.7f),
					ETextAlign::Left, TEXT("BlackItalic"));
				const FString Auto = TEXT("自動で入ります");
				RTop.Text(Auto, X + RW - 14.0f, Y + (RowH - 14.0f * 1.32f) * 0.5f, CP::HudFit(Auto, 14.0f, RW * 0.5f, TEXT("Bold")), CP::WithAlpha(CP::Muted, 0.9f),
					ETextAlign::Right, TEXT("Bold"));
			}
			else
			{
				RBack.Box(X, Y, RW, RowH, FLinearColor(0.02f, 0.026f, 0.05f, 0.6f));
				RMid.Outline(X, Y, RW, RowH, CP::WithAlpha(CP::Paper, 0.12f), 1.5f);
				RTop.Text(TEXT("あき"), X + RW * 0.5f, Y + (RowH - 17.0f * 1.32f) * 0.5f, 17.0f, CP::WithAlpha(CP::Muted, 0.6f), ETextAlign::Center, TEXT("Bold"));
			}
		}

		if (bCrash)
		{
			// クラッシュボール: the goal this team pushes the giant ball into, in the other team's colour.
			const FLinearColor Target = ChaosImpactMatch::GetTeamColor(1 - Team);
			Mid.Box(16.0f, H - 62.0f, W - 32.0f, 48.0f, CP::WithAlpha(Target, 0.2f));
			Front.Box(16.0f, H - 62.0f, 8.0f, 48.0f, Target);
			const FString Goal = FString::Printf(TEXT("%sのゴールへ巨大球を押し込め！"), ChaosImpactMatch::GetTeamName(1 - Team));
			Top.Text(Goal, W * 0.5f, H - 62.0f + (48.0f - 21.0f * 1.32f) * 0.5f, CP::HudFit(Goal, 21.0f, W - 60.0f, TEXT("Bold")), CP::Paper, ETextAlign::Center, TEXT("Bold"));
		}
		else if (bHover && !bMouseHere && bMouseHints)
		{
			const FString Join = Counts[Team] >= Capacity ? FString(TEXT("満員です")) : FString(TEXT("クリックでこのチームへ"));
			Top.Text(Join, W * 0.5f, H - 38.0f, 18.0f, Counts[Team] >= Capacity ? CP::Fire : CP::Paper, ETextAlign::Center, TEXT("Black"));
		}
	}

	// VS between the cards, on their headers.
	for (int32 Team = 0; Team + 1 < Teams; ++Team)
	{
		const float In = CP::EaseOut((T - 0.3f - 0.07f * Team) / 0.3f);
		const FSlateRect A = TeamCardRect(Team, Teams, Capacity, Match->Rules.bCrashBall);
		const FSlateRect B = TeamCardRect(Team + 1, Teams, Capacity, Match->Rules.bCrashBall);
		const FVector2D Centre((A.Right + B.Left) * 0.5f, A.Top + 52.0f);
		const float Pop = 1.0f + 0.25f * FMath::Exp(-8.0f * FMath::Max(T - 0.3f, 0.0f));
		const CP::FPainter V{Design, Elements, Layer + 5, In};
		const CP::FPainter VText{Design, Elements, Layer + 6, In};
		V.Disc(Centre + FVector2D(3.0f, 4.0f), 34.0f * Pop, CP::WithAlpha(FLinearColor::Black, 0.5f));
		V.Disc(Centre, 34.0f * Pop, CP::Ink);
		V.Ring(Centre, 34.0f * Pop, CP::Gold, 3.0f);
		VText.Text(TEXT("VS"), Centre.X, Centre.Y - 18.0f * Pop, 27.0f * Pop, CP::Gold, ETextAlign::Center, TEXT("BlackItalic"));
	}
	return Layer + 11;
}

bool UChaosImpactMenuWidget::IsOtherFinger(const FPointerEvent& Event, const bool bDown, const bool bUp)
{
	if (!Event.IsTouchEvent())
	{
		return false;
	}
	const int32 Pointer = static_cast<int32>(Event.GetPointerIndex());
	const double Now = FPlatformTime::Seconds();
	if (MenuPointer != INDEX_NONE && Now - MenuPointerAt > 4.0)
	{
		MenuPointer = INDEX_NONE;
	}
	if (bDown && MenuPointer == INDEX_NONE)
	{
		MenuPointer = Pointer;
	}
	if (MenuPointer != INDEX_NONE && Pointer != MenuPointer)
	{
		return true;
	}
	MenuPointerAt = Now;
	if (bUp)
	{
		MenuPointer = INDEX_NONE;
	}
	return false;
}

FReply UChaosImpactMenuWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	if (IsOtherFinger(InMouseEvent, false, false))
	{
		return FReply::Handled();
	}
	// スマホ版: only a finger's moves. Slate makes up a cursor move every frame at the (absent) cursor's old place; taken
	// for a finger, it pulled every drag back to where it began (the lists and the 配置 editor jumped to and fro).
	if (!InMouseEvent.IsTouchEvent())
	{
		return FReply::Handled();
	}
#endif
	if (IsTouchLayoutEditorOpen())
	{
		TouchLayoutEditor->HandleMove(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
		return FReply::Handled();
	}
	// One player on a controller: the mouse is put away (its cursor hidden), and the moves made up for a cursor sitting
	// still must not point at whatever is under it (they took the choice back from the stick). Moving the mouse for real
	// brings it back (ChaosImpactHints notes that before this).
	if (const AChaosImpactPlayerController* Player = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		Player && Player->FollowsLastDevice() && ChaosImpactHints::IsPad(ChaosImpactHints::GetLastDevice()))
	{
		return FReply::Handled();
	}
	if (SecretChoice != INDEX_NONE)
	{
		const FVector2D At = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
		for (int32 Index = 0; Index < 2; ++Index) { if (SecretChoiceRect(Index).IsInside(At)) { SecretChoice = Index; } }
		return FReply::Handled();
	}
	if (IsSettingsActive())
	{
		// Only the mouse really moving points at a row: Slate makes up moves for a cursor sitting still whenever what is
		// under it changes (a tab opened), and those took the cursor out of the tab column (2026-11-17).
		if (!InMouseEvent.GetCursorDelta().IsNearlyZero())
		{
			SettingsScreen->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
		}
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect && CharacterSelect->IsOpen())
	{
		CharacterSelect->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
	}
	if (Screen == EChaosImpactScreen::TeamSelect)
	{
		TeamMousePoint = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen())
	{
		Gallery->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton));
		return FReply::Handled();
	}
	if (IsBoardScreen() && RecordBoards && RecordBoards->IsOpen())
	{
		RecordBoards->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard && CollectionBoard->IsOpen())
	{
		CollectionBoard->HandleMouseMove(ToCollectionPoint(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition())));
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen())
	{
		ColourEdit->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()),
			InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton));
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen())
	{
		MyCharaMaker->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()),
			InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton) || InMouseEvent.IsTouchEvent());
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu && DojoMenu->IsOpen() && !InMouseEvent.GetCursorDelta().IsNearlyZero())
	{
		DojoMenu->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
	}
	if (Screen == EChaosImpactScreen::ModeSelect && bDojoInvite)
	{
		const FVector2D At = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (DojoInviteButton(Index).IsInside(At) && DojoInviteChoice != Index)
			{
				DojoInviteChoice = Index;
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiSelect);
			}
		}
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry && TourneyEntry->IsOpen()
		&& !InMouseEvent.GetCursorDelta().IsNearlyZero())
	{
		TourneyEntry->HandleMouseMove(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
	}
	if (!IsMenuMouseAllowed(this))
	{
		return FReply::Handled();
	}
	if (!InMouseEvent.GetCursorDelta().IsNearlyZero())
	{
		const int32 Hovered = HitTestEntry(InGeometry, InMouseEvent.GetScreenSpacePosition());
		if (Hovered != INDEX_NONE)
		{
			SelectedIndex = Hovered;
			DisarmSelection();
		}
	}
	return FReply::Handled();
}

UChaosImpactPaintStudio* UChaosImpactMenuWidget::GetActiveStudio() const
{
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker)
	{
		return MyCharaMaker->GetStudio();
	}
	return ColourEdit ? ColourEdit->GetStudio() : nullptr;
}

bool UChaosImpactMenuWidget::IsMyCharaMakerTouch() const
{
	return IsPhoneBuild() && Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen() && !MyCharaMaker->IsPainting();
}

bool UChaosImpactMenuWidget::IsPaintStudioTouch() const
{
	if (IsPhoneBuild() && Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker && MyCharaMaker->IsOpen() && MyCharaMaker->IsPainting())
	{
		return true;
	}
	return IsPhoneBuild() && Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsOpen() && ColourEdit->IsPainting()
		&& ColourEdit->GetStudio();
}

bool UChaosImpactMenuWidget::HasTouchBackButton() const
{
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	return Controller && Controller->ShouldUseTouchControls() && Screen != EChaosImpactScreen::Title && Screen != EChaosImpactScreen::Playing
		&& Screen != EChaosImpactScreen::ModeSelect && Screen != EChaosImpactScreen::VSSelect && Screen != EChaosImpactScreen::TrainingSetup
		&& Screen != EChaosImpactScreen::PracticeSelect && Screen != EChaosImpactScreen::MyRoom && Screen != EChaosImpactScreen::Collection
		&& Screen != EChaosImpactScreen::MovieRoom && Screen != EChaosImpactScreen::ReplayList
		&& Screen != EChaosImpactScreen::CharacterSelect && Screen != EChaosImpactScreen::Settings && Screen != EChaosImpactScreen::ColourEdit
		&& Screen != EChaosImpactScreen::MyCharaMaker && SecretChoice == INDEX_NONE
		&& !IsBoardScreen() && Screen != EChaosImpactScreen::Gallery && Screen != EChaosImpactScreen::DojoSelect
		&& Screen != EChaosImpactScreen::TourneyEntry && Screen != EChaosImpactScreen::TourneySeat && Screen != EChaosImpactScreen::MatchEnd
		&& !Entries.ContainsByPredicate([](const FMenuEntry& Entry)
			{
				// (A screen with its own 戻る / もどる / やめる has no need of another.)
				return Entry.Title == TEXT("戻る") || Entry.Title == TEXT("もどる") || Entry.Title == TEXT("やめる") || Entry.Detail == TEXT("back");
			});
}

FReply UChaosImpactMenuWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	if (IsOtherFinger(InMouseEvent, true, false))
	{
		return FReply::Handled();
	}
#endif
	if (IsTouchLayoutEditorOpen())
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			TouchLayoutEditor->HandleDown(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
			bEditorMousePress = true;
		}
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (Screen == EChaosImpactScreen::ModeSelect && bPhonePanel)
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton
			&& FSlateRect(1074, 710, 1336, 782).ContainsPoint(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition())))
		{
			SetPhonePanel(false);
		}
		return FReply::Handled();
	}
	if (HasTouchBackButton() && TouchBackRect.ExpandBy(10.0).IsInside(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition())))
	{
		// スマホ版: the back button, as Esc.
		HandleAnyUserKeyDown(FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
		return FReply::Handled();
	}
	if (SecretChoice != INDEX_NONE)
	{
		const FVector2D At = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (SecretChoiceRect(Index).IsInside(At)) { SecretChoice = Index; ConfirmSecretChoice(); return FReply::Handled(); }
		}
		SecretChoice = INDEX_NONE;
		return FReply::Handled();
	}
	if (IsSettingsActive())
	{
		SettingsScreen->HandleMouseDown(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()),
			InMouseEvent.GetEffectingButton());
		// (Held: its moves and its release come here wherever it goes, for a phone's drag and press.)
		return FReply::Handled().SetUserFocus(TakeWidget()).CaptureMouse(TakeWidget());
	}
	if (Screen == EChaosImpactScreen::MatchEnd && Entries.IsEmpty())
	{
		GoOnFromPodium();
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery)
	{
		Gallery->HandleMouseDown(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton());
		return FReply::Handled();
	}
	if (IsBoardScreen() && RecordBoards)
	{
		RecordBoards->HandleMouseDown(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton());
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (Screen == EChaosImpactScreen::Collection && CollectionBoard && CollectionBoard->IsOpen())
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			CollectionBoard->HandleMouseDown(ToCollectionPoint(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition())));
		}
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker)
	{
		MyCharaMaker->HandleMouseDown(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton(),
			InMouseEvent.IsAltDown());
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit)
	{
		ColourEdit->HandleMouseDown(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton(),
			InMouseEvent.IsAltDown());
		return ColourEdit->IsPainting() ? FReply::Handled().CaptureMouse(TakeWidget()) : FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::DojoSelect && DojoMenu)
	{
		DojoMenu->HandleClick(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::ModeSelect && bDojoInvite)
	{
		const FVector2D At = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (DojoInviteButton(Index).IsInside(At))
			{
				CloseDojoInvite(Index == 0);
			}
		}
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::TourneyEntry && TourneyEntry)
	{
		TourneyEntry->HandleClick(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::TourneySeat)
	{
		// スマホ版: a tap takes the place (or gives it back), as a key does.
		if (IsPhoneBuild())
		{
			if (AChaosImpactPlayerController* Seats = Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
			{
				Seats->PressTourneySeat(true, 0);
			}
		}
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect)
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
		{
			CharacterSelect->HandleRightClick();
			return FReply::Handled();
		}
		const float Scale = DesignScale(InGeometry);
		const FVector2D Offset = (InGeometry.GetLocalSize() - GMenuCanvas * Scale) * 0.5f;
		CharacterSelect->HandleClick((InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()) - Offset) / Scale);
		// (Held: its moves and its release come here, for a phone's drag and tap.)
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (Screen == EChaosImpactScreen::TeamSelect && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		// A click on a team's card puts the mouse player in it.
		const FVector2D At = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
		const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
		AChaosImpactPlayerController* Mouse = GetTeamMouseController();
		for (int32 Team = 0; Match && Mouse && Match->IsTeamBattle() && Team < Match->Rules.TeamCount; ++Team)
		{
			if (TeamCardRectNow(Team).ContainsPoint(At))
			{
				Mouse->SetOwnTeam(Team);
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiValue);
				return FReply::Handled();
			}
		}
	}
	if (Screen == EChaosImpactScreen::ControllerAssignment)
	{
		if (AChaosImpactPlayerController* Controller =
			Cast<AChaosImpactPlayerController>(GetOwningPlayer()))
		{
			const bool bWasJoined = Controller->IsKeyboardMouseJoined();
			if (Controller->RegisterKeyboardMouseJoin() && !bWasJoined)
			{
				// Mouse and keyboard are one shared device; the first click claims it.
				PressedIndex = INDEX_NONE;
				return FReply::Handled();
			}
		}
	}
	if (!IsMenuMouseAllowed(this))
	{
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::OnlinePassword && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const FVector2D Point = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
		for (int32 Digit = 0; Digit < 4; ++Digit)
		{
			const FSlateRect Rect = PasswordDigitRect(Digit);
			if (Rect.ContainsPoint(Point))
			{
				PasswordCursor = Digit;
				const bool bUpper = Point.Y < (Rect.Top + Rect.Bottom) * 0.5f;
				PasswordDigits[Digit] = (PasswordDigits[Digit] + (bUpper ? 1 : 9)) % 10;
				return FReply::Handled();
			}
		}
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		PressedIndex = HitTestEntry(InGeometry, InMouseEvent.GetScreenSpacePosition());
		// (Stage select: whether the card pressed is the one already shown large, before the press moves the cursor.)
		bStagePressOnPreview = Screen != EChaosImpactScreen::StageSelect || PressedIndex == StagePreview;
		if (PressedIndex != INDEX_NONE)
		{
			SelectedIndex = PressedIndex;
		}
		return FReply::Handled().CaptureMouse(TakeWidget()).SetUserFocus(TakeWidget());
	}
	return FReply::Handled();
}

FReply UChaosImpactMenuWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	if (IsOtherFinger(InMouseEvent, false, true))
	{
		return FReply::Handled();
	}
#endif
	// (Only a press begun in the editor: once it had been opened, this took every later release with the mouse held by
	// the menu, so the settings and the other screens, which act as the finger lifts, no longer answered a tap.)
	if (IsTouchLayoutEditorOpen() || (bEditorMousePress && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton))
	{
		bEditorMousePress = false;
		if (IsTouchLayoutEditorOpen() && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			TouchLayoutEditor->HandleUp(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (Screen == EChaosImpactScreen::CharacterSelect && CharacterSelect && CharacterSelect->IsOpen()
		&& InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		CharacterSelect->HandleMouseUp(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
		return InMouseEvent.GetPressedButtons().Num() == 0 ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}
	if (IsSettingsActive())
	{
		SettingsScreen->HandleMouseUp(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton());
		return InMouseEvent.GetPressedButtons().Num() == 0 ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}
	if (IsBoardScreen() && RecordBoards && RecordBoards->IsOpen() && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		RecordBoards->HandleMouseUp(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()));
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (Screen == EChaosImpactScreen::Gallery && Gallery && Gallery->IsOpen())
	{
		Gallery->HandleMouseUp(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton());
		return FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::MyCharaMaker && MyCharaMaker)
	{
		MyCharaMaker->HandleMouseUp(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton());
		return InMouseEvent.GetPressedButtons().Num() == 0 ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}
	if (Screen == EChaosImpactScreen::ColourEdit && ColourEdit && ColourEdit->IsPainting())
	{
		ColourEdit->HandleMouseUp(ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition()), InMouseEvent.GetEffectingButton());
		return InMouseEvent.GetPressedButtons().Num() == 0 ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}
	// (The invitation took the press: the tiles under it do not.)
	if (Screen == EChaosImpactScreen::ModeSelect && bDojoInvite)
	{
		return FReply::Handled();
	}
	if (!IsMenuMouseAllowed(this))
	{
		PressedIndex = INDEX_NONE;
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const int32 Released = HitTestEntry(InGeometry, InMouseEvent.GetScreenSpacePosition());
		const bool bActivate = PressedIndex != INDEX_NONE && PressedIndex == Released;
		PressedIndex = INDEX_NONE;
		// A rules row: a click on its left half (the ◀ side of its value) goes back a step, on its right half on.
		AChaosImpactPlayerController* RulesController = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
		if (bActivate && Screen == EChaosImpactScreen::MatchRules && !bModePicker && !bBallSwitch && (Released <= 3 || Released == 7 || Released == 8) && Released != 1
			&& Entries.IsValidIndex(Released) && RulesController)
		{
			SelectedIndex = Released;
			if (!Entries[Released].bDisabled)
			{
				const FSlateRect& Row = Entries[Released].Rect;
				const float ValueMid = Row.Left + (Row.Right - Row.Left) * 0.3f + (Row.Right - Row.Left) * 0.7f * 0.5f;
				const FVector2D Point = ToDesignPoint(InGeometry, InMouseEvent.GetScreenSpacePosition());
				RulesController->AdjustMatchRule(Released == 7 ? 4 : Released == 8 ? 5 : Released, Point.X < ValueMid ? -1 : 1);
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiValue);
				BuildEntries();
			}
			return FReply::Handled().ReleaseMouseCapture();
		}
		if (bActivate)
		{
			SelectedIndex = Released;
			bPointerConfirm = true;
			ConfirmSelection();
			bPointerConfirm = false;
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

void UChaosImpactMenuWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	PressedIndex = INDEX_NONE;
}

// ---------------------------------------------------------------------------------------------------- スマホをつなぐ

void UChaosImpactMenuWidget::SetPhonePanel(const bool bOpen)
{
	if (bOpen)
	{
		if (UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(this))
		{
			Pads->Start();
		}
		PhonePanelAt = FPlatformTime::Seconds();
	}
	bPhonePanel = bOpen;
	RefreshEntries();
	SelectedIndex = bOpen && Screen != EChaosImpactScreen::ModeSelect ? 0
		: FMath::Max(0, Entries.IndexOfByPredicate([](const FMenuEntry& Entry) { return Entry.Detail == TEXT("phone"); }));
	ChaosImpactSfx::Play2D(GetOwningPlayer(), bOpen ? EChaosImpactSfx::UiSelect : EChaosImpactSfx::UiBack);
}

void UChaosImpactMenuWidget::PaintPhonePanel(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	namespace CP = ChaosImpactPaint;
	const UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(this);
	const float In = EaseOut(static_cast<float>(FPlatformTime::Seconds() - PhonePanelAt) / 0.25f);
	const CP::FPainter Veil{Design, Elements, Layer, In};
	Veil.Box(0.0f, 0.0f, 1600.0f, 900.0f, FLinearColor(0.0f, 0.004f, 0.02f, 0.86f));
	const CP::FPainter P{Design, Elements, Layer + 1, In};
	const CP::FPainter Up = CP::HudAbove(P, 1);
	const float X0 = 200.0f, Y0 = 96.0f, W = 1200.0f, H = 710.0f;
	CP::RoundedBox(P, X0, Y0 + (1.0f - In) * 30.0f, W, H, 26.0f, FLinearColor(0.012f, 0.02f, 0.05f, 0.97f));
	P.Box(X0 + 30.0f, Y0, W - 60.0f, 4.0f, Ice);
	CP::HudText3D(Up, TEXT("スマホをコントローラーにする"), X0 + 40.0f, Y0 + 24.0f, 40.0f, Paper, CP::ETextAlign::Left);
	Up.Text(TEXT("3台まで・アプリは要りません（ブラウザで動きます）"), X0 + 40.0f, Y0 + 92.0f, 19.0f, WithAlpha(Paper, 0.7f), CP::ETextAlign::Left, TEXT("Bold"));
	// The QR code: white round it (a reader needs the quiet edge), dark modules square.
	const float QrSide = 400.0f;
	const float QrX = X0 + 50.0f, QrY = Y0 + 130.0f;
	CP::RoundedBox(Up, QrX, QrY, QrSide, QrSide, 18.0f, FLinearColor::White);
	if (Pads && Pads->IsRunning() && Pads->GetQr().Size > 0)
	{
		const ChaosImpactQr::FCode& Code = Pads->GetQr();
		const float Quiet = 4.0f;
		const float Module = QrSide / (Code.Size + Quiet * 2.0f);
		const CP::FPainter Dots = CP::HudAbove(P, 2);
		for (int32 Y = 0; Y < Code.Size; ++Y)
		{
			for (int32 X = 0; X < Code.Size; ++X)
			{
				if (Code.IsDark(X, Y))
				{
					// (A hair over each module's size: no seams between neighbours.)
					Dots.Box(QrX + (Quiet + X) * Module, QrY + (Quiet + Y) * Module, Module + 0.6f, Module + 0.6f, FLinearColor::Black);
				}
			}
		}
		const FString Url = Pads->GetJoinUrl();
		Up.Text(Url, QrX + QrSide * 0.5f, QrY + QrSide + 14.0f, CP::HudFit(Url, 18.0f, QrSide + 40.0f, TEXT("Bold")), Ice, CP::ETextAlign::Center, TEXT("Bold"));
		// For a phone already on another PC: its 「別のPCにつなげる」 takes this code.
		const FString CodeLine = FString::Printf(TEXT("接続コード %s"), *Pads->GetConnectCode());
		Up.Text(CodeLine, QrX + QrSide * 0.5f, QrY + QrSide + 42.0f, CP::HudFit(CodeLine, 20.0f, QrSide + 40.0f, TEXT("Black")), Gold, CP::ETextAlign::Center, TEXT("Black"));
	}
	else
	{
		CP::HudAbove(P, 2).Text(TEXT("ネットワークが見つかりません"), QrX + QrSide * 0.5f, QrY + QrSide * 0.5f - 14.0f, 22.0f, Ink, CP::ETextAlign::Center, TEXT("Black"));
	}
	// How: three steps.
	const float TX = X0 + 500.0f;
	const bool bOnModeMenu = Screen == EChaosImpactScreen::ModeSelect;
	const TCHAR* Steps[] = {TEXT("スマホをこのPCと同じWi-Fiにつなぐ"), TEXT("スマホのカメラでQRコードを読み取る"),
		bOnModeMenu ? TEXT("「タップしてはじめる」→ 人数選択でどれかボタンを押して参加") : TEXT("「タップしてはじめる」→ どれかボタンで参加")};
	for (int32 Step = 0; Step < 3; ++Step)
	{
		const float Y = Y0 + 140.0f + Step * 58.0f;
		Up.Disc(FVector2D(TX + 18.0f, Y + 16.0f), 17.0f, Gold);
		CP::HudAbove(P, 2).Text(FString::FromInt(Step + 1), TX + 18.0f, Y + 3.0f, 21.0f, Ink, CP::ETextAlign::Center, TEXT("Black"));
		Up.Text(Steps[Step], TX + 48.0f, Y + 2.0f, CP::HudFit(Steps[Step], 23.0f, W - 560.0f, TEXT("Bold")), Paper, CP::ETextAlign::Left, TEXT("Bold"));
	}
	// The three phones' places.
	const float RowY = Y0 + 330.0f;
	Up.Text(TEXT("つないだスマホ"), TX, RowY, 20.0f, WithAlpha(Paper, 0.75f), CP::ETextAlign::Left, TEXT("Black"));
	for (int32 PhoneSlot = 0; PhoneSlot < UChaosImpactPhonePadSubsystem::MaxPhones; ++PhoneSlot)
	{
		const UChaosImpactPhonePadSubsystem::FPhoneStatus Phone = Pads ? Pads->GetPhone(PhoneSlot) : UChaosImpactPhonePadSubsystem::FPhoneStatus();
		const float Y = RowY + 36.0f + PhoneSlot * 62.0f;
		const bool bOn = Phone.bInUse && Phone.bConnected;
		CP::RoundedBox(Up, TX, Y, W - 560.0f, 52.0f, 12.0f, bOn ? FLinearColor(0.05f, 0.12f, 0.22f, 1.0f) : FLinearColor(0.03f, 0.04f, 0.08f, 1.0f));
		const CP::FPainter Row = CP::HudAbove(P, 2);
		Row.Box(TX, Y + 8.0f, 5.0f, 36.0f, bOn ? Ice : Muted);
		Row.Text(FString::Printf(TEXT("スマホ %d"), PhoneSlot + 1), TX + 22.0f, Y + 12.0f, 21.0f, bOn ? Paper : Muted, CP::ETextAlign::Left, TEXT("Black"));
		const FString State = !Phone.bInUse ? FString(TEXT("まだつながっていません"))
			: !Phone.bConnected ? FString(TEXT("つなぎ直し待ち"))
			: Phone.PlayerIndex >= 0 && Phone.PlayerIndex < (Cast<AChaosImpactPlayerController>(GetOwningPlayer()) ? Cast<AChaosImpactPlayerController>(GetOwningPlayer())->GetRequestedLocalPlayerCount() : 4) ? FString::Printf(TEXT("%dP として参加中"), Phone.PlayerIndex + 1)
			: bOnModeMenu ? FString(TEXT("つながりました"))
			: FString(TEXT("つながりました・ボタンを押すと参加"));
		Row.Text(State, TX + W - 580.0f, Y + 14.0f, CP::HudFit(State, 19.0f, W - 760.0f, TEXT("Bold")), bOn ? Gold : Muted, CP::ETextAlign::Right, TEXT("Bold"));
	}
	const FString Note = TEXT("はじめてのときにWindowsのファイアウォールの確認が出たら「アクセスを許可する」を押してください");
	Up.Text(Note, X0 + 40.0f, Y0 + H - 70.0f, CP::HudFit(Note, 16.0f, 780.0f, TEXT("Bold")), WithAlpha(Paper, 0.6f), CP::ETextAlign::Left, TEXT("Bold"));
	// とじる (its entry lies under the panel: drawn here, lit as the one choice).
	const float Pulse = 0.6f + 0.4f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 5.0f);
	CP::RoundedBox(Up, 1080.0f, 716.0f, 250.0f, 60.0f, 14.0f, FLinearColor(0.07f, 0.1f, 0.2f, 1.0f));
	CP::HudAbove(P, 2).Outline(1080.0f, 716.0f, 250.0f, 60.0f, WithAlpha(Gold, Pulse), 3.0f);
	CP::HudAbove(P, 2).Text(TEXT("とじる"), 1205.0f, 730.0f, 26.0f, Paper, CP::ETextAlign::Center, TEXT("Black"));
}
