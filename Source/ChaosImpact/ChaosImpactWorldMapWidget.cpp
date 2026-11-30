#include "ChaosImpactWorldMapWidget.h"

#include "ChaosImpactHints.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "GameFramework/Pawn.h"

float UChaosImpactWorldMapWidget::HudScale(const FVector2D& Size)
{
	// (Upright: against a 900-wide screen.)
	return Size.Y > Size.X ? FMath::Clamp(FMath::Min(Size.X / 900.0f, Size.Y / 1600.0f), 0.45f, 1.5f)
		: FMath::Clamp(FMath::Min(Size.X / 1600.0f, Size.Y / 900.0f), 0.45f, 1.5f);
}

float UChaosImpactWorldMapWidget::PhoneCardAnchorY(const FVector2D& Size)
{
	// Its foot's height (the card stands 260 above it): under the map's name and its button, upright lower still.
	return (Size.Y > Size.X ? 640.0f : 456.0f) * HudScale(Size);
}

FBox2D UChaosImpactWorldMapWidget::PhoneCardRect(const FVector2D& Size)
{
	const float S = HudScale(Size);
	const float Foot = PhoneCardAnchorY(Size);
	return FBox2D(FVector2D(Size.X - 660.0f * S, Foot - 336.0f * S), FVector2D(Size.X - 30.0f * S, Foot - 76.0f * S));
}

FBox2D UChaosImpactWorldMapWidget::PhoneOverviewRect(const FVector2D& Size)
{
	const float S = HudScale(Size);
	return FBox2D(FVector2D(36.0f * S, 176.0f * S), FVector2D(316.0f * S, 248.0f * S));
}

void UChaosImpactWorldMapWidget::SetMap(AChaosImpactWorldMap* InMap)
{
	Map = InMap;
	// The course select's pictures (_editor/solo/course_previews.py): each world whole, each stage close up.
	CourseTextures.SetNum(1 + ChaosImpactSolo::WorldCount + ChaosImpactSolo::StageCount);
	CourseBrushes.SetNum(CourseTextures.Num());
	for (int32 I = 1; I < CourseTextures.Num(); ++I)
	{
		const FString Name = I <= ChaosImpactSolo::WorldCount ? FString::Printf(TEXT("T_CI_Course_W%d"), I)
			: FString::Printf(TEXT("T_CI_Course_S%d"), I - ChaosImpactSolo::WorldCount);
		UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/ChaosImpact/solo/WorldMap/Preview/%s.%s"), *Name, *Name),
			nullptr, LOAD_Quiet | LOAD_NoWarn);
		CourseTextures[I] = Texture;
		if (Texture)
		{
			CourseBrushes[I].SetResourceObject(Texture);
			CourseBrushes[I].ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
			CourseBrushes[I].DrawAs = ESlateBrushDrawType::Image;
		}
	}
}

int32 UChaosImpactWorldMapWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	using namespace ChaosImpactPaint;

	const int32 BaseLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const AChaosImpactWorldMap* World = Map.Get();
	const UChaosImpactSoloProgress* Progress = World ? World->GetProgress() : nullptr;
	const AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	if (!World || !Progress || Size.X < 1.0f || Size.Y < 1.0f || (PC && !PC->IsGameplayActive()))
	{
		return BaseLayer;
	}
	// (2026-11-22) The course select, or the difficulty's cards, over everything.
	if (World->IsCourseSelect())
	{
		return PaintCourse(AllottedGeometry, OutDrawElements, BaseLayer);
	}
	if (World->IsDifficultyPick())
	{
		return PaintDifficultyPick(AllottedGeometry, OutDrawElements, BaseLayer);
	}
	// Hints in the names of what is being played with right now (the map reads the face buttons by where they are).
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(PC);
	const bool bPad = ChaosImpactHints::IsPad(Device);
	const float S = HudScale(FVector2D(Size));
	// スマホ版 (played by touch): the card at the top right, a tap on it plays; the whole map by a button; no keys named.
	const bool bPhone = UChaosImpactMenuWidget::IsPhoneBuild() && !bPad;
	const float Time = static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), 3600.0));
	const bool bDark = World->IsDark();
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	const FHudFill Plate = bDark ? MakeFill(FLinearColor(0.16f, 0.05f, 0.12f, 0.95f), FLinearColor(0.04f, 0.01f, 0.05f, 0.95f)) : NightFill;
	const FHudFill Accent = bDark ? FireFill : IceFill;

	// ---- The map's name, and how much of it is cleared.
	{
		const FGeometry Corner = MakeAnchor(AllottedGeometry, 0.0f, 0.0f, S);
		const FPainter Low{Corner, OutDrawElements, BaseLayer};
		HudShard(Low, {At(30, 34), At(470, 22), At(452, 132), At(44, 146)}, Plate, 3.5f, FVector2D(6.0, 7.0));
		HudShard(HudAbove(Low), {At(30, 34), At(160, 28), At(150, 52), At(34, 56)}, Accent, 2.5f, FVector2D(3.0, 4.0));
		const FPainter Top{Corner, OutDrawElements, BaseLayer + 6};
		// (The world the player stands in: its number and name, and its five stages cleared. At a gate, the world beside it.)
		// (2026-11-22: a map per world.)
		const int32 WorldNumber = FMath::Clamp(World->MapIndex, 1, ChaosImpactSolo::WorldCount);
		const int32 First = (WorldNumber - 1) * ChaosImpactSolo::StagesPerWorld + 1;
		const FChaosImpactSoloStageInfo* FirstInfo = ChaosImpactSolo::FindStage(First);
		Top.Text(FString::Printf(TEXT("WORLD %d"), WorldNumber), 96.0f, 30.0f, 15.0f, Navy, ETextAlign::Center, TEXT("BlackItalic"));
		const FString AreaName = FirstInfo ? FString(FirstInfo->Area) : FString();
		HudText3D(Top, AreaName, 52.0f, 62.0f, HudFit(AreaName, 30.0f, 290.0f, TEXT("BlackItalic")), Paper);
		// 残機 (2026-11-24): the hero's head and ×N at the plate's right.
		{
			const int32 Lives = PC ? PC->GetSoloLives() : Progress->Lives;
			const FVector2D Head(370.0f, 80.0f);
			TArray<FVector2D> Round;
			for (int32 Side = 0; Side < 16; ++Side)
			{
				const float Angle = Side * UE_TWO_PI / 16.0f;
				Round.Add(Head + At(FMath::Cos(Angle) * 14.0f, FMath::Sin(Angle) * 14.0f));
			}
			HudShard(HudAbove(Low, 3), Round, SolidFill(Paper), 2.0f, FVector2D(2.0, 3.0));
			HudPoly(HudAbove(Low, 5), {Head + At(-9.0f, -6.0f), Head + At(12.0f, -6.0f), Head + At(12.0f, -1.0f), Head + At(-9.0f, -1.0f)}, SolidFill(Ink), 1);
			const FString Count = FString::Printf(TEXT("×%d"), Lives);
			HudText3D(Top, Count, 390.0f, 62.0f, HudFit(Count, 30.0f, 66.0f, TEXT("BlackItalic")), Paper);
		}
		const int32 Total = ChaosImpactSolo::StagesPerWorld;
		int32 Done = 0;
		for (int32 Number = First; Number < First + Total; ++Number)
		{
			Done += Progress->IsCleared(Number) ? 1 : 0;
		}
		Top.Text(FString::Printf(TEXT("クリア %d / %d"), Done, Total), 56.0f, 108.0f, 15.0f, bDark ? FLinearColor(1.0f, 0.6f, 0.55f) : FLinearColor(0.6f, 0.85f, 1.0f),
			ETextAlign::Left, TEXT("Black"));
		// A bar of the cleared stages, one notch each.
		for (int32 I = 0; I < Total; ++I)
		{
			const float X = 196.0f + I * 34.0f;
			HudShard(HudAbove(Low, 3), {At(X + 3, 112), At(X + 30, 112), At(X + 27, 126), At(X, 126)},
				I < Done ? Accent : SolidFill(FLinearColor(0.1f, 0.12f, 0.2f, 0.9f)), 1.5f, FVector2D::ZeroVector);
		}
		if (Progress->bUnlockAll)
		{
			Top.Text(TEXT("開発用：全部ひらいています"), 60.0f, 152.0f, 13.0f, Gold, ETextAlign::Left, TEXT("Black"), 2.0f, Ink);
		}
	}

	// The fog clearing shows nothing over the map (the camera and the fog say it).

	// ---- The card of the stage underfoot, sliding in from the right.
	const float CardIn = World->IsRevealing() ? 0.0f
		: EaseOut(World->GetCardAlpha()) * (1.0f - FMath::Clamp(World->GetOverviewBlend() * 2.0f, 0.0f, 1.0f));
	const FChaosImpactSoloStageInfo* Info = CardNode ? ChaosImpactSolo::FindStage(CardNode) : nullptr;
	if (Info && CardIn > 0.01f)
	{
		const bool bGate = Info->Kind == EChaosImpactSoloStageKind::Gate;
		const bool bCleared = Progress->IsCleared(Info->Number);
		const bool bAvailable = ChaosImpactSolo::IsEntrance(Info->Number) || Progress->IsAvailable(Info->Number);
		const bool bRoad = ChaosImpactSolo::IsRoadEnd(Info->Number);
		const bool bReady = bGate || !ChaosImpactSolo::GetLevelPackage(Info->Number).IsEmpty();
		const bool bBoss = Info->Kind == EChaosImpactSoloStageKind::Boss || Info->Kind == EChaosImpactSoloStageKind::Story;
		const FGeometry Corner = MakeAnchor(AllottedGeometry, Size.X + (1.0f - CardIn) * 700.0f * S, bPhone ? PhoneCardAnchorY(FVector2D(Size)) : Size.Y, S);
		const FPainter Low{Corner, OutDrawElements, BaseLayer + 2, CardIn};
		constexpr float L = -660.0f;
		constexpr float R = -36.0f;
		constexpr float T = -336.0f;
		constexpr float B = -76.0f;
		HudShard(Low, {At(L + 40, T + 10), At(R, T - 6), At(R - 12, B), At(L, B + 8)}, Plate, 4.0f, FVector2D(8.0, 9.0));
		// The stage's kind along the top: a strip of colour.
		const FHudFill KindFill = bGate ? MakeFill(FLinearColor(0.85f, 0.6f, 1.0f), FLinearColor(0.35f, 0.12f, 0.75f))
			: bBoss ? FireFill : Info->Kind == EChaosImpactSoloStageKind::MiniGame ? MakeFill(FLinearColor(1.0f, 0.75f, 1.0f), FLinearColor(0.55f, 0.15f, 0.8f))
			: IceFill;
		HudShard(HudAbove(Low), {At(L + 150, T + 2), At(L + 420, T - 3), At(L + 412, T + 22), At(L + 146, T + 26)}, KindFill, 2.5f, FVector2D(3.0, 4.0));
		const FString Kind = bRoad ? TEXT("ROAD") : bGate ? TEXT("GATE") : Info->Kind == EChaosImpactSoloStageKind::Boss
			|| Info->Kind == EChaosImpactSoloStageKind::Story ? TEXT("BOSS") : Info->Kind == EChaosImpactSoloStageKind::MiniGame ? TEXT("MINI GAME")
			: TEXT("STAGE");
		const FPainter Top{Corner, OutDrawElements, BaseLayer + 8, CardIn};
		Top.Text(Kind, L + 282, T + 1, 14.0f, Navy, ETextAlign::Center, TEXT("BlackItalic"));
		// The number in a burst: fire waiting to be played, ice once cleared, grey while locked.
		const FHudFill NumberFill = bGate ? KindFill : bCleared ? IceFill : bAvailable ? FireFill
			: MakeFill(FLinearColor(0.6f, 0.62f, 0.68f), FLinearColor(0.25f, 0.27f, 0.32f));
		const FVector2D Badge(L + 92, T + 118);
		HudBurst(HudAbove(Low, 3), Badge, 58.0f, 80.0f, 9, NumberFill, Time * (bAvailable && !bCleared ? 30.0f : 6.0f), FVector2D(1.0, 1.0), 4.0f,
			FVector2D(6.0, 7.0), static_cast<float>(Info->Number));
		const FString Label = ChaosImpactSolo::GetLabel(Info->Number);
		const float LabelSize = Label.Len() > 1 ? 46.0f : 58.0f;
		HudText3D(FPainter{Corner, OutDrawElements, BaseLayer + 12, CardIn}, Label,
			static_cast<float>(Badge.X), static_cast<float>(Badge.Y) - LabelSize * 0.69f, LabelSize, Paper, ETextAlign::Center);
		// The region and the name (none yet for a stage not made).
		const FString Where = bGate ? FString(Info->Area) : FString::Printf(TEXT("ワールド%d　%s"), ChaosImpactSolo::GetWorld(Info->Number), Info->Area);
		Top.Text(Where, L + 186, T + 44, 15.0f, bDark ? FLinearColor(1.0f, 0.6f, 0.55f) : FLinearColor(0.6f, 0.85f, 1.0f), ETextAlign::Left, TEXT("Black"));
		if (bReady)
		{
			HudText3D(Top, Info->Name, L + 184, T + 66, 34.0f, Paper);
		}
		// What the confirm button does (or why it does nothing).
		FString Prompt;
		FString Note;
		FLinearColor NoteColor = Muted;
		if (bGate && !bAvailable)
		{
			TArray<FString> Need;
			for (const int32 Required : Info->Requires)
			{
				if (const FChaosImpactSoloStageInfo* Other = ChaosImpactSolo::FindStage(Required); Other && !Progress->IsCleared(Required))
				{
					Need.Add(FString(Other->Name));
				}
			}
			Note = FString::Printf(TEXT("封印中：%s をクリアすると開く"), *FString::Join(Need, TEXT("・")));
		}
		else if (bGate)
		{
			if (bRoad)
			{
				int32 ToMap = 0;
				ChaosImpactSolo::GetPortalDestination(Info->Number, ToMap);
				Prompt = FString::Printf(TEXT("道を進む → ワールド%d"), ToMap);
			}
			else
			{
				Prompt = Info->Number == ChaosImpactSolo::GateToMap2 ? TEXT("門をくぐる → デットボール合衆国") : TEXT("門をくぐる → 占領された世界");
			}
		}
		else if (!bAvailable)
		{
			TArray<FString> Need;
			for (const int32 Required : Info->Requires)
			{
				if (!Progress->IsCleared(Required))
				{
					if (const FChaosImpactSoloStageInfo* Other = ChaosImpactSolo::FindStage(Required))
					{
						Need.Add(ChaosImpactSolo::GetLevelPackage(Required).IsEmpty() ? FString::Printf(TEXT("ステージ%s"), *ChaosImpactSolo::GetLabel(Other->Number))
							: FString(Other->Name));
					}
				}
			}
			Note = FString::Printf(TEXT("封印中：%s をクリアすると開く"), *FString::Join(Need, TEXT("・")));
		}
		else if (!bReady)
		{
			Note = TEXT("準備中（選ぶとクリア扱い）");
			Prompt = bCleared ? FString() : FString(TEXT("クリア扱いにする"));
		}
		else
		{
			Prompt = TEXT("出撃！");
		}
		if (bCleared && !bGate)
		{
			Note = TEXT("★ クリア済み");
			NoteColor = Gold;
		}
		if (!Note.IsEmpty())
		{
			Top.Text(Note, L + 186, T + 166, 16.0f, NoteColor, ETextAlign::Left, TEXT("Black"), 2.0f, Navy);
		}
		if (!Prompt.IsEmpty())
		{
			// A key cap, then the action.
			const FString Key = bPhone ? FString(TEXT("タップ")) : ChaosImpactHints::Text(Device, TEXT("{Confirm}"));
			const float KeyWidth = HudMeasure(Key, 16.0f) + 26.0f;
			const float Y = B - 50.0f;
			const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * 5.0f);
			HudShard(HudAbove(Low, 6), {At(L + 186, Y), At(L + 186 + KeyWidth, Y - 3), At(L + 182 + KeyWidth, Y + 30), At(L + 182, Y + 32)},
				bAvailable ? MakeFill(FMath::Lerp(FireFill.Top, FLinearColor::White, Pulse * 0.4f), FireFill.Bottom) : SolidFill(Muted), 2.5f,
				FVector2D(3.0, 4.0));
			FPainter{Corner, OutDrawElements, BaseLayer + 16, CardIn}.Text(Key, L + 184 + KeyWidth * 0.5f, Y + 3, 16.0f, Navy,
				ETextAlign::Center, TEXT("Black"));
			HudText3D(FPainter{Corner, OutDrawElements, BaseLayer + 16, CardIn}, Prompt, L + 198 + KeyWidth, Y, 19.0f,
				bAvailable ? Paper : Muted);
		}
	}

	// ---- The controls, bottom left.
	const float Above = World->GetOverviewBlend();
	if (Above > 0.01f && PC)
	{
		// The whole map: each stage out of the fog tagged with its number (gold when cleared), and where the player is.
		const float In = EaseOut(FMath::Clamp((Above - 0.4f) / 0.6f, 0.0f, 1.0f));
		const FGeometry Whole = MakeAnchor(AllottedGeometry, 0.0f, 0.0f, 1.0f);
		for (const int32 Id : World->GetNodeIds())
		{
			if (World->GetNodeReveal(Id) < 0.99f)
			{
				continue;
			}
			FVector2D Spot;
			if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, World->GetNodeLocation(Id) + FVector(0.0f, 0.0f, 120.0f), Spot, false))
			{
				continue;
			}
			const FChaosImpactSoloStageInfo* Node = ChaosImpactSolo::FindStage(Id);
			const bool bGateNode = Node && Node->Kind == EChaosImpactSoloStageKind::Gate;
			const bool bDone = Progress->IsCleared(Id);
			const bool bOpen = ChaosImpactSolo::IsEntrance(Id) || Progress->IsAvailable(Id);
			const FHudFill Tag = bGateNode ? MakeFill(FLinearColor(0.85f, 0.6f, 1.0f), FLinearColor(0.35f, 0.12f, 0.75f))
				: bDone ? MakeFill(FLinearColor(1.0f, 0.92f, 0.55f), FLinearColor(0.9f, 0.55f, 0.05f)) : bOpen ? FireFill
				: MakeFill(FLinearColor(0.6f, 0.62f, 0.68f), FLinearColor(0.25f, 0.27f, 0.32f));
			const float R = 22.0f * S;
			const FPainter Pin{Whole, OutDrawElements, BaseLayer + 30, In};
			HudShard(Pin, {Spot + FVector2D(2.0, -R), Spot + FVector2D(R, 0.0), Spot + FVector2D(-2.0, R), Spot + FVector2D(-R, 0.0)}, Tag, 2.5f,
				FVector2D(3.0, 4.0));
			FPainter{Whole, OutDrawElements, BaseLayer + 36, In}.Text(ChaosImpactSolo::GetLabel(Id),
				static_cast<float>(Spot.X), static_cast<float>(Spot.Y) - 11.0f * S, 15.0f * S, Navy, ETextAlign::Center, TEXT("Black"));
		}
		if (const APawn* Me = PC->GetPawn())
		{
			FVector2D Spot;
			if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Me->GetActorLocation() + FVector(0.0f, 0.0f, 150.0f), Spot, false))
			{
				const float Bob = FMath::Sin(Time * 5.0f) * 4.0f * S;
				const FVector2D Tip = Spot + FVector2D(0.0, -34.0 * S + Bob);
				const FPainter Mark{Whole, OutDrawElements, BaseLayer + 40, In};
				HudShard(Mark, {Tip + FVector2D(-34.0 * S, -40.0 * S), Tip + FVector2D(34.0 * S, -40.0 * S), Tip}, IceFill, 3.0f, FVector2D(3.0, 4.0));
				FPainter{Whole, OutDrawElements, BaseLayer + 46, In}.Text(TEXT("YOU"), static_cast<float>(Tip.X),
					static_cast<float>(Tip.Y) - 37.0f * S, 13.0f * S, Navy, ETextAlign::Center, TEXT("BlackItalic"));
			}
		}
		const FGeometry TopCenter = MakeAnchor(AllottedGeometry, Size.X * 0.5f, 0.0f, S);
		// (Upright: under the map's name and its button, not over them.)
		HudText3D(FPainter{TopCenter, OutDrawElements, BaseLayer + 50, In}, TEXT("全体マップ"), 0.0f, Size.Y > Size.X ? 340.0f : 40.0f, 40.0f, Paper, ETextAlign::Center);
	}
	if (!World->IsRevealing() && bPhone)
	{
		// The whole map's button (back, from it), and what a finger does.
		const FBox2D R = PhoneOverviewRect(FVector2D(Size));
		const FPainter B{AllottedGeometry, OutDrawElements, BaseLayer + 50};
		const float BX = static_cast<float>(R.Min.X), BY = static_cast<float>(R.Min.Y);
		const float BW = static_cast<float>(R.GetSize().X), BH = static_cast<float>(R.GetSize().Y);
		HudShard(B, {At(BX, BY + 4.0f * S), At(BX + BW, BY), At(BX + BW - 6.0f * S, BY + BH), At(BX + 4.0f * S, BY + BH)}, Plate, 3.0f, FVector2D(4.0, 5.0));
		const FString Label = World->IsOverview() ? TEXT("もどる") : TEXT("全体マップ");
		HudText3D(HudAbove(B, 2), Label, BX + BW * 0.5f, BY + BH * 0.5f - 15.0f * S, HudFit(Label, 28.0f * S, BW - 20.0f * S), Paper, ETextAlign::Center);
		if (!World->IsOverview())
		{
			const FBox2D C = PhoneCourseRect(FVector2D(Size));
			const float CX = static_cast<float>(C.Min.X), CY = static_cast<float>(C.Min.Y);
			const float CW = static_cast<float>(C.GetSize().X), CH = static_cast<float>(C.GetSize().Y);
			HudShard(B, {At(CX, CY + 4.0f * S), At(CX + CW, CY), At(CX + CW - 6.0f * S, CY + CH), At(CX + 4.0f * S, CY + CH)}, Plate, 3.0f, FVector2D(4.0, 5.0));
			HudText3D(HudAbove(B, 2), TEXT("コースセレクト"), CX + CW * 0.5f, CY + CH * 0.5f - 15.0f * S, HudFit(TEXT("コースセレクト"), 28.0f * S, CW - 20.0f * S), Paper,
				ETextAlign::Center);
		}
		const FString Help = World->IsOverview() ? TEXT("「もどる」をタップ：もとの場所へ") : TEXT("左側をドラッグ：次のステージへ　カードをタップ：出撃");
		FPainter{AllottedGeometry, OutDrawElements, BaseLayer + 50}.Text(Help, BX + 4.0f * S, (World->IsOverview() ? BY + BH : static_cast<float>(PhoneCourseRect(FVector2D(Size)).Max.Y)) + 12.0f * S, HudFit(Help, 18.0f * S, Size.X * 0.6f, TEXT("Black")),
			FLinearColor(0.92f, 0.94f, 1.0f, 0.95f), ETextAlign::Left, TEXT("Black"), 2.0f, Navy);
	}
	else if (!World->IsRevealing())
	{
		const FGeometry Corner = MakeAnchor(AllottedGeometry, 0.0f, Size.Y, S);
		// (The pause button said as a button: メニューボタン, オプションボタン, ＋ボタン.)
		FString StartButton = ChaosImpactHints::Text(Device, TEXT("{Start}"));
		if (!StartButton.EndsWith(TEXT("ボタン")))
		{
			StartButton += TEXT("ボタン");
		}
		const FString Hint = World->IsOverview()
			? (bPad ? ChaosImpactHints::Text(Device, TEXT("{Y} / {Back}：もどる")) : FString(TEXT("M / ホイール：もどる　クリック：そのステージへ")))
			: bPad ? ChaosImpactHints::Text(Device, TEXT("{LStick}：次のステージへ　{Confirm}：出撃　{Y}：全体マップ　{Select}：コースセレクト　")) + StartButton + TEXT("：メニュー")
			: FString(TEXT("移動：次のステージへ　クリック：そのステージへ　決定：出撃　M / ホイール：全体マップ　Tab：コースセレクト　Esc：メニュー"));
#if !UE_BUILD_SHIPPING
		if (!World->IsOverview() && World->GetFocusedNode())
		{
			FPainter{Corner, OutDrawElements, BaseLayer + 4}.Text(TEXT("開発用　C：このステージをクリア扱い"), 36.0f, -72.0f, 14.0f, Gold,
				ETextAlign::Left, TEXT("Black"), 2.0f, Navy);
		}
#endif
		FPainter{Corner, OutDrawElements, BaseLayer + 4}.Text(Hint, 36.0f, -46.0f, 15.0f, FLinearColor(0.92f, 0.94f, 1.0f, 0.9f),
			ETextAlign::Left, TEXT("Black"), 2.0f, Navy);
	}

	// ---- A world's banner across the middle (stepping into another world; WORLD CLEAR when its boss is beaten).
	const float BannerAge = World->GetBannerAge();
	if (BannerAge >= 0.0f && World->GetBannerWorld() > 0)
	{
		const int32 Number = World->GetBannerWorld();
		const FChaosImpactSoloStageInfo* First = ChaosImpactSolo::FindStage((Number - 1) * ChaosImpactSolo::StagesPerWorld + 1);
		const bool bClear = World->IsBannerClear();
		// In from the left, held, out to the right (eased both ways).
		const float In = EaseOut(FMath::Clamp(BannerAge / 0.35f, 0.0f, 1.0f));
		const float Out = FMath::Clamp((BannerAge - 2.2f) / 0.4f, 0.0f, 1.0f);
		const float Slide = (1.0f - In) * -1.0f + Out * Out;
		const float W = 980.0f;
		const float H = bClear ? 190.0f : 170.0f;
		const FGeometry Middle = MakeAnchor(AllottedGeometry, Size.X * 0.5f + Slide * (Size.X * 0.5f + W * S), Size.Y * 0.42f, S);
		const FPainter Low{Middle, OutDrawElements, BaseLayer + 70, 1.0f - Out};
		const FHudFill BandFill = bClear ? MakeFill(FLinearColor(0.25f, 0.16f, 0.02f, 0.96f), FLinearColor(0.08f, 0.05f, 0.01f, 0.96f)) : Plate;
		HudShard(Low, {At(-W * 0.5f + 40, -H * 0.5f), At(W * 0.5f, -H * 0.5f - 10), At(W * 0.5f - 40, H * 0.5f), At(-W * 0.5f, H * 0.5f + 10)}, BandFill, 4.0f,
			FVector2D(8.0, 9.0));
		// A line of the world's colour along the top and the foot.
		const FHudFill Line = bClear ? MakeFill(FLinearColor(1.0f, 0.95f, 0.6f), FLinearColor(0.9f, 0.55f, 0.05f)) : Accent;
		HudShard(HudAbove(Low), {At(-W * 0.5f + 44, -H * 0.5f + 2), At(W * 0.5f - 4, -H * 0.5f - 8), At(W * 0.5f - 6, -H * 0.5f + 2), At(-W * 0.5f + 42, -H * 0.5f + 12)},
			Line, 1.5f, FVector2D::ZeroVector);
		HudShard(HudAbove(Low), {At(-W * 0.5f + 2, H * 0.5f - 2), At(W * 0.5f - 42, H * 0.5f - 12), At(W * 0.5f - 40, H * 0.5f - 2), At(-W * 0.5f, H * 0.5f + 8)},
			Line, 1.5f, FVector2D::ZeroVector);
		const FPainter Top{Middle, OutDrawElements, BaseLayer + 76, 1.0f - Out};
		const FString Big = bClear ? FString::Printf(TEXT("WORLD %d  CLEAR!"), Number) : FString::Printf(TEXT("WORLD %d"), Number);
		const float BigSize = HudFit(Big, 76.0f, W - 120.0f, TEXT("BlackItalic"));
		HudText3D(Top, Big, 0.0f, -H * 0.5f + 14.0f, BigSize, bClear ? Gold : Paper, ETextAlign::Center, TEXT("BlackItalic"));
		const FString Name = First ? FString(First->Area) : FString();
		Top.Text(Name, 0.0f, -H * 0.5f + 22.0f + BigSize, HudFit(Name, 34.0f, W - 160.0f, TEXT("Black")), bClear ? Paper : Gold, ETextAlign::Center,
			TEXT("Black"), 2.5f, Navy);
	}

	// ---- Picking a stage: the screen shuts in a circle onto the player (then the level loads).
	const float Iris = World->GetIris();
	if (Iris > 0.0f && PC)
	{
		FVector2D Centre(Size.X * 0.5f, Size.Y * 0.5f);
		FVector2D Projected;
		if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(const_cast<AChaosImpactPlayerController*>(PC), World->GetPlayerLocation(),
			Projected, true))
		{
			Centre = Projected;
		}
		const float Far = FMath::Sqrt(Size.X * Size.X + Size.Y * Size.Y) * 1.05f;
		const float Eased = Iris * Iris * (3.0f - 2.0f * Iris);
		const float Hole = FMath::Lerp(Far, 0.0f, Eased);
		const FPainter Shade{AllottedGeometry, OutDrawElements, BaseLayer + 90};
		constexpr int32 Segments = 72;
		for (int32 I = 0; I < Segments; ++I)
		{
			const float A0 = 2.0f * PI * I / Segments;
			const float A1 = 2.0f * PI * (I + 1) / Segments;
			const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0));
			const FVector2D D1(FMath::Cos(A1), FMath::Sin(A1));
			HudPoly(Shade, {Centre + D0 * Hole, Centre + D1 * Hole, Centre + D1 * (Far * 2.0f), Centre + D0 * (Far * 2.0f)}, SolidFill(Ink), 1);
		}
		// A thin gold edge round the closing circle.
		if (Hole > 2.0f)
		{
			for (int32 I = 0; I < Segments; ++I)
			{
				const float A0 = 2.0f * PI * I / Segments;
				const float A1 = 2.0f * PI * (I + 1) / Segments;
				Shade.Line(Centre + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Hole, Centre + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Hole,
					WithAlpha(Gold, 0.8f), 3.0f);
			}
		}
	}
	// ---- The gate: white.
	const float White = World->GetWhite();
	if (White > 0.0f)
	{
		HudPoly(FPainter{AllottedGeometry, OutDrawElements, BaseLayer + 95}, {At(0, 0), At(Size.X, 0), At(Size.X, Size.Y), At(0, Size.Y)},
			SolidFill(FLinearColor(1.0f, 0.98f, 0.95f, White)), 1);
	}
	return BaseLayer + 100;
}
