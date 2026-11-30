#include "ChaosImpactProfileCard.h"
#include "ChaosImpactShop.h"
#include "Rendering/DrawElements.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactMatchTypes.h"
#include "ChaosImpactSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactCollectionPaint.h"
#include "ChaosImpactRecords.h"
#include "Dom/JsonObject.h"

using namespace ChaosImpactPaint;

TSharedPtr<FJsonObject> FChaosImpactProfileCard::ToJson() const
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("icon"), Icon);
	Json->SetStringField(TEXT("title"), Title.IsNone() ? FString() : Title.ToString());
	TArray<TSharedPtr<FJsonValue>> Shown;
	for (const FName& Id : Showcase)
	{
		Shown.Add(MakeShared<FJsonValueString>(Id.ToString()));
	}
	Json->SetArrayField(TEXT("show"), Shown);
	Json->SetNumberField(TEXT("fav"), Favorite);
	Json->SetNumberField(TEXT("favlv"), FavoriteLevel);
	Json->SetNumberField(TEXT("bg"), Background);
	Json->SetNumberField(TEXT("games"), Matches);
	Json->SetNumberField(TEXT("wins"), Wins);
	Json->SetNumberField(TEXT("ko"), Knockouts);
	Json->SetNumberField(TEXT("ach"), Achievements);
	return Json;
}

FChaosImpactProfileCard FChaosImpactProfileCard::FromJson(const TSharedPtr<FJsonObject>& Json)
{
	FChaosImpactProfileCard Card;
	if (!Json.IsValid() || !Json->HasField(TEXT("icon")))
	{
		return Card;
	}
	Card.bValid = true;
	Card.Icon = static_cast<uint16>(Json->GetIntegerField(TEXT("icon")));
	const FString Title = Json->GetStringField(TEXT("title"));
	Card.Title = Title.IsEmpty() ? NAME_None : FName(*Title);
	const TArray<TSharedPtr<FJsonValue>>* Shown = nullptr;
	if (Json->TryGetArrayField(TEXT("show"), Shown))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Shown)
		{
			if (Card.Showcase.Num() < 3 && Value.IsValid() && !Value->AsString().IsEmpty())
			{
				Card.Showcase.Add(FName(*Value->AsString()));
			}
		}
	}
	Card.Favorite = static_cast<uint8>(FMath::Clamp(static_cast<int32>(Json->GetIntegerField(TEXT("fav"))), 0, ChaosImpactRecords::CharacterCount() - 1));
	Card.FavoriteLevel = static_cast<uint8>(FMath::Clamp(static_cast<int32>(Json->GetIntegerField(TEXT("favlv"))), 1, ChaosImpactRecords::MaxLevel));
	Card.Background = static_cast<uint8>(FMath::Clamp(static_cast<int32>(Json->GetIntegerField(TEXT("bg"))), 0, ChaosImpactProfileCard::BackgroundCount - 1));
	Card.Matches = Json->GetIntegerField(TEXT("games"));
	Card.Wins = Json->GetIntegerField(TEXT("wins"));
	Card.Knockouts = Json->GetIntegerField(TEXT("ko"));
	Card.Achievements = Json->GetIntegerField(TEXT("ach"));
	return Card;
}

bool FChaosImpactProfileCard::operator==(const FChaosImpactProfileCard& Other) const
{
	return bValid == Other.bValid && Name == Other.Name && Icon == Other.Icon && Title == Other.Title && Showcase == Other.Showcase
		&& Favorite == Other.Favorite && FavoriteLevel == Other.FavoriteLevel && Background == Other.Background && Matches == Other.Matches
		&& Wins == Other.Wins && Knockouts == Other.Knockouts && Achievements == Other.Achievements;
}

namespace
{
	FString Count(const int64 Value)
	{
		return FText::AsNumber(Value).ToString();
	}

	float Hash01(const float Seed)
	{
		return FMath::Frac(FMath::Sin(Seed * 12.9898f) * 43758.5453f);
	}

	/** The card's background design, over its whole rectangle. */
	/** A gradient across (left to right) or down (top to bottom) between two colours. */
	void PaintGradient(const FPainter& P, const FVector2D& Min, const float W, const float H, const FLinearColor& A, const FLinearColor& B, const bool bDown)
	{
		HudTriangles(P, {Min, Min + FVector2D(W, 0.0), Min + FVector2D(W, H), Min + FVector2D(0.0, H)},
			bDown ? TArray<FLinearColor>{A, A, B, B} : TArray<FLinearColor>{A, B, B, A}, {0, 1, 2, 0, 2, 3});
	}

