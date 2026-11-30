#include "ChaosImpactMyCharaMaker.h"

#include "ChaosImpactBodyPaint.h"
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSfx.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/PrimitiveComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TextureResource.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"

namespace
{
	using namespace ChaosImpactPaint;
	using EPage = UChaosImpactMyCharaMaker::EPage;
	using EDialog = UChaosImpactMyCharaMaker::EDialog;
	using Maker = UChaosImpactMyCharaMaker;

	const TCHAR* const McTabNames[] = {TEXT("からだ"), TEXT("髪"), TEXT("まゆ"), TEXT("目"), TEXT("鼻"), TEXT("口"), TEXT("ひげ"),
		TEXT("ほくろ"), TEXT("手首")};
	static_assert(UE_ARRAY_COUNT(McTabNames) == Maker::TabCount, "a name for every tab");
	const TCHAR* const McSliderNames[] = {TEXT("左右"), TEXT("上下"), TEXT("前後"), TEXT("大きさ"), TEXT("よこはば"), TEXT("たてはば"),
		TEXT("回転"), TEXT("向き"), TEXT("かたむき")};
	static_assert(UE_ARRAY_COUNT(McSliderNames) == Maker::SliderCount, "a name for every slider");
	const TCHAR* const McBodyNames[] = {TEXT("シャツ"), TEXT("ズボン"), TEXT("はだ"), TEXT("かみ"), TEXT("くつ")};
	static_assert(UE_ARRAY_COUNT(McBodyNames) == ChaosImpactMyChara::BodyColourCount, "a name for every body colour");
	/** The body's colours as its texture has them (shown for 元の色). */
	const FColor McBodyMade[] = {FColor(0xff, 0x9a, 0x00), FColor(0x8a, 0x8a, 0x8a), FColor(0xfc, 0xe2, 0xc4), FColor(0x10, 0x10, 0x10),
		FColor(0x10, 0x10, 0x10)};
	const TCHAR* const McSlotButtons[] = {TEXT("つくる"), TEXT("コピー"), TEXT("けす"), TEXT("もどる")};
	constexpr int32 DragNone = 0;
	constexpr int32 DragModel = 1;

	const FLinearColor McCard(0.03f, 0.07f, 0.18f, 1.0f);
	const FLinearColor McCardOn(0.06f, 0.2f, 0.5f, 1.0f);
	const FLinearColor McPink(1.0f, 0.42f, 0.72f, 1.0f);

	bool McIsAny(const FKey& Key, std::initializer_list<FKey> Keys)
	{
		for (const FKey& Candidate : Keys)
		{
			if (Key == Candidate)
			{
				return true;
			}
		}
		return false;
	}

	void McRound(const FPainter& P, const FBox2D& R, const float Radius, const FLinearColor& Color)
	{
		const FVector2D Size = R.GetSize();
		RoundedBox(P, static_cast<float>(R.Min.X), static_cast<float>(R.Min.Y), static_cast<float>(Size.X), static_cast<float>(Size.Y), Radius, Color);
	}

	void McFrame(const FPainter& P, const FBox2D& R, const FLinearColor& Color, const float Width)
	{
		P.Outline(static_cast<float>(R.Min.X), static_cast<float>(R.Min.Y), static_cast<float>(R.GetSize().X), static_cast<float>(R.GetSize().Y), Color, Width);
	}

	FBox2D McGrow(const FBox2D& R, const float By)
	{
		return FBox2D(R.Min - FVector2D(By), R.Max + FVector2D(By));
	}

	FBox2D McBox(const float X, const float Y, const float W, const float H)
	{
		return FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H));
	}

	/** Text in the middle of a box, fitted to it. */
	void McLabel(const FPainter& P, const FBox2D& R, const FString& Text, const float Size, const FLinearColor& Color, const FName Face = TEXT("Black"))
	{
		const float Fitted = HudFit(Text, Size, static_cast<float>(R.GetSize().X) - 16.0f, Face);
		P.Text(Text, static_cast<float>(R.GetCenter().X), static_cast<float>(R.GetCenter().Y) - Fitted * 0.66f, Fitted, Color, ETextAlign::Center, Face);
	}

	FSlateBrush McPictureBrush(AChaosImpactCharacterPreview* Stage)
	{
		FSlateBrush Brush;
		if (Stage && Stage->GetPicture())
		{
			Brush.SetResourceObject(Stage->GetPicture());
		}
		Brush.ImageSize = FVector2D(AChaosImpactCharacterPreview::PictureWidth, AChaosImpactCharacterPreview::PictureHeight);
		Brush.DrawAs = ESlateBrushDrawType::Image;
		return Brush;
	}

	void McPicture(const FPainter& P, const FSlateBrush& Brush, const FBox2D& R)
	{
		if (!Brush.GetResourceObject())
		{
			return;
		}
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(R.GetSize()), FSlateLayoutTransform(FVector2f(R.Min))),
			&Brush, ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha));
	}

	bool McUpright()
	{
		return UChaosImpactMenuWidget::IsUprightCanvas();
	}

	/** A look's body colour as shown (its texture's own for 元の色). */
	FLinearColor McBodyColour(const FChaosImpactMyCharaLook& Look, const int32 Part)
	{
		const FLinearColor Colour = Look.BodyColors.IsValidIndex(Part) ? Look.BodyColors[Part] : FLinearColor::Transparent;
		return Colour.A > 0.0f ? FLinearColor(Colour.R, Colour.G, Colour.B, 1.0f) : FLinearColor(McBodyMade[FMath::Clamp(Part, 0, ChaosImpactMyChara::BodyColourCount - 1)]);
	}

	/** The bounds of the model's shown pieces (the whole body, for the camera). */
	bool McModelBounds(const AChaosImpactCharacterPreview* Stage, FBox& OutBox)
	{
		OutBox = FBox(ForceInit);
		const UChaosImpactPuppetComponent* Model = Stage ? Stage->GetModel() : nullptr;
		if (!Model)
		{
			return false;
		}
		TArray<USceneComponent*> Pieces;
		Model->GetChildrenComponents(true, Pieces);
		for (const USceneComponent* Piece : Pieces)
		{
			if (const UPrimitiveComponent* Shape = Cast<UPrimitiveComponent>(Piece); Shape && Shape->IsVisible())
			{
				OutBox += Shape->Bounds.GetBox();
			}
		}
		return OutBox.IsValid != 0;
	}
}

// ---------------------------------------------------------------------------------------------------- Opening and closing

void UChaosImpactMyCharaMaker::Open(AChaosImpactPlayerController* InController)
{
	Close();
	Controller = InController;
	UWorld* World = InController ? InController->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	bOpen = true;
	OpenedAt = FPlatformTime::Seconds();
	Page = EPage::Slots;
	Dialog = EDialog::None;
	const UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	SlotCursor = Save->LastSlot;
	Cursor = IdCard + SlotCursor;
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Parameters.ObjectFlags |= RF_Transient;
	Preview = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
		FVector(0.0f, -124000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
	if (Preview)
	{
		Preview->ShowLoadout(ChaosImpactRoster::MyCharaIndex, 0, Violet);
	}
	PreviewBrush = McPictureBrush(Preview);
	bFocusSet = false;
	ViewYaw = 90.0f;
	ViewZoom = 1.0f;
	UndoLooks.Reset();
	bKeyNav = false;
	Hover = 0;
	// The parts' pictures: a part alone in front of a grey card, filmed straight on, far off the level.
	ThumbRig = World->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0f, -150000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
	if (ThumbRig)
	{
		USceneComponent* Root = NewObject<USceneComponent>(ThumbRig);
		ThumbRig->SetRootComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldLocation(FVector(0.0f, -150000.0f, 40000.0f));
		ThumbMesh = NewObject<UStaticMeshComponent>(ThumbRig);
		ThumbMesh->SetupAttachment(Root);
		ThumbMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ThumbMesh->SetCastShadow(false);
		ThumbMesh->RegisterComponent();
		UStaticMeshComponent* Card = NewObject<UStaticMeshComponent>(ThumbRig);
		Card->SetupAttachment(Root);
		Card->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
		Card->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Card->SetCastShadow(false);
		Card->SetRelativeLocationAndRotation(FVector(0.0f, -80.0f, 0.0f), FRotator(0.0f, 0.0f, 90.0f));
		Card->SetRelativeScale3D(FVector(20.0f));
		if (UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* Grey = UMaterialInstanceDynamic::Create(Plain, ThumbRig);
			Grey->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.42f, 0.47f, 0.56f, 1.0f));
			Card->SetMaterial(0, Grey);
		}
		Card->RegisterComponent();
		ThumbCamera = NewObject<USceneCaptureComponent2D>(ThumbRig);
		ThumbCamera->SetupAttachment(Root);
		ThumbCamera->SetRelativeLocationAndRotation(FVector(0.0f, 400.0f, 0.0f), FRotator(0.0f, -90.0f, 0.0f));
		ThumbCamera->ProjectionType = ECameraProjectionMode::Orthographic;
		ThumbCamera->bCaptureEveryFrame = false;
		ThumbCamera->bCaptureOnMovement = false;
		ThumbCamera->CaptureSource = ESceneCaptureSource::SCS_BaseColor;
		ThumbCamera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		ThumbCamera->ShowOnlyComponents.Add(ThumbMesh);
		ThumbCamera->ShowOnlyComponents.Add(Card);
		ThumbCamera->RegisterComponent();
	}
	SelectSlot(SlotCursor);
}

void UChaosImpactMyCharaMaker::Close()
{
	if (Studio && Studio->IsOpen())
	{
		Studio->Finish(true);
		Studio->ConsumeResult();
	}
	if (IsValid(Preview))
	{
		Preview->Destroy();
	}
	Preview = nullptr;
	if (IsValid(ThumbRig))
	{
		ThumbRig->Destroy();
	}
	ThumbRig = nullptr;
	ThumbCamera = nullptr;
	ThumbMesh = nullptr;
	Naming.Close();
	Dragging = DragNone;
	bOpen = false;
}

bool UChaosImpactMyCharaMaker::IsPainting() const
{
	return Studio && Studio->IsOpen();
}

void UChaosImpactMyCharaMaker::Notify(const FString& Text)
{
	NoticeText = Text;
	NoticeAt = FPlatformTime::Seconds();
}

// ---------------------------------------------------------------------------------------------------- The slots

void UChaosImpactMyCharaMaker::SelectSlot(const int32 Slot)
{
	SlotCursor = FMath::Clamp(Slot, 0, UChaosImpactMyCharaSave::SlotCount - 1);
	if (Preview && Page == EPage::Slots)
	{
		// The slot's character (an empty one: the plain body it would start as).
		Preview->ShowMyChara(UChaosImpactMyCharaSave::Load()->GetLook(SlotCursor), true);
	}
}

void UChaosImpactMyCharaMaker::BeginEdit(const int32 Slot)
{
	const UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	EditSlot = FMath::Clamp(Slot, 0, UChaosImpactMyCharaSave::SlotCount - 1);
	Working = Save->GetLook(EditSlot);
	if (!Save->Slots[EditSlot].bMade)
	{
		Working.Name = FString::Printf(TEXT("マイキャラ%d"), EditSlot + 1);
	}
	Page = EPage::Edit;
	Tab = 0;
	BodyPart = 0;
	Cursor = IdTab;
	bDirty = false;
	bMovePart = true;
	UndoLooks.Reset();
	LastUndoKey = 0;
	ViewYaw = 90.0f;
	ViewZoom = 1.0f;
	LoadPaint(Working.Paint);
	ShowOnModel(true);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
}

