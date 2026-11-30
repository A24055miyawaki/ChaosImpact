#include "ChaosImpactAchievementToast.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactProfileCard.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactSfx.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SLeafWidget.h"

namespace
{
	constexpr float ShowSeconds = 4.2f;

	FName GShownId;
	double GShownAt = -1.0;
	/** Seconds the card has been on screen (a level's loading, the game held, does not count) and when it was last drawn. */
	float GShownAge = -1.0f;
	double GLastPaint = 0.0;
	FDelegateHandle GMapHook;

	class SChaosImpactAchievementToast : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SChaosImpactAchievementToast) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&)
		{
			SetVisibility(EVisibility::HitTestInvisible);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1.0, 1.0); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
			const int32 Layer, const FWidgetStyle&, bool) const override
		{
			using namespace ChaosImpactPaint;
			const double Clock = FPlatformTime::Seconds();
			if (GShownAge >= 0.0f)
			{
				GShownAge += static_cast<float>(FMath::Min(Clock - GLastPaint, 0.1));
			}
			GLastPaint = Clock;
			const float Age = GShownAge;
			const FChaosImpactAchievement* A = ChaosImpactRecords::FindAchievement(GShownId);
			const FVector2f Size = Geometry.GetLocalSize();
			if (!A || GShownAt < 0.0 || Age < 0.0f || Age > ShowSeconds || Size.X < 1.0f || Size.Y < 1.0f)
			{
				return Layer;
			}
			// The same card as a stage clear's notices: slides in from the right, goes after a few seconds.
			const float S = FMath::Clamp(FMath::Min(Size.X / 1600.0f, Size.Y / 900.0f), 0.42f, 1.4f);
			const FGeometry Corner = MakeAnchor(Geometry, Size.X - 24.0f * S, 90.0f * S, S);
			const float In = EaseOut(Age / 0.3f) * (1.0f - FMath::Clamp((Age - (ShowSeconds - 0.4f)) / 0.4f, 0.0f, 1.0f));
			if (In <= 0.0f)
			{
				return Layer;
			}
			constexpr float CardW = 420.0f;
			constexpr float CardH = 78.0f;
			const float X = -CardW + (1.0f - In) * 60.0f;
			const float Y = 0.0f;
			const FPainter C{Corner, Elements, Layer + 1, In};
			RoundedBox(C, X + 6.0f, Y + 8.0f, CardW, CardH, 14.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.4f));
			RoundedBox(HudAbove(C, 1), X, Y, CardW, CardH, 14.0f, FLinearColor(0.02f, 0.024f, 0.05f, 0.94f));
			RoundedBox(HudAbove(C, 2), X, Y, 7.0f, CardH, 4.0f, Gold);
			ChaosImpactProfileCard::PaintMedal(HudAbove(C, 3), FVector2D(X + 46.0f, Y + CardH * 0.5f), 28.0f, A->Tier, true, Age);
			const FPainter Words = HudAbove(C, 6);
			Words.Text(TEXT("実績達成！"), X + 90.0f, Y + 8.0f, 14.0f, Gold, ETextAlign::Left, TEXT("Black"));
			Words.Text(A->Title, X + 90.0f, Y + 26.0f, HudFit(A->Title, 21.0f, CardW - 110.0f, TEXT("Black")), Paper, ETextAlign::Left, TEXT("Black"));
			Words.Text(A->Description, X + 90.0f, Y + 54.0f, HudFit(A->Description, 13.0f, CardW - 110.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f),
				ETextAlign::Left, TEXT("Bold"));
			return Layer + 12;
		}
	};

	TSharedPtr<SChaosImpactAchievementToast> GWidget;

	void Attach()
	{
		if (!GEngine || !GEngine->GameViewport)
		{
			return;
		}
		if (!GWidget.IsValid())
		{
			GWidget = SNew(SChaosImpactAchievementToast);
		}
		GEngine->GameViewport->RemoveViewportWidgetContent(GWidget.ToSharedRef());
		// (Over everything but the frame counter.)
		GEngine->GameViewport->AddViewportWidgetContent(GWidget.ToSharedRef(), 99000);
	}
}

namespace ChaosImpactAchievementToast
{
	void Show(const UWorld* World, const FName Id)
	{
		GShownId = Id;
		GShownAt = FPlatformTime::Seconds();
		GShownAge = 0.0f;
		GLastPaint = GShownAt;
		Attach();
		ChaosImpactSfx::Play2D(World, EChaosImpactSfx::RecAchievement);
		if (!GMapHook.IsValid())
		{
			// A new level takes the viewport's widgets away: put the card back while it is still up.
			GMapHook = FCoreUObjectDelegates::PostLoadMapWithWorld.AddLambda([](UWorld*)
			{
				if (GShownAge >= 0.0f && GShownAge < ShowSeconds)
				{
					Attach();
				}
			});
		}
	}

	double GetShownAge()
	{
		return GShownAge;
	}
}