	/** Small stars or flakes scattered (twinkling). */
	void PaintSparks(const FPainter& P, const FVector2D& Min, const float W, const float H, const int32 Count, const float Seed, const FLinearColor& Colour,
		const float Size, const float Time)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D At = Min + FVector2D(W * Hash01(Index * 3.1f + Seed), H * Hash01(Index * 5.7f + Seed + 1.0f));
			const float Twinkle = 0.45f + 0.55f * FMath::Sin(Time * (1.2f + Hash01(Index + Seed)) + Index);
			const float S = H * Size * (0.5f + Hash01(Index * 7.3f + Seed));
			const FPainter Glint{P.Geometry, P.Elements, P.Layer, P.Alpha * Twinkle};
			HudPoly(Glint, {At + FVector2D(0.0, -S), At + FVector2D(S * 0.22f, 0.0), At + FVector2D(0.0, S), At + FVector2D(-S * 0.22f, 0.0)}, SolidFill(Colour), 1);
			HudPoly(Glint, {At + FVector2D(-S, 0.0), At + FVector2D(0.0, -S * 0.22f), At + FVector2D(S, 0.0), At + FVector2D(0.0, S * 0.22f)}, SolidFill(Colour), 1);
		}
	}

	/** The 特別 and ショップ backgrounds (2026-11-25): drawn here, each its own. */
	void PaintExtraBackground(const FPainter& P, const FVector2D& Min, const float W, const float H, const int32 Design, const float Time)
	{
		const FPainter Up = HudAbove(P, 1);
		const FPainter Top = HudAbove(P, 2);
		const auto Diagonal = [&](const FLinearColor& Colour, const int32 Count, const float Seed)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float X = W * (0.1f + 0.85f * Hash01(Index + Seed)) + FMath::Fmod(Time * 14.0f, W * 0.1f);
				const float Wide = W * (0.02f + 0.05f * Hash01(Index * 2.0f + Seed));
				TArray<FVector2D> Band{Min + FVector2D(X, 0.0), Min + FVector2D(X + Wide, 0.0), Min + FVector2D(X + Wide - H * 0.5f, H), Min + FVector2D(X - H * 0.5f, H)};
				Band = HudClip(HudClip(Band, Min.X, true, true), Min.X + W, false, true);
				if (Band.Num() >= 3)
				{
					HudPoly(Up, Band, SolidFill(Colour), 1);
				}
			}
		};
		const FVector2D Mid = Min + FVector2D(W * 0.5f, H * 0.5f);
		switch (Design - ChaosImpactProfileCard::FirstSpecialBackground)
		{
		case 0:
		{
			// レインボー: the colours in bands down it, drifting.
			constexpr int32 Bands = 8;
			for (int32 Band = 0; Band < Bands; ++Band)
			{
				const float Hue = FMath::Frac(Band / static_cast<float>(Bands) + Time * 0.05f);
				const FLinearColor A = FLinearColor::MakeFromHSV8(static_cast<uint8>(Hue * 255.0f), 170, 235);
				const FLinearColor B2 = FLinearColor::MakeFromHSV8(static_cast<uint8>(FMath::Frac(Hue + 1.0f / Bands) * 255.0f), 170, 235);
				PaintGradient(P, Min + FVector2D(0.0, H * Band / Bands), W, H / Bands + 1.0f, A, B2, true);
			}
			Diagonal(FLinearColor(1.0f, 1.0f, 1.0f, 0.16f), 5, 21.0f);
			PaintSparks(Top, Min, W, H, 8, 3.0f, FLinearColor::White, 0.03f, Time);
			break;
		}
		case 1:
		{
			// 王冠の間: gold, rays from below, gold stars.
			PaintGradient(P, Min, W, H, FLinearColor(0.45f, 0.24f, 0.03f), FLinearColor(1.0f, 0.82f, 0.32f), true);
			const FVector2D From = Min + FVector2D(W * 0.5f, H * 1.1f);
			for (int32 Ray = 0; Ray < 12; ++Ray)
			{
				const float A0 = PI * (0.08f + Ray / 12.0f * 0.84f) + Time * 0.05f;
				const float A1 = A0 + 0.06f;
				TArray<FVector2D> Beam{From, From + FVector2D(-FMath::Cos(A0), -FMath::Sin(A0)) * W, From + FVector2D(-FMath::Cos(A1), -FMath::Sin(A1)) * W};
				Beam = HudClip(HudClip(Beam, Min.X, true, true), Min.X + W, false, true);
				if (Beam.Num() >= 3)
				{
					HudPoly(Up, Beam, SolidFill(FLinearColor(1.0f, 1.0f, 0.85f, 0.12f)), 1);
				}
			}
			for (int32 Star = 0; Star < 7; ++Star)
			{
				ChaosImpactCollectionPaint::PaintStar(Top, Min + FVector2D(W * Hash01(Star * 2.3f + 4.0f), H * (0.1f + 0.6f * Hash01(Star * 4.1f + 2.0f))),
					H * 0.04f, 2, Time, static_cast<float>(Star));
			}
			break;
		}
		case 2:
		{
			// ブラックホール: deep dark, rings drawn in round it, light falling in.
			HudPoly(P, {Min, Min + FVector2D(W, 0.0), Min + FVector2D(W, H), Min + FVector2D(0.0, H)},
				FHudFill{FLinearColor(0.12f, 0.04f, 0.22f), FLinearColor(0.04f, 0.01f, 0.09f), FLinearColor(0.0f, 0.0f, 0.02f)}, 8);
			const FVector2D Hole = Min + FVector2D(W * 0.72f, H * 0.5f);
			for (int32 Ring = 0; Ring < 7; ++Ring)
			{
				const float F = FMath::Frac(Ring / 7.0f - Time * 0.12f);
				Up.Ring(Hole, H * (0.08f + 0.7f * F), FLinearColor(0.75f, 0.45f, 1.0f, 0.35f * (1.0f - F)), 2.0f);
			}
			Top.Disc(Hole, H * 0.1f, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
			HudAbove(Top, 1).Ring(Hole, H * 0.105f, FLinearColor(1.0f, 0.7f, 1.0f, 0.8f), 2.0f);
			PaintSparks(Up, Min, W, H, 10, 9.0f, FLinearColor(0.85f, 0.75f, 1.0f), 0.02f, Time);
			break;
		}
		case 3:
		{
			// フュージョン: fire and ice meeting on a slant, a bright seam.
			HudPoly(P, {Min, Min + FVector2D(W * 0.62f, 0.0), Min + FVector2D(W * 0.38f, H), Min + FVector2D(0.0, H)},
				FHudFill{FLinearColor(1.0f, 0.6f, 0.15f), FLinearColor(0.85f, 0.18f, 0.05f), FLinearColor(0.3f, 0.03f, 0.02f)}, 8);
			HudPoly(P, {Min + FVector2D(W * 0.62f, 0.0), Min + FVector2D(W, 0.0), Min + FVector2D(W, H), Min + FVector2D(W * 0.38f, H)},
				FHudFill{FLinearColor(0.45f, 0.85f, 1.0f), FLinearColor(0.08f, 0.42f, 0.9f), FLinearColor(0.02f, 0.08f, 0.3f)}, 8);
			const float Glow = 0.6f + 0.4f * FMath::Sin(Time * 3.0f);
			HudStroke(Top, {Min + FVector2D(W * 0.62f, 0.0), Min + FVector2D(W * 0.38f, H)}, FLinearColor(1.0f, 1.0f, 1.0f, 0.7f * Glow), FMath::Max(2.0f, H * 0.02f));
			PaintSparks(Top, Min + FVector2D(W * 0.35f, 0.0), W * 0.3f, H, 6, 13.0f, FLinearColor::White, 0.03f, Time);
			break;
		}
		case 4:
		{
			// ネオングリッド: a dark floor of glowing lines going away.
			PaintGradient(P, Min, W, H, FLinearColor(0.08f, 0.0f, 0.15f), FLinearColor(0.0f, 0.0f, 0.03f), true);
			const float Horizon = H * 0.38f;
			for (int32 Line = 0; Line < 9; ++Line)
			{
				const float F = FMath::Frac(Line / 9.0f + Time * 0.15f);
				const float Y = Horizon + (H - Horizon) * F * F;
				Up.Box(static_cast<float>(Min.X), static_cast<float>(Min.Y) + Y, W, 1.5f, FLinearColor(1.0f, 0.2f, 0.8f, 0.25f + 0.5f * F));
			}
			for (int32 Line = -6; Line <= 6; ++Line)
			{
				HudStroke(Up, {Min + FVector2D(W * 0.5f + Line * W * 0.03f, Horizon), Min + FVector2D(W * 0.5f + Line * W * 0.16f, H)},
					FLinearColor(0.2f, 0.9f, 1.0f, 0.35f), 1.5f);
			}
			Up.Box(static_cast<float>(Min.X), static_cast<float>(Min.Y) + Horizon, W, 2.0f, FLinearColor(1.0f, 0.5f, 0.9f, 0.8f));
			break;
		}
		case 5:
		{
			// サクラ: pink, petals drifting down.
			PaintGradient(P, Min, W, H, FLinearColor(1.0f, 0.78f, 0.88f), FLinearColor(0.85f, 0.38f, 0.6f), true);
			for (int32 Petal = 0; Petal < 16; ++Petal)
			{
				const float Fall = FMath::Frac(Hash01(Petal * 1.7f) + Time * (0.05f + 0.04f * Hash01(Petal * 3.3f)));
				const FVector2D At = Min + FVector2D(W * FMath::Frac(Hash01(Petal * 2.9f) + 0.1f * FMath::Sin(Time + Petal)), H * Fall);
				const float S = H * (0.025f + 0.02f * Hash01(Petal * 5.1f));
				const float Spin = Time * 1.5f + Petal;
				const FVector2D Ax(FMath::Cos(Spin) * S, FMath::Sin(Spin) * S), Ay(-FMath::Sin(Spin) * S * 0.55f, FMath::Cos(Spin) * S * 0.55f);
				HudPoly(Up, {At - Ax, At + Ay, At + Ax, At - Ay}, SolidFill(FLinearColor(1.0f, 0.95f, 0.97f, 0.75f)), 1);
			}
			break;
		}
		default:
		{
			// ショップ: each its own colours (and a touch of its own).
			const int32 Shop = Design - ChaosImpactProfileCard::FirstShopBackground;
			struct FLook { FLinearColor A, B; FLinearColor Streak; int32 Extra; };
			static const FLook Looks[10] = {
				{FLinearColor(0.08f, 0.12f, 0.35f), FLinearColor(0.0f, 0.01f, 0.06f), FLinearColor(0.5f, 0.7f, 1.0f, 0.08f), 1},  // ミッドナイト
				{FLinearColor(0.55f, 0.06f, 0.18f), FLinearColor(0.14f, 0.0f, 0.04f), FLinearColor(1.0f, 0.6f, 0.7f, 0.08f), 0},  // ワインレッド
				{FLinearColor(0.12f, 0.45f, 0.2f), FLinearColor(0.02f, 0.12f, 0.05f), FLinearColor(0.7f, 1.0f, 0.7f, 0.08f), 0},  // フォレスト
				{FLinearColor(1.0f, 0.55f, 0.2f), FLinearColor(0.35f, 0.08f, 0.35f), FLinearColor(1.0f, 0.9f, 0.6f, 0.1f), 2},    // サンセット
				{FLinearColor(0.55f, 1.0f, 0.85f), FLinearColor(0.1f, 0.5f, 0.5f), FLinearColor(1.0f, 1.0f, 1.0f, 0.14f), 0},     // ミント
				{FLinearColor(0.75f, 0.75f, 0.78f), FLinearColor(0.08f, 0.08f, 0.1f), FLinearColor(1.0f, 1.0f, 1.0f, 0.12f), 0},  // モノクロ
				{FLinearColor(0.02f, 0.06f, 0.14f), FLinearColor(0.0f, 0.0f, 0.03f), FLinearColor(0.4f, 1.0f, 0.7f, 0.0f), 3},    // オーロラ
				{FLinearColor(0.05f, 0.08f, 0.3f), FLinearColor(0.0f, 0.0f, 0.05f), FLinearColor(1.0f, 1.0f, 1.0f, 0.0f), 4},     // 星空
				{FLinearColor(0.35f, 0.04f, 0.02f), FLinearColor(0.06f, 0.0f, 0.0f), FLinearColor(1.0f, 0.5f, 0.1f, 0.0f), 5},    // 溶岩
				{FLinearColor(0.06f, 0.05f, 0.03f), FLinearColor(0.0f, 0.0f, 0.0f), FLinearColor(1.0f, 0.85f, 0.4f, 0.0f), 6},    // 金箔
			};
			const FLook& Look = Looks[FMath::Clamp(Shop, 0, 9)];
			PaintGradient(P, Min, W, H, Look.A, Look.B, Look.Extra == 2);
			if (Look.Streak.A > 0.0f)
			{
				Diagonal(Look.Streak, 5, 30.0f + Shop);
			}
			switch (Look.Extra)
			{
			case 1:
				PaintSparks(Top, Min, W, H, 10, 41.0f, FLinearColor(0.8f, 0.9f, 1.0f), 0.018f, Time);
				break;
			case 2:
				Up.Disc(Min + FVector2D(W * 0.75f, H * 0.62f), H * 0.2f, FLinearColor(1.0f, 0.85f, 0.45f, 0.85f));
				Up.Box(static_cast<float>(Min.X), static_cast<float>(Min.Y) + H * 0.78f, W, H * 0.22f, FLinearColor(0.2f, 0.04f, 0.2f, 0.6f));
				break;
			case 3:
				// Curtains of light waving.
				for (int32 Band = 0; Band < 3; ++Band)
				{
					TArray<FVector2D> Points;
					TArray<FLinearColor> Colours;
					TArray<SlateIndex> Indexes;
					constexpr int32 Steps = 16;
					const FLinearColor Colour = Band == 1 ? FLinearColor(0.7f, 0.4f, 1.0f, 0.35f) : FLinearColor(0.3f, 1.0f, 0.6f, 0.4f);
					for (int32 Step = 0; Step <= Steps; ++Step)
					{
						const float F = static_cast<float>(Step) / Steps;
						const float Y = H * (0.25f + 0.12f * Band + 0.08f * FMath::Sin(F * 6.0f + Time * 0.8f + Band * 2.0f));
						Points.Add(Min + FVector2D(W * F, Y));
						Colours.Add(Colour);
						Points.Add(Min + FVector2D(W * F, Y + H * 0.3f));
						Colours.Add(FLinearColor(Colour.R, Colour.G, Colour.B, 0.0f));
						if (Step > 0)
						{
							const SlateIndex I = static_cast<SlateIndex>(Step * 2);
							Indexes.Append({static_cast<SlateIndex>(I - 2), static_cast<SlateIndex>(I - 1), I, static_cast<SlateIndex>(I - 1), static_cast<SlateIndex>(I + 1), I});
						}
					}
					HudTriangles(Up, Points, Colours, Indexes);
				}
				PaintSparks(Top, Min, W, H, 6, 51.0f, FLinearColor::White, 0.012f, Time);
				break;
			case 4:
				PaintSparks(Top, Min, W, H, 26, 61.0f, FLinearColor::White, 0.014f, Time);
				Up.Disc(Min + FVector2D(W * 0.82f, H * 0.28f), H * 0.12f, FLinearColor(1.0f, 0.97f, 0.8f, 0.95f));
				Up.Disc(Min + FVector2D(W * 0.85f, H * 0.25f), H * 0.11f, Look.A);
				break;
			case 5:
				for (int32 Crack = 0; Crack < 9; ++Crack)
				{
					const FVector2D From = Min + FVector2D(W * Hash01(Crack * 2.1f + 70.0f), H * Hash01(Crack * 3.7f + 71.0f));
					const FVector2D To = From + FVector2D((Hash01(Crack * 5.3f) - 0.5f) * W * 0.3f, (Hash01(Crack * 6.1f) - 0.5f) * H * 0.5f);
					const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * 2.0f + Crack);
					HudStroke(Up, {From, (From + To) * 0.5f + FVector2D(H * 0.05f, 0.0), To}, FLinearColor(1.0f, 0.45f + 0.3f * Pulse, 0.05f, 0.85f), FMath::Max(1.5f, H * 0.012f));
				}
				break;
			case 6:
				for (int32 Flake = 0; Flake < 22; ++Flake)
				{
					const FVector2D At = Min + FVector2D(W * Hash01(Flake * 1.9f + 80.0f), H * Hash01(Flake * 2.7f + 81.0f));
					const float S = H * (0.02f + 0.03f * Hash01(Flake * 3.9f));
					const float Shine = 0.5f + 0.5f * FMath::Sin(Time * 1.6f + Flake);
					HudPoly(Up, {At, At + FVector2D(S, S * 0.3f), At + FVector2D(S * 0.6f, S), At + FVector2D(-S * 0.2f, S * 0.7f)},
						SolidFill(FLinearColor(1.0f, 0.78f + 0.15f * Shine, 0.3f, 0.85f)), 1);
				}
				break;
			default:
				break;
			}
			break;
		}
		}
		(void)Mid;
	}

	void PaintBackground(const FPainter& P, const FVector2D& Min, const float W, const float H, const int32 Design, const float Time)
	{
		if (Design >= ChaosImpactProfileCard::FirstSpecialBackground && !ChaosImpactProfileCard::GetBackgroundPicture(Design))
		{
			// (Drawn only while its picture is missing.)
			PaintExtraBackground(P, Min, W, H, Design, Time);
			return;
		}
		if (const FSlateBrush* Picture = Design >= ChaosImpactProfileCard::DrawnBackgrounds ? ChaosImpactProfileCard::GetBackgroundPicture(Design) : nullptr)
		{
			// A stage's picture: cut to the card's shape from its middle, darker toward the words on the left and at the foot.
			FSlateBrush Cut = *Picture;
			const float PictureAspect = 16.0f / 9.0f;
			const float Aspect = W / FMath::Max(H, 1.0f);
			const float Keep = FMath::Clamp(PictureAspect / Aspect, 0.05f, 1.0f);
			Cut.SetUVRegion(Aspect >= PictureAspect ? FBox2f(FVector2f(0.0f, 0.5f - Keep * 0.5f), FVector2f(1.0f, 0.5f + Keep * 0.5f))
				: FBox2f(FVector2f(0.5f - 0.5f * Aspect / PictureAspect, 0.0f), FVector2f(0.5f + 0.5f * Aspect / PictureAspect, 1.0f)));
			FSlateDrawElement::MakeBox(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(Min))), &Cut,
				ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha));
			const FLinearColor Deep(0.0f, 0.01f, 0.05f, 0.72f), Light(0.0f, 0.01f, 0.05f, 0.18f);
			HudTriangles(HudAbove(P, 1), {Min, Min + FVector2D(W, 0.0), Min + FVector2D(W, H), Min + FVector2D(0.0, H)}, {Deep, Light, Light, Deep},
				{0, 1, 2, 0, 2, 3});
			const FLinearColor Foot(0.0f, 0.01f, 0.05f, 0.6f), Clear(0.0f, 0.01f, 0.05f, 0.0f);
			HudTriangles(HudAbove(P, 2), {Min + FVector2D(0.0, H * 0.55f), Min + FVector2D(W, H * 0.55f), Min + FVector2D(W, H), Min + FVector2D(0.0, H)},
				{Clear, Clear, Foot, Foot}, {0, 1, 2, 0, 2, 3});
			return;
		}
		const TArray<FVector2D> Rect{Min, Min + FVector2D(W, 0.0), Min + FVector2D(W, H), Min + FVector2D(0.0, H)};
		const FPainter Up = HudAbove(P, 1);
		const auto Streaks = [&](const FLinearColor& Color, const int32 Count, const float Seed)
		{
			// Leaning light streaks across it (clipped to the card).
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float X = W * (0.15f + 0.8f * Hash01(Index + Seed)) + FMath::Fmod(Time * 18.0f, W * 0.1f);
				const float Wide = W * (0.02f + 0.05f * Hash01(Index * 2.0f + Seed));
				TArray<FVector2D> Band{Min + FVector2D(X, 0.0), Min + FVector2D(X + Wide, 0.0), Min + FVector2D(X + Wide - H * 0.5f, H),
					Min + FVector2D(X - H * 0.5f, H)};
				Band = HudClip(HudClip(Band, Min.X, true, true), Min.X + W, false, true);
				if (Band.Num() >= 3)
				{
					HudPoly(Up, Band, SolidFill(Color), 1);
				}
			}
		};
		switch (Design)
		{
		case 1:
			HudPoly(P, Rect, FHudFill{FLinearColor(0.35f, 0.78f, 1.0f), FLinearColor(0.06f, 0.36f, 0.85f), FLinearColor(0.02f, 0.1f, 0.35f)}, 8);
			Streaks(FLinearColor(1.0f, 1.0f, 1.0f, 0.12f), 5, 1.0f);
			break;
		case 2:
			HudPoly(P, Rect, FHudFill{FLinearColor(1.0f, 0.62f, 0.15f), FLinearColor(0.88f, 0.16f, 0.08f), FLinearColor(0.3f, 0.02f, 0.06f)}, 8);
			Streaks(FLinearColor(1.0f, 0.95f, 0.6f, 0.12f), 5, 2.0f);
			break;
		case 3:
		{
			HudPoly(P, Rect, FHudFill{FLinearColor(0.25f, 0.12f, 0.5f), FLinearColor(0.1f, 0.06f, 0.28f), FLinearColor(0.03f, 0.02f, 0.1f)}, 8);
			for (int32 Star = 0; Star < 14; ++Star)
			{
				const FVector2D At = Min + FVector2D(W * Hash01(Star * 3.0f), H * Hash01(Star * 5.0f + 1.0f));
				const float Twinkle = 0.5f + 0.5f * FMath::Sin(Time * (1.5f + Hash01(Star)) + Star);
				ChaosImpactCollectionPaint::PaintStar(FPainter{P.Geometry, P.Elements, P.Layer + 1, P.Alpha * (0.15f + 0.3f * Twinkle)}, At,
					H * (0.025f + 0.03f * Hash01(Star * 7.0f)), 1, Time, static_cast<float>(Star));
			}
			break;
		}
		case 4:
		{
			HudPoly(P, Rect, FHudFill{FLinearColor(1.0f, 0.9f, 0.5f), FLinearColor(0.95f, 0.66f, 0.14f), FLinearColor(0.45f, 0.24f, 0.03f)}, 8);
			Streaks(FLinearColor(1.0f, 1.0f, 0.9f, 0.18f), 4, 3.0f);
			// A sheen passing over it.
			const float Sweep = FMath::Frac(Time / 3.0f);
			const float X = -W * 0.3f + W * 1.6f * Sweep;
			TArray<FVector2D> Band{Min + FVector2D(X, 0.0), Min + FVector2D(X + W * 0.12f, 0.0), Min + FVector2D(X + W * 0.12f - H * 0.4f, H),
				Min + FVector2D(X - H * 0.4f, H)};
			Band = HudClip(HudClip(Band, Min.X, true, true), Min.X + W, false, true);
			if (Band.Num() >= 3)
			{
				HudPoly(HudAbove(P, 2), Band, SolidFill(FLinearColor(1.0f, 1.0f, 1.0f, 0.22f)), 1);
			}
			break;
		}
		case 5:
		{
			// カオス: the rainbow flowing across it, glitter here and there.
			TArray<FVector2D> Points;
			TArray<FLinearColor> Colors;
			TArray<SlateIndex> Indexes;
			constexpr int32 Bands = 10;
			for (int32 Band = 0; Band <= Bands; ++Band)
			{
				const float F = static_cast<float>(Band) / Bands;
				const float Hue = FMath::Frac(F * 0.8f + Time * 0.08f);
				const FLinearColor Colour = FLinearColor::MakeFromHSV8(static_cast<uint8>(Hue * 255.0f), 150, 225);
				Points.Add(Min + FVector2D(W * F, 0.0));
				Colors.Add(Colour);
				Points.Add(Min + FVector2D(W * F, H));
				Colors.Add(Colour * 0.55f + FLinearColor(0.0f, 0.0f, 0.05f, 0.45f));
				if (Band > 0)
				{
					const SlateIndex B = static_cast<SlateIndex>(Band * 2);
					Indexes.Append({static_cast<SlateIndex>(B - 2), static_cast<SlateIndex>(B - 1), B, static_cast<SlateIndex>(B - 1), static_cast<SlateIndex>(B + 1), B});
				}
			}
			HudTriangles(P, Points, Colors, Indexes);
			Streaks(FLinearColor(1.0f, 1.0f, 1.0f, 0.14f), 4, 5.0f);
			for (int32 Spark = 0; Spark < 6; ++Spark)
			{
				const float Cycle = FMath::Frac(Time * 0.6f + Spark * 0.17f);
				const float Seed = FMath::FloorToFloat(Time * 0.6f + Spark * 0.17f) + Spark * 11.0f;
				const FVector2D At = Min + FVector2D(W * Hash01(Seed), H * Hash01(Seed * 1.3f));
				const float S = H * 0.05f * FMath::Sin(Cycle * PI);
				const FPainter Glint = HudAbove(P, 3);
				HudPoly(Glint, {At + FVector2D(0.0, -S), At + FVector2D(S * 0.18f, 0.0), At + FVector2D(0.0, S), At + FVector2D(-S * 0.18f, 0.0)}, SolidFill(FLinearColor::White), 1);
				HudPoly(Glint, {At + FVector2D(-S, 0.0), At + FVector2D(0.0, -S * 0.18f), At + FVector2D(S, 0.0), At + FVector2D(0.0, S * 0.18f)}, SolidFill(FLinearColor::White), 1);
			}
			break;
		}
		default:
			HudPoly(P, Rect, FHudFill{FLinearColor(0.14f, 0.18f, 0.4f), FLinearColor(0.06f, 0.08f, 0.2f), FLinearColor(0.02f, 0.02f, 0.07f)}, 8);
			Streaks(FLinearColor(0.4f, 0.6f, 1.0f, 0.07f), 5, 0.0f);
			break;
		}
	}
}