void UChaosImpactMyCharaMaker::SaveWorking()
{
	Working.Paint = MakePaintData();
	if (ChaosImpactBodyPaint::WeightOf(Working.Paint) > ChaosImpactBodyPaint::MaxBytes)
	{
		Notify(TEXT("ペイントが大きすぎて保存できません。少しけしてください"));
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	Working.Name = Working.Name.TrimStartAndEnd();
	if (Working.Name.IsEmpty())
	{
		Working.Name = FString::Printf(TEXT("マイキャラ%d"), EditSlot + 1);
	}
	Working.bMade = true;
	Working.Sanitize();
	UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	Save->Slots[EditSlot] = Working;
	Save->LastSlot = EditSlot;
	Save->Save();
	bDirty = false;
	Notify(FString::Printf(TEXT("「%s」を保存しました"), *Working.Name));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
}

void UChaosImpactMyCharaMaker::LeaveEdit()
{
	Page = EPage::Slots;
	Dialog = EDialog::None;
	Cursor = IdCard + EditSlot;
	ViewYaw = 90.0f;
	ViewZoom = 1.0f;
	SelectSlot(EditSlot);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
}

void UChaosImpactMyCharaMaker::CopySlot(const int32 Slot)
{
	UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	const int32 Free = Save->Slots.IndexOfByPredicate([](const FChaosImpactMyCharaLook& Look) { return !Look.bMade; });
	if (!Save->Slots.IsValidIndex(Slot) || !Save->Slots[Slot].bMade || Free == INDEX_NONE)
	{
		Notify(Free == INDEX_NONE ? TEXT("あいている枠がありません") : TEXT("まだつくっていません"));
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	Save->Slots[Free] = Save->Slots[Slot];
	Save->Save();
	Notify(FString::Printf(TEXT("%d番にコピーしました"), Free + 1));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
	Cursor = IdCard + Free;
	SelectSlot(Free);
}

void UChaosImpactMyCharaMaker::DeleteSlot(const int32 Slot)
{
	UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	if (!Save->Slots.IsValidIndex(Slot))
	{
		return;
	}
	const FString Name = Save->Slots[Slot].Name;
	Save->Slots[Slot] = FChaosImpactMyCharaLook();
	if (Save->LastSlot == Slot)
	{
		const int32 Made = Save->Slots.IndexOfByPredicate([](const FChaosImpactMyCharaLook& Look) { return Look.bMade; });
		Save->LastSlot = Made != INDEX_NONE ? Made : 0;
	}
	Save->Save();
	Notify(FString::Printf(TEXT("「%s」をけしました"), *Name));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	SelectSlot(Slot);
}

// ---------------------------------------------------------------------------------------------------- The look being made

void UChaosImpactMyCharaMaker::ShowOnModel(const bool bWithPaint)
{
	if (!Preview)
	{
		return;
	}
	Preview->ShowMyChara(Working, false);
	if (bWithPaint)
	{
		TArray<UTexture*> Pictures;
		for (UChaosImpactPaintLayer* Layer : PaintLayers)
		{
			Pictures.Add(Layer && !Layer->IsBlank() ? Layer->GetTexture() : nullptr);
		}
		Preview->ShowPaint(Pictures);
	}
}

void UChaosImpactMyCharaMaker::Changed()
{
	bDirty = true;
	ShowOnModel(false);
}

void UChaosImpactMyCharaMaker::PushUndo(const int32 Key)
{
	const double Now = FPlatformTime::Seconds();
	if (bQuietUndo)
	{
		return;
	}
	if (Key == LastUndoKey && Now - LastUndoAt < 1.0 && UndoLooks.Num() > 0)
	{
		// (A slider dragged or nudged along: one step back takes all of it.)
		LastUndoAt = Now;
		return;
	}
	LastUndoKey = Key;
	LastUndoAt = Now;
	UndoLooks.Add(Working);
	if (UndoLooks.Num() > 60)
	{
		UndoLooks.RemoveAt(0);
	}
}

void UChaosImpactMyCharaMaker::Undo()
{
	if (UndoLooks.Num() == 0)
	{
		Notify(TEXT("もどせる変更はありません"));
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	Working = UndoLooks.Pop();
	LastUndoKey = 0;
	Changed();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
}

void UChaosImpactMyCharaMaker::DragPart(const FVector2D& Delta)
{
	const UChaosImpactPuppetComponent* Model = Preview ? Preview->GetModel() : nullptr;
	const UChaosImpactMyCharaParts* Parts = Model ? Model->GetMyCharaParts() : nullptr;
	const USkinnedMeshComponent* Body = Parts ? Parts->GetBody() : nullptr;
	const FBox2D Shown = GetLayout().Model;
	if (!Body || !IsPartTab() || Shown.GetSize().X <= 1.0)
	{
		return;
	}
	// As far in the world as on the picture (the picture's width is the view's short side), along the camera's right and up.
	const float WorldPerPoint = RadiusNow * 1.05f * 2.0f / FMath::Max(ViewZoom, 0.2f) / static_cast<float>(Shown.GetSize().X);
	const FRotationMatrix Axes((-FRotator(6.0f, ViewYaw, 0.0f).Vector()).Rotation());
	const FVector World = (Axes.GetUnitAxis(EAxis::Y) * Delta.X - Axes.GetUnitAxis(EAxis::Z) * Delta.Y) * WorldPerPoint;
	const FVector InBody = Body->GetComponentTransform().InverseTransformVector(World);
	float Min = 0.0f, Max = 1.0f, Step = 0.1f;
	GetSliderRange(0, Min, Max, Step);
	FChaosImpactMyCharaPiece& Piece = EditedPiece();
	Piece.Offset = FVector(FMath::Clamp(Piece.Offset.X + InBody.X, Min, Max), FMath::Clamp(Piece.Offset.Y + InBody.Y, Min, Max),
		FMath::Clamp(Piece.Offset.Z + InBody.Z, Min, Max));
	Changed();
}

FName UChaosImpactMyCharaMaker::ThumbKey(const EChaosImpactMyCharaSlot Slot, const int32 Choice)
{
	return FName(*FString::Printf(TEXT("%d_%d"), static_cast<int32>(Slot), Choice));
}

bool UChaosImpactMyCharaMaker::HasThumb(const EChaosImpactMyCharaSlot Slot, const int32 Choice) const
{
	return Thumbs.Contains(ThumbKey(Slot, Choice));
}

void UChaosImpactMyCharaMaker::UpdateThumbs()
{
	if (Page != EPage::Edit || !IsPartTab())
	{
		return;
	}
#if !UE_BUILD_SHIPPING
	// Development (-CISaveMyCharaThumbs): every kind's pictures filmed and written to Content/UI/MyCharaParts (packed with the
	// game: a phone's renderer cannot film them).
	static const bool bSaveAll = FParse::Param(FCommandLine::Get(), TEXT("CISaveMyCharaThumbs"));
#else
	constexpr bool bSaveAll = false;
#endif
	int32 Made = 0;
	for (int32 KindIndex = 0; KindIndex < TabCount - 1; ++KindIndex)
	{
	// The tab's parts (or, saving them all, every kind's), two a frame.
	const EChaosImpactMyCharaSlot Kind = bSaveAll ? static_cast<EChaosImpactMyCharaSlot>(KindIndex) : TabSlot();
	if (!bSaveAll && KindIndex > 0)
	{
		break;
	}
	for (int32 Choice = 0; Choice < ChaosImpactMyChara::GetParts(Kind).Num() && Made < 2; ++Choice)
	{
		const FName Key = ThumbKey(Kind, Choice);
		if (Thumbs.Contains(Key))
		{
			continue;
		}
		const FString File = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("UI/MyCharaParts"),
			FString::Printf(TEXT("Part_%d_%d.png"), static_cast<int32>(Kind), Choice));
		if (!bSaveAll)
		{
			if (UTexture2D* Saved = FImageUtils::ImportFileAsTexture2D(File))
			{
				Thumbs.Add(Key, Saved);
				FSlateBrush Brush;
				Brush.SetResourceObject(Saved);
				Brush.ImageSize = FVector2D(Saved->GetSizeX(), Saved->GetSizeY());
				Brush.DrawAs = ESlateBrushDrawType::Image;
				ThumbBrushes.Add(Key, Brush);
				continue;
			}
		}
		if (!ThumbCamera || !ThumbMesh)
		{
			Thumbs.Add(Key, nullptr);
			continue;
		}
		UStaticMesh* Mesh = ChaosImpactMyChara::LoadPart(Kind, Choice);
		constexpr int32 ThumbW = 192;
		constexpr int32 ThumbH = 144;
		if (!ThumbTarget)
		{
			ThumbTarget = NewObject<UTextureRenderTarget2D>(this);
			ThumbTarget->ClearColor = FLinearColor(0.42f, 0.47f, 0.56f, 1.0f);
			ThumbTarget->InitCustomFormat(ThumbW, ThumbH, PF_B8G8R8A8, false);
			ThumbTarget->UpdateResourceImmediate(true);
		}
		++Made;
		UTexture2D* Picture = nullptr;
		if (Mesh)
		{
			ThumbMesh->SetStaticMesh(Mesh);
			// (A band round the wrist reads only from aslant; the face's parts, straight on.)
			const FRotator Turn = Kind == EChaosImpactMyCharaSlot::Wrist ? FRotator(-25.0f, 55.0f, 0.0f) : FRotator::ZeroRotator;
			ThumbMesh->SetRelativeRotation(Turn);
			ThumbMesh->SetRelativeLocation(-Turn.RotateVector(Mesh->GetBounds().Origin));
			UMaterialInterface* PartLook = LoadObject<UMaterialInterface>(nullptr, *(ChaosImpactMyChara::Folder + TEXT("/M_CI_MyCharaPart.M_CI_MyCharaPart")));
			const TArray<FStaticMaterial>& Materials = Mesh->GetStaticMaterials();
			for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
			{
				UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(PartLook ? PartLook : Mesh->GetMaterial(Slot), ThumbMesh);
				Look->SetVectorParameterValue(TEXT("Color"), ChaosImpactMyChara::GetSlotColor(Materials[Slot].MaterialSlotName));
				ThumbMesh->SetMaterial(Slot, Look);
			}
			// Fitted with a little room round it (4 : 3).
			const FVector Extent = Kind == EChaosImpactMyCharaSlot::Wrist ? FVector(Mesh->GetBounds().BoxExtent.GetMax()) : Mesh->GetBounds().BoxExtent;
			ThumbCamera->OrthoWidth = FMath::Max(2.0f, FMath::Max(static_cast<float>(Extent.X) * 2.0f, static_cast<float>(Extent.Z) * 2.0f * 4.0f / 3.0f) * 1.3f);
			ThumbCamera->TextureTarget = ThumbTarget;
			ThumbCamera->CaptureScene();
			// Copied into a texture of its own, every pixel solid.
			TArray<FColor> Pixels;
			FTextureRenderTargetResource* Filmed = ThumbTarget->GameThread_GetRenderTargetResource();
			if (Filmed && Filmed->ReadPixels(Pixels) && Pixels.Num() == ThumbW * ThumbH)
			{
				for (FColor& Pixel : Pixels)
				{
					Pixel.A = 255;
				}
				Picture = UTexture2D::CreateTransient(ThumbW, ThumbH, PF_B8G8R8A8);
				if (Picture)
				{
					Picture->SRGB = true;
					void* Data = Picture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
					FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
					Picture->GetPlatformData()->Mips[0].BulkData.Unlock();
					Picture->UpdateResource();
				}
				if (bSaveAll)
				{
					TArray64<uint8> Png;
					FImageUtils::PNGCompressImageArray(ThumbW, ThumbH, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
					FFileHelper::SaveArrayToFile(Png, *File);
				}
			}
		}
		Thumbs.Add(Key, Picture);
		if (!Picture)
		{
			continue;
		}
		FSlateBrush Brush;
		Brush.SetResourceObject(Picture);
		Brush.ImageSize = FVector2D(ThumbW, ThumbH);
		Brush.DrawAs = ESlateBrushDrawType::Image;
		ThumbBrushes.Add(Key, Brush);
	}
	}
}

void UChaosImpactMyCharaMaker::SetTab(const int32 InTab)
{
	const int32 Wanted = FMath::Clamp(InTab, 0, TabCount - 1);
	if (Wanted != Tab)
	{
		Tab = Wanted;
		// (The camera goes to the part's place, square on.)
		ViewYaw = 90.0f;
		ViewZoom = 1.0f;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiTab);
	}
}

void UChaosImpactMyCharaMaker::GetSliderRange(const int32 Slider, float& OutMin, float& OutMax, float& OutStep) const
{
	const EChaosImpactMyCharaSlot Kind = TabSlot();
	const float Reach = Kind == EChaosImpactMyCharaSlot::Hair ? 24.0f : Kind == EChaosImpactMyCharaSlot::Wrist ? 14.0f : 12.0f;
	switch (Slider)
	{
	case 0: case 1: case 2: OutMin = -Reach; OutMax = Reach; OutStep = 0.25f; return;
	case 3: OutMin = 0.3f; OutMax = 3.0f; OutStep = 0.05f; return;
	case 4: case 5: OutMin = 0.4f; OutMax = 2.5f; OutStep = 0.05f; return;
	case 6: OutMin = -180.0f; OutMax = 180.0f; OutStep = 5.0f; return;
	default: OutMin = -90.0f; OutMax = 90.0f; OutStep = 5.0f; return;
	}
}

float UChaosImpactMyCharaMaker::GetSliderValue(const int32 Slider) const
{
	if (!IsPartTab())
	{
		return 0.0f;
	}
	const FChaosImpactMyCharaPiece& Piece = EditedPiece();
	const float Size = FMath::Max(static_cast<float>(Piece.Scale.Y), 0.01f);
	switch (Slider)
	{
	case 0: return static_cast<float>(Piece.Offset.X);
	case 1: return static_cast<float>(Piece.Offset.Z);
	case 2: return static_cast<float>(Piece.Offset.Y);
	case 3: return Size;
	case 4: return static_cast<float>(Piece.Scale.X) / Size;
	case 5: return static_cast<float>(Piece.Scale.Z) / Size;
	case 6: return static_cast<float>(Piece.Rotation.Pitch);
	case 7: return static_cast<float>(Piece.Rotation.Yaw);
	default: return static_cast<float>(Piece.Rotation.Roll);
	}
}

void UChaosImpactMyCharaMaker::SetSliderValue(const int32 Slider, const float InValue)
{
	if (!IsPartTab())
	{
		return;
	}
	float Min = 0.0f, Max = 1.0f, Step = 0.1f;
	GetSliderRange(Slider, Min, Max, Step);
	const float Value = FMath::Clamp(FMath::GridSnap(InValue, Step * 0.2f), Min, Max);
	PushUndo(IdSlider + Slider + Tab * 100);
	FChaosImpactMyCharaPiece& Piece = EditedPiece();
	const float Size = FMath::Max(static_cast<float>(Piece.Scale.Y), 0.01f);
	const float Across = static_cast<float>(Piece.Scale.X) / Size;
	const float Tall = static_cast<float>(Piece.Scale.Z) / Size;
	switch (Slider)
	{
	case 0: Piece.Offset.X = Value; break;
	case 1: Piece.Offset.Z = Value; break;
	case 2: Piece.Offset.Y = Value; break;
	case 3: Piece.Scale = FVector(Across * Value, Value, Tall * Value); break;
	case 4: Piece.Scale.X = Value * Size; break;
	case 5: Piece.Scale.Z = Value * Size; break;
	case 6: Piece.Rotation.Pitch = Value; break;
	case 7: Piece.Rotation.Yaw = Value; break;
	default: Piece.Rotation.Roll = Value; break;
	}
	Changed();
}

FString UChaosImpactMyCharaMaker::SliderText(const int32 Slider) const
{
	const float Value = GetSliderValue(Slider);
	if (Slider <= 2)
	{
		return FString::Printf(TEXT("%+.1f"), Value);
	}
	if (Slider <= 5)
	{
		return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value * 100.0f));
	}
	return FString::Printf(TEXT("%d°"), FMath::RoundToInt(Value));
}