namespace ChaosImpactProfileCard
{
	FString GetOwnName(const UObject* WorldContext)
	{
		// The ニックネーム chosen for online play; none yet: プレイヤー (never the machine's own name).
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
		const UChaosImpactSessionSubsystem* Sessions = Game ? Game->GetSubsystem<UChaosImpactSessionSubsystem>() : nullptr;
		return Sessions && Sessions->HasSavedPlayerName() ? Sessions->GetPlayerName() : FString();
	}

	FChaosImpactProfileCard MakeOwn(const FString& Name)
	{
		const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		FChaosImpactProfileCard Card;
		Card.bValid = true;
		Card.Name = Name;
		const int32 Favorite = R.CardFavorite >= 0 && R.CardFavorite < ChaosImpactRecords::CharacterCount() ? R.CardFavorite : R.GetMostPlayed();
		Card.Favorite = static_cast<uint8>(Favorite);
		Card.FavoriteLevel = static_cast<uint8>(ChaosImpactRecords::GetCharacterLevel(Favorite));
		if (R.CardIcon == 0xFFFF)
		{
			// Not chosen: the favourite's face in the best frame it has.
			ChaosImpactCollectionPaint::FIcon Icon;
			Icon.Index = Favorite;
			Icon.Frame = ChaosImpactCollectionPaint::GetUnlockedFrame(Icon);
			Card.Icon = Icon.Pack();
		}
		else
		{
			// Chosen: its frame never better than it has earned (a frame lost to a reset is not shown).
			ChaosImpactCollectionPaint::FIcon Icon = ChaosImpactCollectionPaint::FIcon::Unpack(static_cast<uint16>(R.CardIcon));
			Icon.Frame = FMath::Min(Icon.Frame, ChaosImpactCollectionPaint::GetUnlockedFrame(Icon));
			Card.Icon = Icon.Pack();
		}
		Card.Title = R.HasAchievement(R.CardTitle) ? R.CardTitle : NAME_None;
		for (const FName& Id : R.CardShowcase)
		{
			if (Card.Showcase.Num() < 3 && !Id.IsNone() && R.HasAchievement(Id))
			{
				Card.Showcase.Add(Id);
			}
		}
		Card.Background = static_cast<uint8>(IsBackgroundUnlocked(R.CardBackground) ? R.CardBackground : 0);
		Card.Matches = static_cast<int32>(FMath::Min<int64>(R.Matches, MAX_int32));
		Card.Wins = static_cast<int32>(FMath::Min<int64>(R.Wins, MAX_int32));
		Card.Knockouts = static_cast<int32>(FMath::Min<int64>(R.Knockouts, MAX_int32));
		Card.Achievements = R.Achievements.Num();
		return Card;
	}