void UChaosImpactMyCharaMaker::NudgeSlider(const int32 Slider, const int32 Steps)
{
	float Min = 0.0f, Max = 1.0f, Step = 0.1f;
	GetSliderRange(Slider, Min, Max, Step);
	SetSliderValue(Slider, GetSliderValue(Slider) + Step * Steps);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

int32 UChaosImpactMyCharaMaker::Accelerated()
{
	const double Now = FPlatformTime::Seconds();
	AdjustRun = Now - LastAdjustAt < 0.2 ? AdjustRun + 1 : 0;
	LastAdjustAt = Now;
	return AdjustRun > 24 ? 4 : AdjustRun > 10 ? 2 : 1;
}

// ---------------------------------------------------------------------------------------------------- Paint and the name

void UChaosImpactMyCharaMaker::EnsurePaintLayers()
{
	const UChaosImpactPuppetComponent* Model = Preview ? Preview->GetModel() : nullptr;
	const int32 Count = FMath::Clamp(Model ? Model->GetPaintLayerCount() : 1, 1, ChaosImpactBodyPaint::MaxLayers);
	while (PaintLayers.Num() < Count)
	{
		UChaosImpactPaintLayer* Layer = NewObject<UChaosImpactPaintLayer>(this);
		Layer->Init();
		PaintLayers.Add(Layer);
	}
	if (PaintLayers.Num() > Count)
	{
		PaintLayers.SetNum(Count);
	}
}

void UChaosImpactMyCharaMaker::LoadPaint(const TArray<FChaosImpactPaintLayerData>& PaintData)
{
	EnsurePaintLayers();
	for (UChaosImpactPaintLayer* Layer : PaintLayers)
	{
		if (Layer && !Layer->IsBlank())
		{
			Layer->Clear();
		}
	}
	for (const FChaosImpactPaintLayerData& Data : PaintData)
	{
		if (PaintLayers.IsValidIndex(Data.Layer) && PaintLayers[Data.Layer])
		{
			PaintLayers[Data.Layer]->FromPng(Data.Png);
		}
	}
}

TArray<FChaosImpactPaintLayerData> UChaosImpactMyCharaMaker::MakePaintData() const
{
	TArray<FChaosImpactPaintLayerData> Out;
	for (int32 Index = 0; Index < PaintLayers.Num(); ++Index)
	{
		if (PaintLayers[Index] && !PaintLayers[Index]->IsBlank())
		{
			FChaosImpactPaintLayerData& Data = Out.AddDefaulted_GetRef();
			Data.Layer = Index;
			Data.Png = PaintLayers[Index]->ToPng();
		}
	}
	return Out;
}

void UChaosImpactMyCharaMaker::OpenPaint()
{
	if (!Preview || !Preview->GetModel())
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	if (!Studio)
	{
		Studio = NewObject<UChaosImpactPaintStudio>(this);
	}
	EnsurePaintLayers();
	ShowOnModel(true);
	TArray<UChaosImpactPaintLayer*> Layers;
	for (UChaosImpactPaintLayer* Layer : PaintLayers)
	{
		Layers.Add(Layer);
	}
	// (The studio has the camera now: it starts from the whole model, square on.)
	Preview->EndPaintView();
	Dragging = DragNone;
	StickTurn = 0.0f;
	StickZoom = 0.0f;
	Studio->Open(Controller.Get(), Preview, Layers, McBodyColour(Working, 0).ToFColor(true), 0.0f);
}

void UChaosImpactMyCharaMaker::OpenNaming()
{
	Dragging = DragNone;
	Naming.Open(Working.Name, TEXT("マイキャラの名前"));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
}

void UChaosImpactMyCharaMaker::FinishNaming()
{
	FString Name;
	if (Naming.ConsumeResult(Name) != FChaosImpactNameEntry::EResult::Done)
	{
		return;
	}
	Name = Name.TrimStartAndEnd().Left(12);
	if (!Name.IsEmpty() && Name != Working.Name)
	{
		PushUndo(IdName);
		Working.Name = Name;
		bDirty = true;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
	}
}

bool UChaosImpactMyCharaMaker::HandleCharacter(const TCHAR Letter)
{
	if (!bOpen || !Naming.IsOpen())
	{
		return false;
	}
	const bool bUsed = Naming.HandleCharacter(Letter);
	FinishNaming();
	return bUsed;
}

// ---------------------------------------------------------------------------------------------------- Layout

UChaosImpactMyCharaMaker::FLayout UChaosImpactMyCharaMaker::GetLayout() const
{
	FLayout L;
	L.bUpright = McUpright();
	if (!L.bUpright)
	{
		L.Model = Page == EPage::Slots ? McBox(1030.0f, 104.0f, 480.0f, 640.0f) : McBox(262.0f, 96.0f, 480.0f, 640.0f);
		L.Panel = McBox(770.0f, 96.0f, 790.0f, 664.0f);
		L.Bottom = McBox(770.0f, 776.0f, 790.0f, 70.0f);
	}
	else
	{
		L.Model = Page == EPage::Slots ? McBox(250.0f, 96.0f, 400.0f, 533.0f) : McBox(40.0f, 96.0f, 360.0f, 480.0f);
		L.Panel = McBox(40.0f, 776.0f, 820.0f, 690.0f);
		L.Bottom = McBox(40.0f, 1480.0f, 820.0f, 86.0f);
	}
	return L;
}

FBox2D UChaosImpactMyCharaMaker::SliderTrack(const int32 Slider) const
{
	const FBox2D Row = FindControl(IdSlider + Slider);
	if (!Row.bIsValid)
	{
		return Row;
	}
	return FBox2D(FVector2D(Row.Min.X + 128.0f, Row.Min.Y), FVector2D(Row.Max.X - 56.0f, Row.Max.Y));
}

FBox2D UChaosImpactMyCharaMaker::DialogRect(const int32 Choice) const
{
	const bool bUpright = McUpright();
	const float W = bUpright ? 760.0f : 760.0f;
	const float X0 = bUpright ? 70.0f : 420.0f;
	const float Y = bUpright ? 860.0f : 520.0f;
	const int32 Count = DialogChoices();
	const float Gap = 14.0f;
	const float Each = (W - 40.0f - Gap * (Count - 1)) / Count;
	return McBox(X0 + 20.0f + Choice * (Each + Gap), Y, Each, 70.0f);
}

void UChaosImpactMyCharaMaker::GetControls(TArray<FControl>& Out, const bool bUnderDialog) const
{
	Out.Reset();
	const FLayout L = GetLayout();
	if (Dialog != EDialog::None && !bUnderDialog)
	{
		for (int32 Choice = 0; Choice < DialogChoices(); ++Choice)
		{
			Out.Add({IdDialog + Choice, DialogRect(Choice)});
		}
		return;
	}
	if (Page == EPage::Slots)
	{
		for (int32 Slot = 0; Slot < UChaosImpactMyCharaSave::SlotCount; ++Slot)
		{
			const int32 Column = L.bUpright ? Slot % 2 : Slot % 5;
			const int32 Row = L.bUpright ? Slot / 2 : Slot / 5;
			Out.Add({IdCard + Slot, L.bUpright ? McBox(40.0f + Column * 420.0f, 650.0f + Row * 112.0f, 400.0f, 100.0f)
				: McBox(70.0f + Column * 186.0f, 130.0f + Row * 176.0f, 172.0f, 160.0f)});
		}
		if (L.bUpright)
		{
			Out.Add({IdSlotButton + 0, McBox(40.0f, 1230.0f, 400.0f, 96.0f)});
			Out.Add({IdSlotButton + 1, McBox(460.0f, 1230.0f, 190.0f, 96.0f)});
			Out.Add({IdSlotButton + 2, McBox(670.0f, 1230.0f, 190.0f, 96.0f)});
			Out.Add({IdSlotButton + 3, McBox(40.0f, 1460.0f, 820.0f, 96.0f)});
		}
		else
		{
			Out.Add({IdSlotButton + 0, McBox(70.0f, 500.0f, 360.0f, 80.0f)});
			Out.Add({IdSlotButton + 1, McBox(450.0f, 500.0f, 250.0f, 80.0f)});
			Out.Add({IdSlotButton + 2, McBox(720.0f, 500.0f, 250.0f, 80.0f)});
			Out.Add({IdSlotButton + 3, McBox(70.0f, 776.0f, 300.0f, 70.0f)});
		}
		Out.Add({IdModel, L.Model});
		return;
	}

	// The maker: the tabs, the model, ペイント, the tab's page, 保存 and もどる.
	for (int32 Index = 0; Index < TabCount; ++Index)
	{
		Out.Add({IdTab + Index, L.bUpright ? McBox(40.0f + (Index % 5) * 166.0f, 596.0f + (Index / 5) * 84.0f, 156.0f, 74.0f)
			: McBox(40.0f, 96.0f + Index * 72.0f, 200.0f, 64.0f)});
	}
	if (IsPartTab())
	{
		// Over the model's top: what a drag on it does.
		const float ToggleW = static_cast<float>(L.Model.GetSize().X) * 0.5f - 14.0f;
		Out.Add({IdMoveMode, McBox(static_cast<float>(L.Model.Min.X) + 10.0f, static_cast<float>(L.Model.Min.Y) + 10.0f, ToggleW, 50.0f)});
		Out.Add({IdTurnMode, McBox(static_cast<float>(L.Model.GetCenter().X) + 4.0f, static_cast<float>(L.Model.Min.Y) + 10.0f, ToggleW, 50.0f)});
	}
	Out.Add({IdModel, L.Model});
	Out.Add({IdPaint, L.bUpright ? McBox(420.0f, 470.0f, 440.0f, 100.0f) : McBox(262.0f, 776.0f, 480.0f, 70.0f)});
	if (L.bUpright)
	{
		Out.Add({IdUndo, McBox(420.0f, 360.0f, 440.0f, 90.0f)});
		Out.Add({IdSave, McBox(40.0f, 1480.0f, 400.0f, 86.0f)});
		Out.Add({IdBack, McBox(460.0f, 1480.0f, 400.0f, 86.0f)});
	}
	else
	{
		Out.Add({IdUndo, McBox(770.0f, 776.0f, 300.0f, 70.0f)});
		Out.Add({IdSave, McBox(1150.0f, 776.0f, 200.0f, 70.0f)});
		Out.Add({IdBack, McBox(1360.0f, 776.0f, 200.0f, 70.0f)});
	}
	const FBox2D Inner(L.Panel.Min + FVector2D(20.0f, 20.0f), L.Panel.Max - FVector2D(20.0f, 20.0f));
	const float X0 = static_cast<float>(Inner.Min.X);
	const float Y0 = static_cast<float>(Inner.Min.Y);
	const float W = static_cast<float>(Inner.GetSize().X);
	if (!IsPartTab())
	{
		// からだ: the sleeves, the four colours (one chosen for the palette), the palette, the name.
		const float ChipW = (W - 120.0f - 10.0f) * 0.5f;
		Out.Add({IdSleeves + 0, McBox(X0 + 120.0f, Y0, ChipW, 56.0f)});
		Out.Add({IdSleeves + 1, McBox(X0 + 130.0f + ChipW, Y0, ChipW, 56.0f)});
		for (int32 Part = 0; Part < ChaosImpactMyChara::BodyColourCount; ++Part)
		{
			Out.Add({IdBodyPart + Part, McBox(X0, Y0 + 76.0f + Part * 60.0f, W, 52.0f)});
		}
		const int32 Swatches = ChaosImpactMyChara::GetPalette().Num() + 1;
		const int32 Across = FMath::Max(1, FMath::FloorToInt((W + 8.0f) / 60.0f));
		for (int32 Swatch = 0; Swatch < Swatches; ++Swatch)
		{
			Out.Add({IdSwatch + Swatch, McBox(X0 + (Swatch % Across) * 60.0f, Y0 + 410.0f + (Swatch / Across) * 60.0f, 52.0f, 52.0f)});
		}
		Out.Add({IdName, McBox(X0, Y0 + 410.0f + FMath::DivideAndRoundUp(Swatches, Across) * 60.0f + 16.0f, W, 60.0f)});
		return;
	}
	// A part: its choices, its colour, how it sits.
	const EChaosImpactMyCharaSlot Kind = TabSlot();
	const int32 Chips = ChaosImpactMyChara::GetParts(Kind).Num() + (ChaosImpactMyChara::GetSlot(Kind).bOptional ? 1 : 0);
	const int32 ChipsAcross = FMath::Max(1, FMath::FloorToInt((W + 10.0f) / 190.0f));
	// (Upright, for fingers: the sliders' rows taller, the choices a little lower.)
	const float ChipH = L.bUpright ? 96.0f : 100.0f;
	const float RowH = L.bUpright ? 56.0f : 48.0f;
	const float ChipW = (W - 10.0f * (ChipsAcross - 1)) / ChipsAcross;
	for (int32 Chip = 0; Chip < Chips; ++Chip)
	{
		Out.Add({IdChoice + Chip, McBox(X0 + (Chip % ChipsAcross) * (ChipW + 10.0f), Y0 + 30.0f + (Chip / ChipsAcross) * (ChipH + 8.0f), ChipW, ChipH)});
	}
	const float ColourY = Y0 + 30.0f + FMath::DivideAndRoundUp(Chips, ChipsAcross) * (ChipH + 8.0f) + 26.0f;
	const int32 Swatches = ChaosImpactMyChara::GetPalette().Num() + 1;
	const float SwatchStep = FMath::Min(50.0f, (W + 6.0f) / Swatches);
	for (int32 Swatch = 0; Swatch < Swatches; ++Swatch)
	{
		Out.Add({IdSwatch + Swatch, McBox(X0 + Swatch * SwatchStep, ColourY, SwatchStep - 6.0f, 44.0f)});
	}
	const float SlidersY = ColourY + 76.0f;
	const float ColumnW = (W - 16.0f) * 0.5f;
	for (int32 Slider = 0; Slider < SliderCount; ++Slider)
	{
		const int32 Column = Slider < 5 ? 0 : 1;
		const int32 Row = Slider < 5 ? Slider : Slider - 5;
		const FBox2D RowBox = McBox(X0 + Column * (ColumnW + 16.0f), SlidersY + Row * (RowH + 6.0f), ColumnW, RowH);
		Out.Add({IdSlider + Slider, RowBox});
		Out.Add({IdMinus + Slider, McBox(static_cast<float>(RowBox.Min.X) + 78.0f, static_cast<float>(RowBox.Min.Y), 44.0f, RowH)});
		Out.Add({IdPlus + Slider, McBox(static_cast<float>(RowBox.Max.X) - 48.0f, static_cast<float>(RowBox.Min.Y), 48.0f, RowH)});
	}
	Out.Add({IdResetPart, McBox(X0 + ColumnW + 16.0f, SlidersY + 4 * (RowH + 6.0f), ColumnW, RowH)});
}

FBox2D UChaosImpactMyCharaMaker::FindControl(const int32 Id) const
{
	// (The page's controls, a question up or not: the dialog's answers are found among them too.)
	TArray<FControl> Controls;
	GetControls(Controls, true);
	if (Dialog != EDialog::None)
	{
		for (int32 Choice = 0; Choice < DialogChoices(); ++Choice)
		{
			Controls.Add({IdDialog + Choice, DialogRect(Choice)});
		}
	}
	for (const FControl& Control : Controls)
	{
		if (Control.Id == Id)
		{
			return Control.Rect;
		}
	}
	return FBox2D(ForceInit);
}

// ---------------------------------------------------------------------------------------------------- Pressing things

void UChaosImpactMyCharaMaker::Press(const int32 Id)
{
	if (Dialog != EDialog::None)
	{
		const int32 Choice = Id - IdDialog;
		if (Dialog == EDialog::Delete)
		{
			Dialog = EDialog::None;
			if (Choice == 0)
			{
				DeleteSlot(SlotCursor);
			}
			else
			{
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
			}
			Cursor = IdSlotButton + 2;
		}
		else if (Dialog == EDialog::Leave)
		{
			Dialog = EDialog::None;
			if (Choice == 0)
			{
				SaveWorking();
				if (!bDirty)
				{
					LeaveEdit();
				}
			}
			else if (Choice == 1)
			{
				LeaveEdit();
			}
			else
			{
				Cursor = IdBack;
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
			}
		}
		return;
	}
	if (Page == EPage::Slots)
	{
		const bool bMade = UChaosImpactMyCharaSave::Load()->Slots[SlotCursor].bMade;
		if (Id >= IdCard && Id < IdCard + UChaosImpactMyCharaSave::SlotCount)
		{
			if (Id - IdCard == SlotCursor)
			{
				BeginEdit(SlotCursor);
				return;
			}
			Cursor = Id;
			SelectSlot(Id - IdCard);
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
		}
		else if (Id == IdSlotButton + 0) { BeginEdit(SlotCursor); }
		else if (Id == IdSlotButton + 1) { CopySlot(SlotCursor); }
		else if (Id == IdSlotButton + 2)
		{
			if (!bMade)
			{
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
				return;
			}
			Dialog = EDialog::Delete;
			Cursor = IdDialog + 1;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
		}
		else if (Id == IdSlotButton + 3) { Back(); }
		return;
	}
	if (Id >= IdTab && Id < IdTab + TabCount)
	{
		SetTab(Id - IdTab);
		Cursor = Id;
	}
	else if (Id == IdPaint) { OpenPaint(); }
	else if (Id == IdUndo) { Undo(); }
	else if (Id == IdMoveMode || Id == IdTurnMode)
	{
		bMovePart = Id == IdMoveMode;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (Id == IdSave) { SaveWorking(); }
	else if (Id == IdBack) { Back(); }
	else if (Id == IdName) { OpenNaming(); }
	else if (Id >= IdSleeves && Id < IdSleeves + 2)
	{
		PushUndo(Id);
		Working.Sleeves = static_cast<uint8>(Id - IdSleeves);
		Changed();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (Id >= IdBodyPart && Id < IdBodyPart + ChaosImpactMyChara::BodyColourCount)
	{
		BodyPart = Id - IdBodyPart;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
	}
	else if (Id >= IdSwatch && Id < IdSwatch + 64)
	{
		const int32 Swatch = Id - IdSwatch;
		const TArray<FLinearColor>& Palette = ChaosImpactMyChara::GetPalette();
		const FLinearColor Colour = Palette.IsValidIndex(Swatch - 1) ? Palette[Swatch - 1] : FLinearColor::White;
		PushUndo(Id + Tab * 100 + BodyPart * 10000);
		if (!IsPartTab())
		{
			Working.BodyColors[BodyPart] = Swatch == 0 ? FLinearColor(1.0f, 1.0f, 1.0f, 0.0f) : FLinearColor(Colour.R, Colour.G, Colour.B, 1.0f);
		}
		else
		{
			EditedPiece().bColored = Swatch != 0;
			EditedPiece().Color = Colour;
		}
		Changed();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (Id >= IdChoice && Id < IdChoice + 64 && IsPartTab())
	{
		const bool bOptional = ChaosImpactMyChara::GetSlot(TabSlot()).bOptional;
		PushUndo(Id + Tab * 100);
		EditedPiece().Choice = Id - IdChoice - (bOptional ? 1 : 0);
		Changed();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
	}
	else if (Id >= IdMinus && Id < IdMinus + SliderCount) { NudgeSlider(Id - IdMinus, -1); }
	else if (Id >= IdPlus && Id < IdPlus + SliderCount) { NudgeSlider(Id - IdPlus, 1); }
	else if (Id == IdResetPart && IsPartTab())
	{
		PushUndo(Id + Tab * 100);
		FChaosImpactMyCharaPiece& Piece = EditedPiece();
		Piece.Offset = FVector::ZeroVector;
		Piece.Rotation = FRotator::ZeroRotator;
		Piece.Scale = FVector::OneVector;
		Changed();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
}

void UChaosImpactMyCharaMaker::Back()
{
	if (Naming.IsOpen())
	{
		return;
	}
	if (Dialog != EDialog::None)
	{
		// (Back: いいえ / つづける.)
		Press(IdDialog + DialogChoices() - 1);
		return;
	}
	if (Page == EPage::Edit)
	{
		if (bDirty)
		{
			Dialog = EDialog::Leave;
			DialogCursor = 0;
			Cursor = IdDialog;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
			return;
		}
		LeaveEdit();
		return;
	}
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	if (AChaosImpactPlayerController* Owner = Controller.Get())
	{
		Owner->ShowMenuScreen(EChaosImpactScreen::MyRoom);
	}
}

void UChaosImpactMyCharaMaker::MoveCursor(const int32 Columns, const int32 Rows)
{
	// On a slider, left and right move it.
	if (Columns != 0 && Rows == 0 && Cursor >= IdSlider && Cursor < IdSlider + SliderCount && Page == EPage::Edit && Dialog == EDialog::None)
	{
		NudgeSlider(Cursor - IdSlider, Columns * Accelerated());
		return;
	}
	TArray<FControl> Controls;
	GetControls(Controls);
	const FControl* From = Controls.FindByPredicate([this](const FControl& Control) { return Control.Id == Cursor; });
	if (!From)
	{
		Cursor = Controls.Num() > 0 ? Controls[0].Id : Cursor;
		return;
	}
	const FVector2D Here = From->Rect.GetCenter();
	const FVector2D Way(Columns, Rows);
	const FControl* Best = nullptr;
	double BestScore = TNumericLimits<double>::Max();
	for (const FControl& Control : Controls)
	{
		if (Control.Id == Cursor || Control.Id == IdModel || (Control.Id >= IdMinus && Control.Id < IdPlus + SliderCount))
		{
			continue;
		}
		const FVector2D To = Control.Rect.GetCenter() - Here;
		const double Along = To.X * Way.X + To.Y * Way.Y;
		if (Along <= 4.0)
		{
			continue;
		}
		const double Across = FMath::Abs(To.X * Way.Y - To.Y * Way.X);
		const double Score = Along + Across * 2.5;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = &Control;
		}
	}
	if (Best)
	{
		Cursor = Best->Id;
		if (Page == EPage::Slots && Cursor >= IdCard && Cursor < IdCard + UChaosImpactMyCharaSave::SlotCount)
		{
			SelectSlot(Cursor - IdCard);
		}
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
	}
}

// ---------------------------------------------------------------------------------------------------- Input

bool UChaosImpactMyCharaMaker::HandleKeyDown(const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (!bOpen || Key.IsMouseButton())
	{
		return false;
	}
	if (IsPainting())
	{
		return Studio->HandleKeyDown(Event);
	}
	const FKey MenuKey = ChaosImpactSettings::ToMenuKey(Key, Event.GetInputDeviceId().GetId());
	const bool bRepeat = Event.IsRepeat();
	if (Naming.IsOpen())
	{
		Naming.HandleKey(MenuKey, bRepeat);
		FinishNaming();
		return true;
	}
	const bool bNavKey = McIsAny(MenuKey, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W, EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S,
		EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D, EKeys::Gamepad_FaceButton_Bottom,
		EKeys::Enter, EKeys::SpaceBar});
	if (bNavKey && !bKeyNav)
	{
		// (The first press only shows where the cursor is.)
		bKeyNav = true;
		TArray<FControl> Shown;
		GetControls(Shown);
		if (!Shown.ContainsByPredicate([this](const FControl& Control) { return Control.Id == Cursor; }) && Shown.Num() > 0)
		{
			Cursor = Shown[0].Id;
		}
		if (!McIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar}))
		{
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
			return true;
		}
	}
	if (Page == EPage::Edit && Dialog == EDialog::None && !bRepeat && MenuKey == EKeys::Z && Event.IsControlDown()) { Undo(); return true; }
	if (McIsAny(MenuKey, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { MoveCursor(0, -1); }
	else if (McIsAny(MenuKey, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { MoveCursor(0, 1); }
	else if (McIsAny(MenuKey, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A})) { MoveCursor(-1, 0); }
	else if (McIsAny(MenuKey, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D})) { MoveCursor(1, 0); }
	else if (!bRepeat && McIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar})) { Press(Cursor); }
	else if (!bRepeat && McIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace})) { Back(); }
	else if (Dialog != EDialog::None) {}
	else if (Page == EPage::Edit && McIsAny(MenuKey, {EKeys::Gamepad_LeftShoulder, EKeys::Q})) { SetTab((Tab + TabCount - 1) % TabCount); Cursor = IdTab + Tab; }
	else if (Page == EPage::Edit && McIsAny(MenuKey, {EKeys::Gamepad_RightShoulder, EKeys::E})) { SetTab((Tab + 1) % TabCount); Cursor = IdTab + Tab; }
	else if (Page == EPage::Edit && !bRepeat && McIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Top, EKeys::P})) { OpenPaint(); }
	else if (Page == EPage::Edit && !bRepeat && McIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Left, EKeys::F})) { SaveWorking(); }
	else if (Page == EPage::Edit && !bRepeat && McIsAny(MenuKey, {EKeys::Gamepad_Special_Left, EKeys::N})) { OpenNaming(); }
	else if (Page == EPage::Edit && !bRepeat && MenuKey == EKeys::R) { Press(IdResetPart); }
	else if (McIsAny(MenuKey, {EKeys::Z, EKeys::X})) { ViewYaw += MenuKey == EKeys::Z ? -10.0f : 10.0f; }
	else if (MenuKey == EKeys::Gamepad_RightTrigger) { ViewZoom = FMath::Clamp(ViewZoom * 1.15f, 1.0f, 3.0f); }
	else if (MenuKey == EKeys::Gamepad_LeftTrigger) { ViewZoom = FMath::Clamp(ViewZoom / 1.15f, 1.0f, 3.0f); }
	return true;
}