	FName GetRewardAchievement(const int32 Background)
	{
		// 特別: レインボー 伝説の連勝, 王冠の間 極めし者, ブラックホール 真・カオススマッチャー, フュージョン 合体マニア, ネオングリッド なんでも屋, サクラ 実績ハンター.
		static const TCHAR* const Rewards[SpecialBackgrounds] = {TEXT("streak_2"), TEXT("mastery_10"), TEXT("adv_chaos"), TEXT("dex_fusion_1"), TEXT("mode_all"), TEXT("ach_1")};
		const int32 Index = Background - FirstSpecialBackground;
		return Index >= 0 && Index < SpecialBackgrounds ? FName(Rewards[Index]) : NAME_None;
	}

	int32 GetBackgroundSection(const int32 Background)
	{
		return Background < DrawnBackgrounds ? 0 : Background < DrawnBackgrounds + VersusBackgrounds ? 1
			: Background < DrawnBackgrounds + VersusBackgrounds + AdventureBackgrounds ? 2 : Background < FirstSpecialBackground ? 3
			: Background < FirstShopBackground ? 4 : 5;
	}

	const TCHAR* GetBackgroundSectionName(const int32 Section)
	{
		static const TCHAR* const Names[BackgroundSections] = {TEXT("基本"), TEXT("VSステージ"), TEXT("アドベンチャー"), TEXT("ワールド"), TEXT("特別"), TEXT("ショップ")};
		return Names[FMath::Clamp(Section, 0, BackgroundSections - 1)];
	}