bool UChaosImpactMyCharaMaker::HandleKeyUp(const FKeyEvent& Event)
{
	return bOpen && IsPainting() && Studio->HandleKeyUp(Event);
}

bool UChaosImpactMyCharaMaker::HandleAnalog(const FAnalogInputEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (!bOpen)
	{
		return false;
	}
	if (IsPainting())
	{
		return Studio->HandleAnalog(Event);
	}
	if (Naming.IsOpen())
	{
		Naming.HandleAnalog(Key, Event.GetAnalogValue());
		return true;
	}
	if (Key == EKeys::Gamepad_RightX)
	{
		StickTurn = FMath::Abs(Event.GetAnalogValue()) > 0.25f ? Event.GetAnalogValue() : 0.0f;
		return true;
	}
	if (Key == EKeys::Gamepad_RightY)
	{
		StickZoom = FMath::Abs(Event.GetAnalogValue()) > 0.25f ? Event.GetAnalogValue() : 0.0f;
		return true;
	}
	if (Key != EKeys::Gamepad_LeftX && Key != EKeys::Gamepad_LeftY)
	{
		return false;
	}
	const bool bY = Key == EKeys::Gamepad_LeftY;
	const float Value = Event.GetAnalogValue();
	bool& bHeld = bStickHeld[bY ? 1 : 0];
	if (FMath::Abs(Value) < 0.35f)
	{
		bHeld = false;
		return true;
	}
	bKeyNav = true;
	const bool bSlider = !bY && Cursor >= IdSlider && Cursor < IdSlider + SliderCount;
	if (FMath::Abs(Value) >= 0.65f && (!bHeld || FPlatformTime::Seconds() >= NextStickRepeatAt))
	{
		NextStickRepeatAt = FPlatformTime::Seconds() + (bSlider ? 0.05 : bHeld ? 0.1 : 0.35);
		bHeld = true;
		MoveCursor(bY ? 0 : (Value > 0.0f ? 1 : -1), bY ? (Value > 0.0f ? -1 : 1) : 0);
	}
	return true;
}

void UChaosImpactMyCharaMaker::PickSlider(const int32 Slider, const FVector2D& Point)
{
	const FBox2D Track = SliderTrack(Slider);
	if (!Track.bIsValid)
	{
		return;
	}
	float Min = 0.0f, Max = 1.0f, Step = 0.1f;
	GetSliderRange(Slider, Min, Max, Step);
	const float T = FMath::Clamp(static_cast<float>((Point.X - Track.Min.X) / FMath::Max(Track.GetSize().X, 1.0)), 0.0f, 1.0f);
	SetSliderValue(Slider, FMath::GridSnap(FMath::Lerp(Min, Max, T), Step));
}

bool UChaosImpactMyCharaMaker::HandleMouseDown(const FVector2D& Point, const FKey& Button, const bool bAlt)
{
	if (!bOpen)
	{
		return false;
	}
	if (IsPainting())
	{
		Studio->HandleMouseDown(Point, Button, bAlt);
		return true;
	}
	if (Naming.IsOpen())
	{
		Naming.HandleClick(Point);
		FinishNaming();
		return true;
	}
	bKeyNav = false;
	if (Button == EKeys::RightMouseButton && GetLayout().Model.IsInside(Point))
	{
		// (The right button always turns the camera.)
		Dragging = DragModel;
		LastMouse = Point;
		return true;
	}
	if (Button != EKeys::LeftMouseButton && Button != EKeys::Invalid)
	{
		return true;
	}
	TArray<FControl> Controls;
	GetControls(Controls);
	// (The − / + buttons sit over their slider's row: they first.)
	Controls.StableSort([](const FControl& A, const FControl& B)
	{
		const bool bAButton = A.Id >= IdMinus && A.Id < IdPlus + SliderCount;
		const bool bBButton = B.Id >= IdMinus && B.Id < IdPlus + SliderCount;
		return bAButton && !bBButton;
	});
	for (const FControl& Control : Controls)
	{
		if (!Control.Rect.IsInside(Point))
		{
			continue;
		}
		LastMouse = Point;
		if (Control.Id == IdModel)
		{
			// On a part's tab the part follows the drag (or the camera turns, as chosen over the model).
			Dragging = Page == EPage::Edit && IsPartTab() && bMovePart && EditedPiece().Choice != INDEX_NONE ? IdMoveMode : DragModel;
			if (Dragging == IdMoveMode)
			{
				PushUndo(IdMoveMode + Tab * 100);
				LastUndoAt = -100.0;
			}
			return true;
		}
		if (Control.Id >= IdSlider && Control.Id < IdSlider + SliderCount)
		{
			Cursor = Control.Id;
			if (SliderTrack(Control.Id - IdSlider).IsInside(Point))
			{
				Dragging = Control.Id;
				PickSlider(Control.Id - IdSlider, Point);
			}
			return true;
		}
		if (!(Control.Id >= IdMinus && Control.Id < IdPlus + SliderCount))
		{
			Cursor = Control.Id;
		}
		else
		{
			Cursor = IdSlider + (Control.Id - (Control.Id >= IdPlus ? IdPlus : IdMinus));
		}
		Press(Control.Id);
		return true;
	}
	return true;
}

void UChaosImpactMyCharaMaker::TouchStart(const int32 Finger, const FVector2D& Point)
{
	if (!bOpen)
	{
		return;
	}
	Fingers.Add(Finger, Point);
	if (Fingers.Num() == 1)
	{
		FirstFinger = Finger;
		bPinching = false;
		HandleMouseDown(Point, EKeys::LeftMouseButton, false);
		return;
	}
	const FBox2D Shown = GetLayout().Model;
	TArray<FVector2D> Two;
	Fingers.GenerateValueArray(Two);
	if (Fingers.Num() == 2 && !IsPainting() && !Naming.IsOpen() && Dialog == EDialog::None && Page == EPage::Edit
		&& Shown.IsInside(Two[0]) && Shown.IsInside(Two[1]))
	{
		// Two fingers on the model: pinch and twist (whatever the first one was doing stops).
		bPinching = true;
		// (The first finger's press on the part already kept the look for ひとつもどす.)
		const bool bKept = Dragging == IdMoveMode;
		Dragging = DragNone;
		const FVector2D Span = Two[1] - Two[0];
		PinchStartDistance = FMath::Max(static_cast<float>(Span.Size()), 10.0f);
		PinchStartAngle = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Span.Y), static_cast<float>(Span.X)));
		PinchStartSize = GetSliderValue(3);
		PinchStartTurn = GetSliderValue(6);
		PinchStartZoom = ViewZoom;
		if (IsPartTab() && !bKept)
		{
			PushUndo(IdModel + 50 + Tab * 100);
		}
		LastUndoKey = 0;
	}
}

void UChaosImpactMyCharaMaker::TouchMove(const int32 Finger, const FVector2D& Point)
{
	if (!bOpen || !Fingers.Contains(Finger))
	{
		return;
	}
	Fingers[Finger] = Point;
	if (bPinching && Fingers.Num() >= 2)
	{
		TArray<FVector2D> Two;
		Fingers.GenerateValueArray(Two);
		const FVector2D Span = Two[1] - Two[0];
		const float Ratio = static_cast<float>(Span.Size()) / PinchStartDistance;
		float Turned = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Span.Y), static_cast<float>(Span.X))) - PinchStartAngle;
		Turned = FMath::UnwindDegrees(Turned);
		if (IsPartTab() && EditedPiece().Choice != INDEX_NONE)
		{
			bQuietUndo = true;
			SetSliderValue(3, PinchStartSize * Ratio);
			SetSliderValue(6, FMath::UnwindDegrees(PinchStartTurn - Turned));
			bQuietUndo = false;
		}
		else
		{
			ViewZoom = FMath::Clamp(PinchStartZoom * Ratio, 1.0f, 3.0f);
		}
		return;
	}
	if (Finger == FirstFinger)
	{
		HandleMouseMove(Point, true);
	}
}