	FString GetBackgroundName(const int32 Background)
	{
		static const TCHAR* const Drawn[DrawnBackgrounds] = {TEXT("ナイト"), TEXT("アイス"), TEXT("ファイア"), TEXT("スターダスト"), TEXT("ゴールド"), TEXT("カオス")};
		if (Background < DrawnBackgrounds)
		{
			return Drawn[FMath::Max(0, Background)];
		}
		if (Background >= FirstSpecialBackground)
		{
			static const TCHAR* const Extra[SpecialBackgrounds + ShopBackgrounds] = {TEXT("レインボー"), TEXT("王冠の間"), TEXT("ブラックホール"),
				TEXT("フュージョン"), TEXT("ネオングリッド"), TEXT("サクラ"), TEXT("ミッドナイト"), TEXT("ワインレッド"), TEXT("フォレスト"), TEXT("サンセット"),
				TEXT("ミント"), TEXT("モノクロ"), TEXT("オーロラ"), TEXT("星空"), TEXT("溶岩"), TEXT("金箔"), TEXT("深海"), TEXT("夜桜"), TEXT("サイバー回路"),
				TEXT("ホログラム"), TEXT("ネビュラ"), TEXT("雷雲"), TEXT("氷の結晶"), TEXT("業火"), TEXT("キャンディ"), TEXT("チェッカーフラッグ"), TEXT("ビーチ"),
				TEXT("ステンドグラス"), TEXT("レトロウェーブ"), TEXT("プリズム")};
			return Extra[FMath::Clamp(Background - FirstSpecialBackground, 0, SpecialBackgrounds + ShopBackgrounds - 1)];
		}
		int32 Index = Background - DrawnBackgrounds;
		if (Index < ChaosImpactMatch::StageCount)
		{
			return FString::Printf(TEXT("VS %s"), *ChaosImpactMatch::GetStageLabel(Index));
		}
		Index -= ChaosImpactMatch::StageCount;
		if (Index < VersusBackgrounds - ChaosImpactMatch::StageCount)
		{
			return FString::Printf(TEXT("1v1 %s"), ChaosImpactMatch::GetDuelStageName(Index));
		}
		Index -= VersusBackgrounds - ChaosImpactMatch::StageCount;
		if (Index < AdventureBackgrounds)
		{
			const int32 Number = Index + 1;
			const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::GetStages().FindByPredicate([Number](const FChaosImpactSoloStageInfo& S) { return S.Number == Number; });
			return FString::Printf(TEXT("%s %s"), *ChaosImpactSolo::GetLabel(Number), Info ? Info->Name : TEXT(""));
		}
		Index -= AdventureBackgrounds;
		return FString::Printf(TEXT("ワールド%d"), FMath::Clamp(Index + 1, 1, WorldBackgrounds));
	}