void UChaosImpactMyCharaMaker::TouchEnd(const int32 Finger, const FVector2D& Point)
{
	Fingers.Remove(Finger);
	if (Fingers.Num() == 0)
	{
		bPinching = false;
		if (bOpen)
		{
			HandleMouseUp(Point, EKeys::LeftMouseButton);
			HandleMouseMove(Point, false);
		}
		FirstFinger = INDEX_NONE;
	}
}

bool UChaosImpactMyCharaMaker::HandleMouseUp(const FVector2D& Point, const FKey& Button)
{
	if (!bOpen)
	{
		return false;
	}
	Dragging = DragNone;
	if (IsPainting())
	{
		Studio->HandleMouseUp(Point, Button);
	}
	return true;
}

void UChaosImpactMyCharaMaker::HandleMouseMove(const FVector2D& Point, const bool bDraggingNow)
{
	if (!bOpen)
	{
		return;
	}
	if (IsPainting())
	{
		Studio->HandleMouseMove(Point);
		return;
	}
	if (Naming.IsOpen())
	{
		Naming.HandleMouseMove(Point);
		return;
	}
	if (!bDraggingNow)
	{
		Dragging = DragNone;
		// What the mouse is over (lit; by touch nothing hovers).
		Hover = 0;
		if (!UChaosImpactMenuWidget::IsPhoneBuild())
		{
			TArray<FControl> Controls;
			GetControls(Controls);
			for (const FControl& Control : Controls)
			{
				if (Control.Id != IdModel && Control.Rect.IsInside(Point))
				{
					Hover = Control.Id;
					if (Control.Id < IdMinus || Control.Id >= IdPlus + SliderCount)
					{
						break;
					}
				}
			}
			if (Hover != 0 && (Point - LastMouse).SizeSquared() > 4.0)
			{
				bKeyNav = false;
			}
		}
		LastMouse = Point;
	}
	else if (Dragging == IdMoveMode)
	{
		DragPart(Point - LastMouse);
		LastMouse = Point;
	}
	else if (Dragging == DragModel)
	{
		ViewYaw -= static_cast<float>(Point.X - LastMouse.X) * 0.5f;
		LastMouse = Point;
	}
	else if (Dragging >= IdSlider && Dragging < IdSlider + SliderCount)
	{
		PickSlider(Dragging - IdSlider, Point);
	}
}