	const FSlateBrush* GetBackgroundPicture(const int32 Background)
	{
		if (Background < DrawnBackgrounds || Background >= BackgroundCount)
		{
			return nullptr;
		}
		if (Background >= FirstSpecialBackground)
		{
			// (2026-11-25) The 特別 and ショップ ones are painted pictures (Scripts/Collection/make_backgrounds.py).
			const int32 Extra = Background - FirstSpecialBackground;
			const FString File = Extra < SpecialBackgrounds ? FString::Printf(TEXT("Special_%d.jpg"), Extra + 1)
				: FString::Printf(TEXT("Shop_%02d.jpg"), Extra - SpecialBackgrounds + 1);
			return ChaosImpactCollectionPaint::GetPicture(FString(TEXT("ChaosImpact/Backgrounds/")) + File);
		}
		int32 Index = Background - DrawnBackgrounds;
		FString File;
		if (Index < ChaosImpactMatch::StageCount)
		{
			File = FString::Printf(TEXT("VS_%d.jpg"), Index + 1);
		}
		else if ((Index -= ChaosImpactMatch::StageCount) < VersusBackgrounds - ChaosImpactMatch::StageCount)
		{
			File = FString::Printf(TEXT("Duel_%d.jpg"), Index + 1);
		}
		else if ((Index -= VersusBackgrounds - ChaosImpactMatch::StageCount) < AdventureBackgrounds)
		{
			File = FString::Printf(TEXT("Adv_%02d.jpg"), Index + 1);
		}
		else
		{
			File = FString::Printf(TEXT("World_%d.jpg"), Index - AdventureBackgrounds + 1);
		}
		return ChaosImpactCollectionPaint::GetPicture(FString(TEXT("ChaosImpact/Backgrounds/")) + File);
	}

	void PaintBackgroundArea(const FPainter& P, const FBox2D& Box, const int32 Background, const float Time)
	{
		PaintBackground(P, Box.Min, static_cast<float>(Box.GetSize().X), static_cast<float>(Box.GetSize().Y), Background, Time);
	}