bool UChaosImpactMyCharaMaker::HandleWheel(const FVector2D& Point, const float Delta, const bool bCtrl)
{
	if (!bOpen)
	{
		return false;
	}
	if (IsPainting())
	{
		Studio->HandleWheel(Point, Delta, bCtrl);
		return true;
	}
	if (GetLayout().Model.IsInside(Point))
	{
		ViewZoom = FMath::Clamp(ViewZoom * (Delta > 0.0f ? 1.12f : 1.0f / 1.12f), 1.0f, 3.0f);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------- Each frame

void UChaosImpactMyCharaMaker::UpdateCamera(const float DeltaSeconds)
{
	if (!Preview || !Preview->IsPaintView())
	{
		return;
	}
	FVector Focus = BodyFocus;
	float Radius = BodyRadius;
	const UChaosImpactPuppetComponent* Model = Preview->GetModel();
	const UChaosImpactMyCharaParts* Parts = Model ? Model->GetMyCharaParts() : nullptr;
	if (Page == EPage::Edit && IsPartTab() && Parts)
	{
		// Close on the part's place: the face (all its parts the same view), the head for hair, the wrist.
		const EChaosImpactMyCharaSlot Kind = TabSlot();
		const EChaosImpactMyCharaSlot Place = Kind == EChaosImpactMyCharaSlot::Hair || Kind == EChaosImpactMyCharaSlot::Wrist ? Kind
			: EChaosImpactMyCharaSlot::Nose;
		FVector At;
		FVector Face;
		if (Parts->GetSlotWorld(Place, At))
		{
			if (Kind == EChaosImpactMyCharaSlot::Hair && Parts->GetSlotWorld(EChaosImpactMyCharaSlot::Nose, Face))
			{
				At = FMath::Lerp(Face, At, 0.55f);
			}
			Focus = At;
			Radius = BodyHeight * (Kind == EChaosImpactMyCharaSlot::Hair ? 0.11f : Kind == EChaosImpactMyCharaSlot::Wrist ? 0.075f : 0.065f);
		}
	}
	if (!bFocusSet)
	{
		FocusNow = Focus;
		RadiusNow = Radius;
		bFocusSet = true;
	}
	const float Blend = 1.0f - FMath::Exp(-8.0f * DeltaSeconds);
	FocusNow = FMath::Lerp(FocusNow, Focus, Blend);
	RadiusNow = FMath::Lerp(RadiusNow, Radius, Blend);
	Preview->SetPaintFocus(FocusNow, RadiusNow);
	Preview->SetPaintView(ViewYaw, 6.0f, ViewZoom, FVector2D::ZeroVector);
}

void UChaosImpactMyCharaMaker::Tick(const float DeltaSeconds)
{
	if (!bOpen)
	{
		return;
	}
	const float Step = FMath::Min(DeltaSeconds, 0.1f);
	++Frame;
	if (Studio)
	{
		if (Studio->IsOpen())
		{
			Studio->Tick(Step);
			return;
		}
		const UChaosImpactPaintStudio::EResult Painted = Studio->ConsumeResult();
		if (Painted == UChaosImpactPaintStudio::EResult::Done && Studio->HasChanges())
		{
			bDirty = true;
			Notify(TEXT("ペイントしました。保存で残せます"));
		}
		if (Painted != UChaosImpactPaintStudio::EResult::None)
		{
			ShowOnModel(true);
			bFocusSet = false;
		}
	}
	if (!IsValid(Preview))
	{
		return;
	}
	if (StickTurn != 0.0f)
	{
		ViewYaw -= StickTurn * 160.0f * Step;
	}
	if (StickZoom != 0.0f)
	{
		ViewZoom = FMath::Clamp(ViewZoom * FMath::Exp(StickZoom * 1.2f * Step), 1.0f, 3.0f);
	}
	Preview->Animate(Step);
	// Held still for the maker (as ペイント holds it): once its parts are on, the camera goes round it.
	const UChaosImpactPuppetComponent* Model = Preview->GetModel();
	if (!Preview->IsPaintView() && Model && Model->GetMyCharaParts())
	{
		Preview->BeginPaintView(AChaosImpactCharacterPreview::PictureWidth, AChaosImpactCharacterPreview::PictureHeight);
		// The body from its feet to the top of its head (its mesh's bounds are far larger than it is).
		const UChaosImpactMyCharaParts* Parts = Model->GetMyCharaParts();
		const USkinnedMeshComponent* Body = Parts ? Parts->GetBody() : nullptr;
		FVector HeadTop;
		if (Body && Parts->GetSlotWorld(EChaosImpactMyCharaSlot::Hair, HeadTop))
		{
			const FVector Feet = Body->GetComponentLocation();
			BodyHeight = FMath::Max(static_cast<float>(HeadTop.Z - Feet.Z), 20.0f);
			BodyFocus = FVector(HeadTop.X, HeadTop.Y, Feet.Z + BodyHeight * 0.5f);
			BodyRadius = BodyHeight * 0.56f;
		}
		else
		{
			FBox Box;
			if (McModelBounds(Preview, Box))
			{
				BodyFocus = Box.GetCenter();
				BodyRadius = static_cast<float>(Box.GetExtent().Size()) * 0.82f;
				BodyHeight = BodyRadius * 1.8f;
			}
		}
		bFocusSet = false;
	}
	UpdateCamera(Step);
	UpdateThumbs();
	Preview->FilmNow();
	PreviewBrush = McPictureBrush(Preview);
}

// ---------------------------------------------------------------------------------------------------- Drawing

int32 UChaosImpactMyCharaMaker::Paint(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	if (!bOpen)
	{
		return Layer;
	}
	if (IsPainting())
	{
		return Studio->Paint(Design, Elements, Layer);
	}
	const double Now = FPlatformTime::Seconds();
	const FPainter Back{Design, Elements, Layer};
	const FLayout L = GetLayout();
	const float CanvasW = L.bUpright ? 900.0f : 1600.0f;
	const float CanvasH = L.bUpright ? 1600.0f : 900.0f;
	Back.Box(-1400.0f, -1400.0f, CanvasW + 2800.0f, CanvasH + 2800.0f, FLinearColor(0.008f, 0.012f, 0.03f, 1.0f));
	if (Page == EPage::Slots)
	{
		PaintSlotsPage(Design, Elements, Layer, Now);
	}
	else
	{
		PaintEditPage(Design, Elements, Layer, Now);
	}
	// The notice (saved, copied...): low in the middle, a few seconds.
	const float NoticeAge = static_cast<float>(Now - NoticeAt);
	if (NoticeAge < 2.6f && !NoticeText.IsEmpty())
	{
		const FPainter Note{Design, Elements, Layer + 6, FMath::Clamp((2.6f - NoticeAge) / 0.4f, 0.0f, 1.0f)};
		const float W = FMath::Min(HudMeasure(NoticeText, 22.0f, TEXT("Bold")) + 60.0f, CanvasW - 60.0f);
		const FBox2D R = McBox((CanvasW - W) * 0.5f, L.bUpright ? 1370.0f : 700.0f, W, 56.0f);
		McRound(Note, R, 14.0f, FLinearColor(0.02f, 0.05f, 0.12f, 0.95f));
		McFrame(HudAbove(Note, 1), R, WithAlpha(Gold, 0.8f), 2.0f);
		McLabel(HudAbove(Note, 1), R, NoticeText, 22.0f, Paper, TEXT("Bold"));
	}
	if (Dialog != EDialog::None)
	{
		PaintDialog(Design, Elements, Layer + 8);
	}
	if (Naming.IsOpen())
	{
		return Naming.Paint(Design, Elements, Layer + 12);
	}
	return Layer + 12;
}

void UChaosImpactMyCharaMaker::PaintSlotsPage(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const double Now) const
{
	const FPainter Back{Design, Elements, Layer + 1};
	const FPainter P{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	const FLayout L = GetLayout();
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(Now - OpenedAt) * 6.0f);
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	P.Text(TEXT("キャラクリエイト"), L.bUpright ? 40.0f : 70.0f, 22.0f, L.bUpright ? 46.0f : 42.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
	if (!L.bUpright)
	{
		P.Text(TEXT("顔や髪のパーツ、色、ペイントで自分だけのキャラをつくろう（10体まで）"), 74.0f, 86.0f, 18.0f, Muted, ETextAlign::Left, TEXT("Bold"));
	}
	const UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	TArray<FControl> Controls;
	GetControls(Controls, true);
	for (const FControl& Control : Controls)
	{
		const FBox2D& R = Control.Rect;
		const bool bCursor = Control.Id == Cursor && bKeyNav;
		const bool bHover = Control.Id == Hover && !bKeyNav;
		if (Control.Id >= IdCard && Control.Id < IdCard + UChaosImpactMyCharaSave::SlotCount)
		{
			const int32 Slot = Control.Id - IdCard;
			const FChaosImpactMyCharaLook& Look = Save->Slots[Slot];
			const bool bChosen = Slot == SlotCursor;
			McRound(Back, R, 14.0f, bChosen ? McCardOn : McCard);
			const float W = static_cast<float>(R.GetSize().X);
			const float H = static_cast<float>(R.GetSize().Y);
			P.Text(FString::FromInt(Slot + 1), static_cast<float>(R.Min.X) + 12.0f, static_cast<float>(R.Min.Y) + 6.0f, 22.0f,
				bChosen ? Gold : Muted, ETextAlign::Left, TEXT("BlackItalic"));
			if (Look.bMade)
			{
				// Its colours as four stripes, its name under them.
				const float StripeX = static_cast<float>(R.Min.X) + (L.bUpright ? 60.0f : 14.0f);
				const float StripeY = static_cast<float>(R.Min.Y) + (L.bUpright ? 16.0f : 40.0f);
				const float StripeW = L.bUpright ? 90.0f : W - 28.0f;
				const float StripeH = L.bUpright ? 30.0f : 46.0f;
				for (int32 Part = 0; Part < 4; ++Part)
				{
					P.Box(StripeX + Part * StripeW / 4.0f, StripeY, StripeW / 4.0f - 2.0f, StripeH, McBodyColour(Look, Part));
				}
				const float NameX = L.bUpright ? StripeX + StripeW + 16.0f : static_cast<float>(R.GetCenter().X);
				const float NameY = L.bUpright ? static_cast<float>(R.Min.Y) + 26.0f : static_cast<float>(R.Max.Y) - 50.0f;
				const float NameRoom = L.bUpright ? static_cast<float>(R.Max.X) - NameX - 12.0f : W - 16.0f;
				P.Text(Look.Name, NameX, NameY, HudFit(Look.Name, 22.0f, NameRoom), Paper, L.bUpright ? ETextAlign::Left : ETextAlign::Center, TEXT("Black"));
			}
			else
			{
				P.Text(TEXT("＋"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.GetCenter().Y) - (H > 120.0f ? 34.0f : 28.0f), 34.0f,
					WithAlpha(Paper, 0.5f), ETextAlign::Center, TEXT("Black"));
				P.Text(TEXT("あき"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.GetCenter().Y) + (H > 120.0f ? 18.0f : 10.0f), 16.0f,
					Muted, ETextAlign::Center, TEXT("Bold"));
			}
			if (bChosen)
			{
				McFrame(Top, McGrow(R, 3.0f), WithAlpha(Gold, bCursor ? Pulse : 0.9f), 4.0f);
			}
			else if (bHover)
			{
				McFrame(Top, McGrow(R, 2.0f), WithAlpha(Paper, 0.6f), 2.0f);
			}
			continue;
		}
		if (Control.Id >= IdSlotButton && Control.Id < IdSlotButton + 4)
		{
			const int32 Button = Control.Id - IdSlotButton;
			const bool bMade = Save->Slots[SlotCursor].bMade;
			const bool bOff = (Button == 1 || Button == 2) && !bMade;
			const FLinearColor Accent = Button == 0 ? Gold : Button == 1 ? Ice : Button == 2 ? Fire : Muted;
			const bool bLit = (bCursor || bHover) && !bOff;
			McRound(Back, R, 12.0f, bLit ? Accent : McCard);
			P.Box(static_cast<float>(R.Min.X) + 12.0f, static_cast<float>(R.Max.Y) - 8.0f, static_cast<float>(R.GetSize().X) - 24.0f, 3.0f, Accent);
			const FString Label = Button == 0 ? (bMade ? TEXT("へんしゅうする") : TEXT("あたらしくつくる")) : McSlotButtons[Button];
			McLabel(P, R, Label, 26.0f, bLit ? Ink : bOff ? WithAlpha(Paper, 0.35f) : Paper);
			if (bCursor)
			{
				McFrame(Top, McGrow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
			}
			continue;
		}
	}
	// The chosen one's model.
	McRound(Back, McGrow(L.Model, 8.0f), 18.0f, FLinearColor(0.02f, 0.035f, 0.09f, 1.0f));
	McPicture(P, PreviewBrush, L.Model);
	const FChaosImpactMyCharaLook& Shown = Save->Slots[SlotCursor];
	const FString Caption = Shown.bMade ? Shown.Name : FString::Printf(TEXT("%d番　あき"), SlotCursor + 1);
	P.Text(Caption, static_cast<float>(L.Model.GetCenter().X), static_cast<float>(L.Model.Max.Y) - 46.0f,
		HudFit(Caption, 28.0f, static_cast<float>(L.Model.GetSize().X) - 20.0f), Paper, ETextAlign::Center, TEXT("Black"), 2.0f, Ink);
	{
		// What to do here, in a word.
		const FString Steps = TEXT("① 枠をえらぶ　→　② 「つくる」でキャラクリエイト　→　③ 保存したキャラはキャラ選択の「マイキャラ」で使える");
		const FBox2D Strip = L.bUpright ? McBox(40.0f, 1340.0f, 820.0f, 100.0f) : McBox(70.0f, 610.0f, 900.0f, 60.0f);
		McRound(Back, Strip, 12.0f, FLinearColor(0.03f, 0.05f, 0.12f, 1.0f));
		if (L.bUpright)
		{
			P.Text(TEXT("① 枠をえらぶ → ② 「つくる」"), static_cast<float>(Strip.Min.X) + 20.0f, static_cast<float>(Strip.Min.Y) + 12.0f, 24.0f, Paper, ETextAlign::Left, TEXT("Bold"));
			P.Text(TEXT("保存したキャラはキャラ選択の「マイキャラ」で使えます"), static_cast<float>(Strip.Min.X) + 20.0f, static_cast<float>(Strip.Min.Y) + 54.0f,
				HudFit(TEXT("保存したキャラはキャラ選択の「マイキャラ」で使えます"), 22.0f, 780.0f, TEXT("Bold")), Muted, ETextAlign::Left, TEXT("Bold"));
		}
		else
		{
			P.Text(Steps, static_cast<float>(Strip.Min.X) + 18.0f, static_cast<float>(Strip.Min.Y) + 17.0f, HudFit(Steps, 18.0f, 864.0f, TEXT("Bold")), Paper,
				ETextAlign::Left, TEXT("Bold"));
			if (!UChaosImpactMenuWidget::IsPhoneBuild())
			{
				const FString Guide = ChaosImpactHints::Text(Device, TEXT("{Confirm}：決定　{Back}：もどる"));
				P.Text(Guide, 1560.0f, 862.0f, HudFit(Guide, 16.0f, 1150.0f, TEXT("Bold")), Muted, ETextAlign::Right, TEXT("Bold"));
			}
		}
	}
}

void UChaosImpactMyCharaMaker::PaintEditPage(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const double Now) const
{
	const FPainter Back{Design, Elements, Layer + 1};
	const FPainter P{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	const FLayout L = GetLayout();
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(Now - OpenedAt) * 6.0f);
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	const FString Title = Working.Name + (bDirty ? TEXT("（未保存）") : TEXT(""));
	if (L.bUpright)
	{
		P.Text(TEXT("キャラクリエイト"), 40.0f, 22.0f, 40.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
		P.Text(Title, 420.0f, 120.0f, HudFit(Title, 30.0f, 440.0f), bDirty ? Gold : Paper, ETextAlign::Left, TEXT("Black"));
		const FString Part = McTabNames[Tab];
		P.Text(Part, 420.0f, 168.0f, 26.0f, Muted, ETextAlign::Left, TEXT("Bold"));
		const TCHAR* Help = IsPartTab() ? TEXT("下でパーツと色をえらんで、\n顔の上で指で動かそう") : TEXT("そでと色をえらぼう。\nペイントで絵も描ける");
		TArray<FString> Lines;
		FString(Help).ParseIntoArray(Lines, TEXT("\n"));
		for (int32 Line = 0; Line < Lines.Num(); ++Line)
		{
			P.Text(Lines[Line], 420.0f, 230.0f + Line * 36.0f, HudFit(Lines[Line], 24.0f, 440.0f, TEXT("Bold")), Paper, ETextAlign::Left, TEXT("Bold"));
		}
	}
	else
	{
		P.Text(TEXT("キャラクリエイト"), 40.0f, 22.0f, 40.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
		P.Text(Title, 770.0f, 34.0f, HudFit(Title, 28.0f, 640.0f), bDirty ? Gold : Paper, ETextAlign::Left, TEXT("Black"));
		if (!UChaosImpactMenuWidget::IsPhoneBuild())
		{
			const FString Hint = ChaosImpactHints::Text(Device, TEXT("{LB|Q} / {RB|E}：項目"));
			P.Text(Hint, 1560.0f, 44.0f, 15.0f, Muted, ETextAlign::Right, TEXT("Bold"));
		}
	}
	// The model.
	McRound(Back, McGrow(L.Model, 6.0f), 18.0f, FLinearColor(0.02f, 0.035f, 0.09f, 1.0f));
	McPicture(P, PreviewBrush, L.Model);
	const bool bPhone = UChaosImpactMenuWidget::IsPhoneBuild();
	const bool bMoving = IsPartTab() && bMovePart;
	const FString TurnHint = bPhone
		? FString(bMoving ? TEXT("1本指でパーツを動かす・2本指で大きさと回転") : TEXT("1本指で回転・2本指で拡大"))
		: ChaosImpactHints::Text(Device, bMoving ? TEXT("{kb:ドラッグでパーツを動かす・右ドラッグで回転・ホイールで拡大}{pad:{RStick}：回転・拡大}")
			: TEXT("{kb:ドラッグで回転・ホイールで拡大}{pad:{RStick}：回転・拡大}"));
	P.Text(TurnHint, static_cast<float>(L.Model.GetCenter().X), static_cast<float>(L.Model.Max.Y) - 30.0f,
		HudFit(TurnHint, 14.0f, static_cast<float>(L.Model.GetSize().X) - 20.0f, TEXT("Bold")), WithAlpha(Paper, 0.6f), ETextAlign::Center, TEXT("Bold"));
	// The panel.
	McRound(Back, L.Panel, 18.0f, FLinearColor(0.015f, 0.03f, 0.075f, 1.0f));
	TArray<FControl> Controls;
	GetControls(Controls, true);
	const bool bOptional = IsPartTab() && ChaosImpactMyChara::GetSlot(TabSlot()).bOptional;
	const TArray<FLinearColor>& Palette = ChaosImpactMyChara::GetPalette();
	bool bHeadedChoices = false, bHeadedColour = false;
	for (const FControl& Control : Controls)
	{
		const FBox2D& R = Control.Rect;
		const int32 Id = Control.Id;
		const bool bCursor = Id == Cursor && bKeyNav;
		const bool bHover = Id == Hover && !bKeyNav;
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
		const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
		if (Id >= IdTab && Id < IdTab + TabCount)
		{
			const bool bOn = Id - IdTab == Tab;
			McRound(Back, R, 12.0f, bOn ? McCardOn : McCard);
			if (bOn)
			{
				P.Box(X + 6.0f, Y + 10.0f, 5.0f, H - 20.0f, Gold);
			}
			McLabel(P, R, McTabNames[Id - IdTab], 24.0f, bOn ? Paper : WithAlpha(Paper, 0.75f));
		}
		else if (Id == IdPaint || Id == IdSave || Id == IdBack || Id == IdUndo)
		{
			const bool bOff = Id == IdUndo && !CanUndo();
			const FLinearColor Accent = Id == IdPaint ? McPink : Id == IdSave ? Gold : Id == IdUndo ? Ice : Muted;
			const bool bLit = (bCursor || bHover) && !bOff;
			// (保存 glows while there is something unsaved.)
			const bool bCall = Id == IdSave && bDirty && !bLit;
			McRound(Back, R, 12.0f, bLit ? Accent : bCall ? FMath::Lerp(McCard, Gold, 0.35f * Pulse) : McCard);
			P.Box(X + 12.0f, Y + H - 8.0f, W - 24.0f, 3.0f, Accent);
			const FString Label = Id == IdPaint ? FString(TEXT("ペイント（からだに描く）")) : Id == IdSave ? FString(TEXT("保存"))
				: Id == IdUndo ? FString(TEXT("ひとつもどす")) : FString(TEXT("もどる"));
			McLabel(P, R, Label, 26.0f, bLit ? Ink : bOff ? WithAlpha(Paper, 0.35f) : Paper);
		}
		else if (Id == IdMoveMode || Id == IdTurnMode)
		{
			const bool bOn = (Id == IdMoveMode) == bMovePart;
			McRound(HudAbove(Back, 2), R, 25.0f, bOn ? Gold : FLinearColor(0.02f, 0.04f, 0.1f, 0.85f));
			McLabel(HudAbove(P, 2), R, Id == IdMoveMode ? TEXT("ドラッグでパーツを動かす") : TEXT("ドラッグでカメラを回す"), 17.0f,
				bOn ? Ink : Paper, TEXT("Bold"));
		}
		else if (Id >= IdSleeves && Id < IdSleeves + 2)
		{
			if (Id == IdSleeves)
			{
				P.Text(TEXT("そで"), static_cast<float>(L.Panel.Min.X) + 20.0f, Y + 12.0f, 22.0f, Paper, ETextAlign::Left, TEXT("Black"));
			}
			const bool bOn = Working.Sleeves == Id - IdSleeves;
			McRound(Back, R, 10.0f, bOn ? McCardOn : McCard);
			McLabel(P, R, Id == IdSleeves ? TEXT("半袖") : TEXT("長袖"), 22.0f, bOn ? Gold : Paper);
		}
		else if (Id >= IdBodyPart && Id < IdBodyPart + ChaosImpactMyChara::BodyColourCount)
		{
			const int32 Part = Id - IdBodyPart;
			const bool bOn = Part == BodyPart;
			McRound(Back, R, 10.0f, bOn ? McCardOn : McCard);
			P.Text(McBodyNames[Part], X + 18.0f, Y + 12.0f, 22.0f, Paper, ETextAlign::Left, TEXT("Bold"));
			const FBox2D Swatch = McBox(X + W - 170.0f, Y + 8.0f, 150.0f, H - 16.0f);
			McRound(P, Swatch, 8.0f, McBodyColour(Working, Part));
			if (!(Working.BodyColors.IsValidIndex(Part) && Working.BodyColors[Part].A > 0.0f))
			{
				McLabel(HudAbove(P, 1), Swatch, TEXT("元の色"), 16.0f, McBodyColour(Working, Part).GetLuminance() < 0.25f ? Paper : Ink, TEXT("Bold"));
			}
			if (bOn)
			{
				P.Box(X + 4.0f, Y + 8.0f, 5.0f, H - 16.0f, Gold);
				P.Text(TEXT("下の色からえらぶ ▼"), X + W - 186.0f, Y + 14.0f, 16.0f, Gold, ETextAlign::Right, TEXT("Bold"));
			}
		}
		else if (Id >= IdSwatch && Id < IdSwatch + 64)
		{
			const int32 Swatch = Id - IdSwatch;
			if (!bHeadedColour)
			{
				bHeadedColour = true;
				P.Text(IsPartTab() ? TEXT("② 色（「元」は元の色）") : FString::Printf(TEXT("%sの色（「元」は元の色）"), McBodyNames[BodyPart]), X, Y - 30.0f, 20.0f, Paper,
					ETextAlign::Left, TEXT("Black"));
			}
			bool bChosen = false;
			if (IsPartTab())
			{
				const FChaosImpactMyCharaPiece& Piece = EditedPiece();
				bChosen = Swatch == 0 ? !Piece.bColored : Piece.bColored && Palette.IsValidIndex(Swatch - 1) && Palette[Swatch - 1].Equals(Piece.Color, 0.01f);
			}
			else
			{
				const FLinearColor Now2 = Working.BodyColors.IsValidIndex(BodyPart) ? Working.BodyColors[BodyPart] : FLinearColor::Transparent;
				bChosen = Swatch == 0 ? Now2.A <= 0.0f : Now2.A > 0.0f && Palette.IsValidIndex(Swatch - 1) && Palette[Swatch - 1].Equals(FLinearColor(Now2.R, Now2.G, Now2.B, 1.0f), 0.01f);
			}
			if (Swatch == 0)
			{
				McRound(P, R, 8.0f, FLinearColor(0.08f, 0.1f, 0.16f, 1.0f));
				McLabel(HudAbove(P, 1), R, TEXT("元"), 18.0f, Paper);
			}
			else
			{
				McRound(P, R, 8.0f, Palette[Swatch - 1]);
			}
			if (bChosen)
			{
				McFrame(Top, McGrow(R, 2.0f), Paper, 3.0f);
			}
		}
		else if (Id == IdName)
		{
			McRound(Back, R, 10.0f, McCard);
			const FString Label = FString::Printf(TEXT("名前：%s　（かえる）"), *Working.Name);
			P.Text(Label, X + 18.0f, Y + 14.0f, HudFit(Label, 24.0f, W - 36.0f), Paper, ETextAlign::Left, TEXT("Black"));
		}
		else if (Id >= IdChoice && Id < IdChoice + 64)
		{
			if (!bHeadedChoices)
			{
				bHeadedChoices = true;
				P.Text(FString::Printf(TEXT("① %sをえらぶ"), McTabNames[Tab]), X, Y - 32.0f, 20.0f, Paper, ETextAlign::Left, TEXT("Black"));
			}
			const int32 Choice = Id - IdChoice - (bOptional ? 1 : 0);
			const bool bOn = EditedPiece().Choice == Choice;
			McRound(Back, R, 10.0f, bOn ? McCardOn : McCard);
			const TArray<FChaosImpactMyCharaPartInfo>& Parts = ChaosImpactMyChara::GetParts(TabSlot());
			const FString Name = Parts.IsValidIndex(Choice) ? FString(Parts[Choice].Name) : FString(TEXT("なし"));
			// Its picture, as large as the chip takes it (4 : 3); なし, a crossed circle.
			const float PicH = H - 12.0f;
			const float PicW = FMath::Min(W - 12.0f, PicH * 4.0f / 3.0f);
			const FBox2D Picture = McBox(static_cast<float>(R.GetCenter().X) - PicW * 0.5f, Y + 6.0f, PicW, PicH);
			if (const FSlateBrush* Thumb = Parts.IsValidIndex(Choice) ? ThumbBrushes.Find(ThumbKey(TabSlot(), Choice)) : nullptr)
			{
				McPicture(P, *Thumb, Picture);
			}
			else if (!Parts.IsValidIndex(Choice))
			{
				P.Ring(Picture.GetCenter(), 26.0f, WithAlpha(Paper, 0.7f), 4.0f);
				P.Line(Picture.GetCenter() + FVector2D(-18.0, 18.0), Picture.GetCenter() + FVector2D(18.0, -18.0), WithAlpha(Paper, 0.7f), 4.0f);
			}
			else
			{
				HudWaitBalls(P, Picture.GetCenter(), static_cast<float>(Now - OpenedAt), 12.0f);
			}
			if (bOn)
			{
				McFrame(Top, McGrow(R, 1.0f), WithAlpha(Gold, 0.9f), 3.0f);
			}
		}
		else if (Id >= IdSlider && Id < IdSlider + SliderCount)
		{
			const int32 Slider = Id - IdSlider;
			if (Slider == 0 || Slider == 5)
			{
				P.Text(Slider == 0 ? TEXT("③ 位置・大きさ") : TEXT("　 たてはば・向き"), X, Y - 30.0f, 20.0f, Paper, ETextAlign::Left, TEXT("Black"));
			}
			McRound(Back, R, 10.0f, bCursor ? McCardOn : McCard);
			P.Text(McSliderNames[Slider], X + 10.0f, Y + 13.0f, HudFit(McSliderNames[Slider], 18.0f, 66.0f, TEXT("Bold")), Paper, ETextAlign::Left, TEXT("Bold"));
			const FBox2D Track = SliderTrack(Slider);
			float Min = 0.0f, Max = 1.0f, Step = 0.1f;
			GetSliderRange(Slider, Min, Max, Step);
			const float Value = GetSliderValue(Slider);
			const float T = FMath::Clamp((Value - Min) / FMath::Max(Max - Min, 0.001f), 0.0f, 1.0f);
			const float TrackX = static_cast<float>(Track.Min.X) + 10.0f;
			const float TrackW = static_cast<float>(Track.GetSize().X) - 20.0f;
			const float MidY = static_cast<float>(Track.GetCenter().Y) + 6.0f;
			RoundedBox(P, TrackX, MidY - 3.0f, TrackW, 6.0f, 3.0f, WithAlpha(Paper, 0.25f));
			// (The "as made" mark: 0 for places and turns, 100% for sizes.)
			const float Made = Slider >= 3 && Slider <= 5 ? 1.0f : 0.0f;
			const float MadeT = FMath::Clamp((Made - Min) / FMath::Max(Max - Min, 0.001f), 0.0f, 1.0f);
			P.Box(TrackX + TrackW * MadeT - 1.0f, MidY - 9.0f, 2.0f, 18.0f, WithAlpha(Paper, 0.5f));
			HudAbove(P, 1).Disc(FVector2D(TrackX + TrackW * T, MidY), 12.0f, bCursor || Dragging == Id ? Gold : Paper);
			const FString ValueText = SliderText(Slider);
			P.Text(ValueText, static_cast<float>(Track.GetCenter().X), Y + 1.0f, 13.0f, WithAlpha(Paper, 0.75f), ETextAlign::Center, TEXT("Bold"));
		}
		else if ((Id >= IdMinus && Id < IdMinus + SliderCount) || (Id >= IdPlus && Id < IdPlus + SliderCount))
		{
			const bool bMinus = Id < IdPlus;
			McRound(HudAbove(Back, 1), McGrow(R, -5.0f), 8.0f, FLinearColor(0.1f, 0.16f, 0.32f, 1.0f));
			McLabel(Top, R, bMinus ? TEXT("－") : TEXT("＋"), 22.0f, Paper);
		}
		else if (Id == IdResetPart)
		{
			McRound(Back, R, 10.0f, bCursor ? Paper : McCard);
			McLabel(P, R, TEXT("位置・大きさ・向きをもどす"), 18.0f, bCursor ? Ink : Paper, TEXT("Bold"));
		}
		if (bCursor && Id != IdModel)
		{
			McFrame(Top, McGrow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
		else if (bHover && Id != IdModel && !(Id >= IdChoice && Id < IdChoice + 64 && Id - IdChoice - (bOptional ? 1 : 0) == (IsPartTab() ? EditedPiece().Choice : -99)))
		{
			McFrame(Top, McGrow(R, 2.0f), WithAlpha(Paper, 0.55f), 2.0f);
		}
	}
	if (!L.bUpright && !UChaosImpactMenuWidget::IsPhoneBuild())
	{
		const FString Guide = ChaosImpactHints::Text(Device,
			TEXT("{Confirm}：決定　{Back}：もどる　{pad:{X}：保存　{Y}：ペイント}{kb:F：保存　P：ペイント　N：名前　R：位置をもどす}"));
		P.Text(Guide, 1560.0f, 862.0f, HudFit(Guide, 15.0f, 1500.0f, TEXT("Bold")), Muted, ETextAlign::Right, TEXT("Bold"));
	}
}

void UChaosImpactMyCharaMaker::PaintDialog(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	const bool bUpright = McUpright();
	const FPainter Shade{Design, Elements, Layer};
	const FPainter P{Design, Elements, Layer + 1};
	const FPainter Top{Design, Elements, Layer + 2};
	Shade.Box(-1400.0f, -1400.0f, 4400.0f, 4400.0f, FLinearColor(0.0f, 0.0f, 0.02f, 0.7f));
	const FBox2D Card = bUpright ? McBox(70.0f, 640.0f, 760.0f, 330.0f) : McBox(420.0f, 300.0f, 760.0f, 330.0f);
	McRound(P, Card, 20.0f, FLinearColor(0.03f, 0.06f, 0.16f, 1.0f));
	McFrame(HudAbove(P, 1), Card, WithAlpha(Gold, 0.7f), 2.0f);
	const UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	const FString Head = Dialog == EDialog::Delete
		? FString::Printf(TEXT("「%s」をけしますか？"), *Save->Slots[SlotCursor].Name)
		: FString(TEXT("保存していない変更があります"));
	const FString Sub = Dialog == EDialog::Delete ? FString(TEXT("けしたキャラはもどせません")) : FString(TEXT("保存してからもどりますか？"));
	Top.Text(Head, static_cast<float>(Card.GetCenter().X), static_cast<float>(Card.Min.Y) + 36.0f, HudFit(Head, 30.0f, 700.0f), Paper, ETextAlign::Center, TEXT("Black"));
	Top.Text(Sub, static_cast<float>(Card.GetCenter().X), static_cast<float>(Card.Min.Y) + 96.0f, HudFit(Sub, 20.0f, 700.0f, TEXT("Bold")), Muted, ETextAlign::Center, TEXT("Bold"));
	const TCHAR* const DeleteNames[] = {TEXT("けす"), TEXT("けさない")};
	const TCHAR* const LeaveNames[] = {TEXT("保存してもどる"), TEXT("保存しないでもどる"), TEXT("つづける")};
	for (int32 Choice = 0; Choice < DialogChoices(); ++Choice)
	{
		const FBox2D R = DialogRect(Choice);
		const bool bOn = Cursor == IdDialog + Choice;
		const FLinearColor Accent = Dialog == EDialog::Delete ? (Choice == 0 ? Fire : Muted) : (Choice == 0 ? Gold : Choice == 1 ? Fire : Muted);
		McRound(Top, R, 12.0f, bOn ? Accent : McCard);
		McLabel(HudAbove(Top, 1), R, Dialog == EDialog::Delete ? DeleteNames[Choice] : LeaveNames[Choice], 22.0f, bOn ? Ink : Paper);
	}
}