	void PaintBackgroundTile(const FPainter& P, const FBox2D& Box, const int32 Background, const float Time)
	{
		const float W = static_cast<float>(Box.GetSize().X), H = static_cast<float>(Box.GetSize().Y);
		if (const FSlateBrush* Picture = GetBackgroundPicture(Background))
		{
			FSlateDrawElement::MakeBox(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(Box.Min))), Picture,
				ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha));
			return;
		}
		PaintBackground(P, Box.Min, W, H, Background, Time);
	}

	bool IsBackgroundUnlocked(const int32 Background)
	{
		const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		switch (Background)
		{
		case 0: return true;
		case 1: return R.Matches >= 10;
		case 2: return R.Wins >= 10;
		case 3: return R.Achievements.Num() >= 20;
		case 4:
		{
			int32 Golds = 0;
			for (const FChaosImpactAchievementRecord& A : R.Achievements)
			{
				const FChaosImpactAchievement* Def = ChaosImpactRecords::FindAchievement(A.Id);
				Golds += Def && Def->Tier >= 2 ? 1 : 0;
			}
			return Golds >= 10;
		}
		case 5:
		{
			for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
			{
				if (ChaosImpactRecords::GetCharacterLevel(Index) >= ChaosImpactRecords::MaxLevel)
				{
					return true;
				}
			}
			return false;
		}
		default: break;
		}
		// The stages' pictures: a match played there; an アドベンチャー stage (a world) cleared.
		const int32 Section = GetBackgroundSection(Background);
		if (Section == 1)
		{
			const int32 Stage = Background - DrawnBackgrounds;
			return R.StagePlays.IsValidIndex(Stage) && R.StagePlays[Stage] > 0;
		}
		if (Section == 2)
		{
			const int32 Stage = Background - DrawnBackgrounds - VersusBackgrounds;
			return ((R.StagesCleared >> Stage) & 1) != 0;
		}
		if (Section == 3)
		{
			const int32 World = Background - DrawnBackgrounds - VersusBackgrounds - AdventureBackgrounds;
			return ((R.WorldsCleared >> World) & 1) != 0;
		}
		if (Section == 4)
		{
			return R.HasAchievement(GetRewardAchievement(Background));
		}
		if (Section == 5)
		{
			const ChaosImpactShop::FItem* Item = ChaosImpactShop::FindBackgroundItem(Background);
			return Item && ChaosImpactShop::IsOwned(Item->Id);
		}
		return false;
	}

	FString GetBackgroundHint(const int32 Background)
	{
		switch (Background)
		{
		case 1: return TEXT("対戦を10試合あそぶと解放");
		case 2: return TEXT("対戦で10回1位になると解放");
		case 3: return TEXT("実績を20個達成すると解放");
		case 4: return TEXT("金の実績を10個達成すると解放");
		case 5: return TEXT("どれかのキャラの熟練度をLv10にすると解放");
		default: break;
		}
		const int32 Section = GetBackgroundSection(Background);
		return Section == 1 ? FString(TEXT("このステージで対戦すると解放"))
			: Section == 2 ? FString::Printf(TEXT("アドベンチャーの %s をクリアすると解放"), *GetBackgroundName(Background))
			: Section == 3 ? FString::Printf(TEXT("アドベンチャーの%sをクリアすると解放"), *GetBackgroundName(Background))
			: Section == 4 ? FString::Printf(TEXT("実績「%s」の報酬"), *ChaosImpactRecords::GetTitleText(GetRewardAchievement(Background)))
			: Section == 5 ? FString::Printf(TEXT("ショップで買える（%d コイン）"), ChaosImpactShop::FindBackgroundItem(Background) ? ChaosImpactShop::FindBackgroundItem(Background)->Price : 0)
			: FString();
	}

	void PaintMedal(const FPainter& P, const FVector2D& Center, const float Radius, const int32 Tier, const bool bEarned, const float Time)
	{
		const FHudFill Metal = !bEarned ? FHudFill{FLinearColor(0.3f, 0.33f, 0.42f), FLinearColor(0.18f, 0.2f, 0.28f), FLinearColor(0.1f, 0.11f, 0.16f)}
			: Tier <= 0 ? BronzeFill : Tier == 1 ? SilverFill
			: FHudFill{FLinearColor(1.0f, 0.96f, 0.6f), FLinearColor(1.0f, 0.74f, 0.16f), FLinearColor(0.62f, 0.34f, 0.04f)};
		// A round medal (sixteen sides), its dark rim, a star on it once earned.
		TArray<FVector2D> Round;
		for (int32 Side = 0; Side < 16; ++Side)
		{
			const float Angle = UE_TWO_PI * Side / 16.0f;
			Round.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
		HudShard(P, Round, Metal, FMath::Max(1.5f, Radius * 0.12f), FVector2D(Radius * 0.08f, Radius * 0.1f));
		if (bEarned)
		{
			ChaosImpactCollectionPaint::PaintStar(HudAbove(P, 3), Center + FVector2D(0.0, Radius * 0.04f), Radius * 0.58f, Tier >= 2 ? 2 : 1, Time, Radius);
		}
		else
		{
			HudAbove(P, 3).Text(TEXT("？"), static_cast<float>(Center.X), static_cast<float>(Center.Y) - Radius * 0.62f, Radius * 0.95f,
				WithAlpha(Paper, 0.5f), ETextAlign::Center, TEXT("Black"));
		}
	}

	void Paint(const FPainter& P, const FBox2D& Box, const FChaosImpactProfileCard& Card, const float Time)
	{
		const FVector2D Min = Box.Min;
		const float W = static_cast<float>(Box.GetSize().X);
		const float H = static_cast<float>(Box.GetSize().Y);
		const float U = H / 300.0f;
		// Its shadow, the background, a navy rim and a fine light line inside it.
		P.Box(static_cast<float>(Min.X) + 8.0f * U, static_cast<float>(Min.Y) + 10.0f * U, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		PaintBackground(HudAbove(P, 1), Min, W, H, Card.Background, Time);
		const FPainter Top = HudAbove(P, 6);
		const FVector2D TL = Min, TR = Min + FVector2D(W, 0.0), BR = Min + FVector2D(W, H), BL = Min + FVector2D(0.0, H);
		HudStroke(Top, {TL, TR, BR, BL, TL}, Navy, FMath::Max(2.0f, 5.0f * U));
		const FVector2D In(6.0f * U, 6.0f * U);
		HudStroke(Top, {TL + In, TR + FVector2D(-In.X, In.Y), BR - In, BL + FVector2D(In.X, -In.Y), TL + In}, FLinearColor(1.0f, 1.0f, 1.0f, 0.35f),
			FMath::Max(1.0f, 1.5f * U));
		// A dark band behind the writing, so it reads on every background.
		HudPoly(HudAbove(P, 3), {Min + FVector2D(0.0, 14.0f * U), Min + FVector2D(W * 0.86f, 14.0f * U), Min + FVector2D(W * 0.8f, 182.0f * U),
			Min + FVector2D(0.0, 182.0f * U)}, SolidFill(FLinearColor(0.0f, 0.0f, 0.05f, 0.42f)), 1);

		// The icon.
		const float IconSide = 150.0f * U;
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(P, 8), FBox2D(Min + FVector2D(20.0f * U, 22.0f * U), Min + FVector2D(20.0f * U + IconSide, 22.0f * U + IconSide)),
			ChaosImpactCollectionPaint::FIcon::Unpack(Card.Icon), Time);
		const FPainter Text = HudAbove(P, 20);
		const float TextX = static_cast<float>(Min.X) + 190.0f * U;
		const float TextW = W - 210.0f * U;
		// The name, then the title (a 実績's name) on a gold ribbon.
		const FString Name = Card.Name.IsEmpty() ? FString(TEXT("プレイヤー")) : Card.Name;
		// (Clear of the 実績 count in the corner.)
		const float EarnedW = HudMeasure(FString::Printf(TEXT("実績 %d"), Card.Achievements), 15.0f * U, TEXT("Black")) + 30.0f * U;
		HudText3D(Text, Name, TextX, static_cast<float>(Min.Y) + 20.0f * U, HudFit(Name, 40.0f * U, TextW - EarnedW, TEXT("BlackItalic")), Paper);
		const FString TitleWords = ChaosImpactRecords::GetTitleText(Card.Title);
		if (!TitleWords.IsEmpty())
		{
			const float Size = HudFit(TitleWords, 20.0f * U, TextW - 30.0f * U);
			const float Wide = HudMeasure(TitleWords, Size) + 30.0f * U;
			const float Y = static_cast<float>(Min.Y) + 78.0f * U;
			HudShard(HudAbove(P, 10), {FVector2D(TextX, Y), FVector2D(TextX + Wide, Y), FVector2D(TextX + Wide - 8.0f * U, Y + 30.0f * U),
				FVector2D(TextX - 8.0f * U, Y + 30.0f * U)}, FHudFill{FLinearColor(1.0f, 0.95f, 0.55f), FLinearColor(1.0f, 0.74f, 0.16f), FLinearColor(0.7f, 0.4f, 0.05f)},
				2.0f * U, FVector2D(3.0f * U, 4.0f * U));
			Text.Text(TitleWords, TextX + 12.0f * U, Y + 3.0f * U, Size, Ink, ETextAlign::Left, TEXT("Black"));
		}
		// The favourite: its face, its name and its stars.
		{
			const float Y = static_cast<float>(Min.Y) + 120.0f * U;
			ChaosImpactCollectionPaint::FIcon Face;
			Face.Index = Card.Favorite;
			Face.Frame = ChaosImpactRecords::GetBadge(Card.FavoriteLevel);
			ChaosImpactCollectionPaint::PaintIcon(HudAbove(P, 10), FBox2D(FVector2D(TextX, Y), FVector2D(TextX + 50.0f * U, Y + 50.0f * U)), Face, Time);
			const FString Fav = ChaosImpactRoster::Get(Card.Favorite).Name;
			Text.Text(TEXT("お気に入り"), TextX + 60.0f * U, Y - 2.0f * U, 13.0f * U, WithAlpha(Paper, 0.7f), ETextAlign::Left, TEXT("Bold"));
			Text.Text(Fav, TextX + 60.0f * U, Y + 14.0f * U, HudFit(Fav, 20.0f * U, 190.0f * U), Paper, ETextAlign::Left, TEXT("Black"));
			ChaosImpactCollectionPaint::PaintMasteryStars(HudAbove(P, 12), FVector2D(TextX + 72.0f * U, Y + 52.0f * U), 22.0f * U, Card.FavoriteLevel, Time);
			// The record, small, to its right.
			const FString Stats[3][2] = {{TEXT("対戦"), Count(Card.Matches)}, {TEXT("勝利"), Count(Card.Wins)}, {TEXT("KO"), Count(Card.Knockouts)}};
			const float StatsX = TextX + 280.0f * U;
			const float StatW = (static_cast<float>(Min.X) + W - 20.0f * U - StatsX) / 3.0f;
			for (int32 Stat = 0; Stat < 3 && StatW > 20.0f * U; ++Stat)
			{
				const float X = StatsX + Stat * StatW + StatW * 0.5f;
				Text.Text(Stats[Stat][0], X, Y - 2.0f * U, 13.0f * U, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Bold"));
				HudText3D(Text, Stats[Stat][1], X, Y + 16.0f * U, HudFit(Stats[Stat][1], 26.0f * U, StatW - 8.0f * U, TEXT("BlackItalic")), Paper, ETextAlign::Center);
			}
		}
		// Up to three 実績 along the bottom, each a medal and its name.
		{
			const float Y = static_cast<float>(Min.Y) + 196.0f * U;
			const float Gap = 10.0f * U;
			const float SlotW = (W - 40.0f * U - Gap * 2.0f) / 3.0f;
			const float SlotH = 86.0f * U;
			for (int32 Slot = 0; Slot < 3; ++Slot)
			{
				const float X = static_cast<float>(Min.X) + 20.0f * U + Slot * (SlotW + Gap);
				RoundedBox(HudAbove(P, 9), X, Y, SlotW, SlotH, 10.0f * U, FLinearColor(0.0f, 0.0f, 0.06f, 0.55f));
				const FChaosImpactAchievement* Shown = Card.Showcase.IsValidIndex(Slot) ? ChaosImpactRecords::FindAchievement(Card.Showcase[Slot]) : nullptr;
				if (!Shown)
				{
					Text.Text(TEXT("ー"), X + SlotW * 0.5f, Y + SlotH * 0.5f - 14.0f * U, 22.0f * U, WithAlpha(Paper, 0.3f), ETextAlign::Center, TEXT("Black"));
					continue;
				}
				PaintMedal(HudAbove(P, 11), FVector2D(X + 40.0f * U, Y + SlotH * 0.5f), 28.0f * U, Shown->Tier, true, Time);
				const float NameW = SlotW - 84.0f * U;
				Text.Text(Shown->Title, X + 76.0f * U, Y + 14.0f * U, HudFit(Shown->Title, 19.0f * U, NameW), Paper, ETextAlign::Left, TEXT("Black"));
				Text.Text(Shown->Description, X + 76.0f * U, Y + 46.0f * U, HudFit(Shown->Description, 13.0f * U, NameW, TEXT("Bold")),
					WithAlpha(Paper, 0.75f), ETextAlign::Left, TEXT("Bold"));
			}
		}
		// The number of 実績 in the corner.
		const FString Earned = FString::Printf(TEXT("実績 %d"), Card.Achievements);
		Text.Text(Earned, static_cast<float>(Min.X) + W - 18.0f * U, static_cast<float>(Min.Y) + 16.0f * U, 15.0f * U, WithAlpha(Gold, 0.95f), ETextAlign::Right, TEXT("Black"));
	}
}
