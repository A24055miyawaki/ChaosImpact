#include "ChaosImpactMyChara.h"

#include "ChaosImpact.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	const TCHAR* const SaveSlotName = TEXT("ChaosImpactMyChara");

	/**
	 * Where each kind goes, in the base body's file's space (its face is toward +Y; its head bone at Z 173.6; 192 cm tall; in the
	 * game it is imported at ImportScale).
	 * The parts' files have them spread out as on a sheet (at the face's depth): each is centred, then put here.
	 */
	const FChaosImpactMyCharaSlotInfo Slots[] = {
		{TEXT("髪"), TEXT("Hair"), FVector(0.0f, -1.0f, 194.0f), TEXT("Character1_Head"), true},
		{TEXT("まゆ"), TEXT("Eyebrows"), FVector(0.0f, 11.8f, 186.6f), TEXT("Character1_Head"), false},
		{TEXT("目"), TEXT("Eye"), FVector(0.0f, 11.6f, 184.5f), TEXT("Character1_Head"), false},
		{TEXT("鼻"), TEXT("Nose"), FVector(0.0f, 12.8f, 181.0f), TEXT("Character1_Head"), true},
		{TEXT("口"), TEXT("Mouth"), FVector(0.0f, 12.2f, 177.0f), TEXT("Character1_Head"), false},
		{TEXT("ひげ"), TEXT("Beard"), FVector(0.0f, 12.6f, 178.8f), TEXT("Character1_Head"), true},
		{TEXT("ほくろ"), TEXT("Mole"), FVector(3.5f, 11.8f, 179.5f), TEXT("Character1_Head"), true},
		{TEXT("手首"), TEXT("Wrist"), FVector(66.0f, -6.4f, 156.4f), TEXT("Character1_LeftHand"), true},
	};
	static_assert(UE_ARRAY_COUNT(Slots) == static_cast<int32>(EChaosImpactMyCharaSlot::Count), "a place for every kind");

	/** The asset folder names (the import keeps the source folders: the wrist's is Hand). */
	const TCHAR* AssetFolder(const EChaosImpactMyCharaSlot Slot)
	{
		return Slot == EChaosImpactMyCharaSlot::Wrist ? TEXT("Hand") : Slots[static_cast<int32>(Slot)].Folder;
	}
}

// ---------------------------------------------------------------------------------------------------- The catalogue

const FChaosImpactMyCharaSlotInfo& ChaosImpactMyChara::GetSlot(const EChaosImpactMyCharaSlot Slot)
{
	return Slots[FMath::Clamp(static_cast<int32>(Slot), 0, static_cast<int32>(EChaosImpactMyCharaSlot::Count) - 1)];
}

const TArray<FChaosImpactMyCharaPartInfo>& ChaosImpactMyChara::GetParts(const EChaosImpactMyCharaSlot Slot)
{
	static const TArray<FChaosImpactMyCharaPartInfo> Parts[] = {
		{{TEXT("Bo_bobo"), TEXT("アフロ")}, {TEXT("SuperSaiyan"), TEXT("ツンツン")}, {TEXT("Gnome"), TEXT("とんがり帽子")},
			{TEXT("Halo"), TEXT("天使の輪")}, {TEXT("Book"), TEXT("本")}},
		{{TEXT("Marumayu"), TEXT("まるまゆ")}, {TEXT("Nagamayu"), TEXT("ながまゆ")}, {TEXT("Huromayu"), TEXT("ふとまゆ")}},
		{{TEXT("ShapeEyes"), TEXT("まる目")}, {TEXT("BoxEyes"), TEXT("しかく目")}, {TEXT("TriangleEyes"), TEXT("さんかく目")},
			{TEXT("TriangleEyes_Long"), TEXT("ながさんかく目")}, {TEXT("Hosonagai_TateEyes"), TEXT("たて長目")},
			{TEXT("Hosonagai_YokoEyes"), TEXT("よこ長目")}, {TEXT("Mabuta"), TEXT("まぶた目")}, {TEXT("MatugeEyes"), TEXT("まつげ目")}},
		{{TEXT("NoseTriangle"), TEXT("さんかく鼻")}, {TEXT("LongLongNoseTriangle"), TEXT("ながーい鼻")}, {TEXT("Pierrot"), TEXT("ピエロ鼻")}},
		{{TEXT("Mouth"), TEXT("ふつうの口")}, {TEXT("ShapeMouth_Close"), TEXT("とじ口")}, {TEXT("ShapeMouth_Open"), TEXT("あけ口")},
			{TEXT("BoxMouth"), TEXT("しかく口")}, {TEXT("Gizaba"), TEXT("ギザ歯")}, {TEXT("Beak_Long"), TEXT("くちばし")}},
		{{TEXT("Hige_Standard"), TEXT("ちょびひげ")}, {TEXT("Tyobihige"), TEXT("ちょこんひげ")}, {TEXT("HariHige"), TEXT("はりひげ")},
			{TEXT("CrownHige"), TEXT("カイゼルひげ")}, {TEXT("WhiteHige"), TEXT("白ひげ")}, {TEXT("Higearu"), TEXT("あごひげ")}},
		{{TEXT("Nakihokuro"), TEXT("なきぼくろ")}, {TEXT("Ago"), TEXT("あごぼくろ")}},
		{{TEXT("Listband"), TEXT("リストバンド")}, {TEXT("SmartWatch"), TEXT("スマートウォッチ")}},
	};
	static_assert(UE_ARRAY_COUNT(Parts) == static_cast<int32>(EChaosImpactMyCharaSlot::Count), "a list for every kind");
	return Parts[FMath::Clamp(static_cast<int32>(Slot), 0, static_cast<int32>(EChaosImpactMyCharaSlot::Count) - 1)];
}

UStaticMesh* ChaosImpactMyChara::LoadPart(const EChaosImpactMyCharaSlot Slot, const int32 Choice)
{
	const TArray<FChaosImpactMyCharaPartInfo>& Parts = GetParts(Slot);
	if (!Parts.IsValidIndex(Choice))
	{
		return nullptr;
	}
	const FString Name = FString::Printf(TEXT("SM_MyChara_%s_%s"), AssetFolder(Slot), Parts[Choice].Asset);
	return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s/Parts/%s.%s"), *Folder, *Name, *Name));
}

FLinearColor ChaosImpactMyChara::GetSlotColor(const FName MaterialSlot)
{
	const FString Name = MaterialSlot.ToString().ToLower();
	if (Name.StartsWith(TEXT("siro"))) { return FLinearColor(0.92f, 0.92f, 0.9f); }
	if (Name.StartsWith(TEXT("aka"))) { return FLinearColor(0.85f, 0.06f, 0.05f); }
	if (Name.StartsWith(TEXT("kiiro"))) { return FLinearColor(1.0f, 0.78f, 0.08f); }
	if (Name.StartsWith(TEXT("tya"))) { return FLinearColor(0.35f, 0.18f, 0.07f); }
	if (Name.StartsWith(TEXT("mido"))) { return FLinearColor(0.1f, 0.6f, 0.18f); }
	if (Name.StartsWith(TEXT("hada"))) { return FLinearColor(1.0f, 0.74f, 0.58f); }
	if (Name.StartsWith(TEXT("openpbr"))) { return FLinearColor(0.6f, 0.6f, 0.62f); }
	return FLinearColor(0.03f, 0.03f, 0.03f);
}

const TArray<FLinearColor>& ChaosImpactMyChara::GetPalette()
{
	static const TArray<FLinearColor> Palette = {
		FLinearColor(0.02f, 0.02f, 0.02f), FLinearColor(0.35f, 0.35f, 0.36f), FLinearColor(0.92f, 0.92f, 0.9f),
		FLinearColor(0.35f, 0.18f, 0.07f), FLinearColor(0.62f, 0.38f, 0.16f), FLinearColor(1.0f, 0.74f, 0.58f),
		FLinearColor(0.85f, 0.06f, 0.05f), FLinearColor(1.0f, 0.4f, 0.05f), FLinearColor(1.0f, 0.78f, 0.08f),
		FLinearColor(0.1f, 0.6f, 0.18f), FLinearColor(0.05f, 0.65f, 0.75f), FLinearColor(0.1f, 0.25f, 0.9f),
		FLinearColor(0.45f, 0.12f, 0.75f), FLinearColor(1.0f, 0.4f, 0.65f)};
	return Palette;
}

// ---------------------------------------------------------------------------------------------------- The look and the save

void FChaosImpactMyCharaLook::Reset()
{
	Name = TEXT("マイキャラ");
	Sleeves = 0;
	Paint.Reset();
	BodyColors.Init(FLinearColor(1.0f, 1.0f, 1.0f, 0.0f), ChaosImpactMyChara::BodyColourCount);
	Pieces.SetNum(static_cast<int32>(EChaosImpactMyCharaSlot::Count));
	for (int32 Index = 0; Index < Pieces.Num(); ++Index)
	{
		const EChaosImpactMyCharaSlot Slot = static_cast<EChaosImpactMyCharaSlot>(Index);
		Pieces[Index] = FChaosImpactMyCharaPiece();
		// (A face to begin with: eyes, brows, a nose and a mouth; no hair, beard, mole or watch.)
		Pieces[Index].Choice = Slot == EChaosImpactMyCharaSlot::Nose ? 0 : ChaosImpactMyChara::GetSlot(Slot).bOptional ? INDEX_NONE : 0;
	}
}

void FChaosImpactMyCharaLook::Sanitize()
{
	const int32 Count = static_cast<int32>(EChaosImpactMyCharaSlot::Count);
	if (Pieces.Num() != Count)
	{
		const TArray<FChaosImpactMyCharaPiece> Was = Pieces;
		Reset();
		for (int32 Index = 0; Index < FMath::Min(Was.Num(), Count); ++Index)
		{
			Pieces[Index] = Was[Index];
		}
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FChaosImpactMyCharaPiece& Piece = Pieces[Index];
		const EChaosImpactMyCharaSlot Slot = static_cast<EChaosImpactMyCharaSlot>(Index);
		const int32 Most = ChaosImpactMyChara::GetParts(Slot).Num() - 1;
		Piece.Choice = FMath::Clamp(Piece.Choice, ChaosImpactMyChara::GetSlot(Slot).bOptional ? INDEX_NONE : 0, Most);
		Piece.Offset = Piece.Offset.BoundToCube(40.0f);
		Piece.Scale = FVector(FMath::Clamp(Piece.Scale.X, 0.2f, 4.0f), FMath::Clamp(Piece.Scale.Y, 0.2f, 4.0f), FMath::Clamp(Piece.Scale.Z, 0.2f, 4.0f));
	}
	Sleeves = FMath::Min<uint8>(Sleeves, 1);
	Name = Name.Left(12);
	if (BodyColors.Num() == 4)
	{
		// (Made when the hair and the shoes were one colour: the shoes as the hair.)
		BodyColors.Add(BodyColors[3]);
	}
	BodyColors.SetNum(ChaosImpactMyChara::BodyColourCount);
}

UChaosImpactMyCharaSave* UChaosImpactMyCharaSave::Load()
{
	// (Kept for the whole run: read by menus every frame and by every マイキャラ model.)
	static UChaosImpactMyCharaSave* Kept = nullptr;
	if (IsValid(Kept))
	{
		return Kept;
	}
	UChaosImpactMyCharaSave* Save = nullptr;
	if (UGameplayStatics::DoesSaveGameExist(SaveSlotName, 0))
	{
		Save = Cast<UChaosImpactMyCharaSave>(UGameplayStatics::LoadGameFromSlot(SaveSlotName, 0));
	}
	if (!Save)
	{
		Save = Cast<UChaosImpactMyCharaSave>(UGameplayStatics::CreateSaveGameObject(StaticClass()));
	}
	Save->Slots.SetNum(SlotCount);
	for (FChaosImpactMyCharaLook& Look : Save->Slots)
	{
		if (Look.bMade)
		{
			Look.Sanitize();
		}
	}
	Save->LastSlot = FMath::Clamp(Save->LastSlot, 0, SlotCount - 1);
	Save->AddToRoot();
	Kept = Save;
	return Save;
}

TArray<int32> ChaosImpactMyChara::GetMadeSlots()
{
	TArray<int32> Made;
	const UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	for (int32 Slot = 0; Slot < Save->Slots.Num(); ++Slot)
	{
		if (Save->Slots[Slot].bMade)
		{
			Made.Add(Slot);
		}
	}
	return Made;
}

FChaosImpactMyCharaLook ChaosImpactMyChara::GetSavedLook(const int32 Slot)
{
	const UChaosImpactMyCharaSave* Save = UChaosImpactMyCharaSave::Load();
	return Save->GetLook(Save->Slots.IsValidIndex(Slot) && Save->Slots[Slot].bMade ? Slot : Save->LastSlot);
}

void UChaosImpactMyCharaSave::Save()
{
	UGameplayStatics::SaveGameToSlot(this, SaveSlotName, 0);
}

FChaosImpactMyCharaLook UChaosImpactMyCharaSave::GetLook(const int32 Slot) const
{
	FChaosImpactMyCharaLook Look;
	if (Slots.IsValidIndex(Slot) && Slots[Slot].bMade)
	{
		Look = Slots[Slot];
		Look.Sanitize();
	}
	else
	{
		Look.Reset();
	}
	return Look;
}

// ---------------------------------------------------------------------------------------------------- Colours and the wire

TArray<FLinearColor> ChaosImpactMyChara::GetPartColours(const FChaosImpactMyCharaLook& Look)
{
	TArray<FLinearColor> Colours;
	Colours.Init(FLinearColor(1.0f, 1.0f, 1.0f, 0.0f), BodyColourCount + 1);
	for (int32 Index = 0; Index < BodyColourCount && Look.BodyColors.IsValidIndex(Index); ++Index)
	{
		Colours[Index] = Look.BodyColors[Index];
	}
	// そで (the body's texture has the long sleeves): the shirt's colour for 長袖, the skin's for 半袖.
	const FLinearColor Shirt = Colours[0].A > 0.0f ? Colours[0] : FLinearColor(1.0f, 1.0f, 1.0f, 0.0f);
	const FLinearColor Skin = Colours[2].A > 0.0f ? Colours[2] : FLinearColor(FColor(0xfc, 0xe2, 0xc4));
	// (そで last, after the body's own.)
	Colours[BodyColourCount] = Look.Sleeves == 1 ? Shirt : FLinearColor(Skin.R, Skin.G, Skin.B, 1.0f);
	return Colours;
}

namespace
{
	void PutColour(TArray<uint8>& Out, const FLinearColor& Colour, const bool bOn)
	{
		const FColor C = Colour.ToFColor(true);
		Out.Add(bOn ? 1 : 0);
		Out.Add(C.R);
		Out.Add(C.G);
		Out.Add(C.B);
	}

	void PutShort(TArray<uint8>& Out, const float Value, const float Unit)
	{
		const int16 V = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(Value / Unit), -32000, 32000));
		Out.Add(static_cast<uint8>(V & 0xFF));
		Out.Add(static_cast<uint8>((V >> 8) & 0xFF));
	}

	struct FReader
	{
		const TArray<uint8>& Data;
		int32 At = 0;
		bool bOk = true;
		uint8 Byte()
		{
			if (!Data.IsValidIndex(At)) { bOk = false; return 0; }
			return Data[At++];
		}
		float Short(const float Unit)
		{
			const uint8 Lo = Byte();
			const uint8 Hi = Byte();
			return static_cast<int16>(static_cast<uint16>(Lo) | (static_cast<uint16>(Hi) << 8)) * Unit;
		}
		FLinearColor Colour(bool& bOn)
		{
			bOn = Byte() != 0;
			const uint8 R = Byte(), G = Byte(), B = Byte();
			return FLinearColor(FColor(R, G, B));
		}
	};

	/** 2: five body colours (1: four, the hair and the shoes one). */
	constexpr uint8 WireVersion = 2;
}

TArray<uint8> ChaosImpactMyChara::Encode(const FChaosImpactMyCharaLook& Source)
{
	FChaosImpactMyCharaLook Look = Source;
	Look.Sanitize();
	TArray<uint8> Out;
	Out.Add(WireVersion);
	Out.Add(Look.Sleeves);
	for (int32 Index = 0; Index < BodyColourCount; ++Index)
	{
		const FLinearColor Colour = Look.BodyColors.IsValidIndex(Index) ? Look.BodyColors[Index] : FLinearColor::White;
		PutColour(Out, Colour, Colour.A > 0.0f);
	}
	Out.Add(static_cast<uint8>(Look.Pieces.Num()));
	for (const FChaosImpactMyCharaPiece& Piece : Look.Pieces)
	{
		Out.Add(static_cast<uint8>(static_cast<int8>(FMath::Clamp(Piece.Choice, -1, 120))));
		PutShort(Out, Piece.Offset.X, 0.05f);
		PutShort(Out, Piece.Offset.Y, 0.05f);
		PutShort(Out, Piece.Offset.Z, 0.05f);
		PutShort(Out, Piece.Rotation.Pitch, 0.02f);
		PutShort(Out, Piece.Rotation.Yaw, 0.02f);
		PutShort(Out, Piece.Rotation.Roll, 0.02f);
		PutShort(Out, Piece.Scale.X, 0.001f);
		PutShort(Out, Piece.Scale.Y, 0.001f);
		PutShort(Out, Piece.Scale.Z, 0.001f);
		PutColour(Out, Piece.Color, Piece.bColored);
	}
	const FTCHARToUTF8 Name(*Look.Name);
	Out.Add(static_cast<uint8>(FMath::Min(Name.Length(), 60)));
	Out.Append(reinterpret_cast<const uint8*>(Name.Get()), FMath::Min(Name.Length(), 60));
	return Out;
}

bool ChaosImpactMyChara::Decode(const TArray<uint8>& Data, FChaosImpactMyCharaLook& OutLook)
{
	OutLook.Reset();
	FReader In{Data};
	const uint8 Version = In.Byte();
	if (Version != WireVersion && Version != 1)
	{
		return false;
	}
	OutLook.Sleeves = In.Byte();
	const int32 Sent = Version == 1 ? 4 : BodyColourCount;
	for (int32 Index = 0; Index < Sent; ++Index)
	{
		bool bOn = false;
		const FLinearColor Colour = In.Colour(bOn);
		OutLook.BodyColors[Index] = FLinearColor(Colour.R, Colour.G, Colour.B, bOn ? 1.0f : 0.0f);
	}
	if (Version == 1)
	{
		OutLook.BodyColors[4] = OutLook.BodyColors[3];
	}
	const int32 Count = In.Byte();
	for (int32 Index = 0; Index < Count && In.bOk; ++Index)
	{
		FChaosImpactMyCharaPiece Piece;
		Piece.Choice = static_cast<int8>(In.Byte());
		Piece.Offset.X = In.Short(0.05f);
		Piece.Offset.Y = In.Short(0.05f);
		Piece.Offset.Z = In.Short(0.05f);
		Piece.Rotation.Pitch = In.Short(0.02f);
		Piece.Rotation.Yaw = In.Short(0.02f);
		Piece.Rotation.Roll = In.Short(0.02f);
		Piece.Scale.X = In.Short(0.001f);
		Piece.Scale.Y = In.Short(0.001f);
		Piece.Scale.Z = In.Short(0.001f);
		Piece.Color = In.Colour(Piece.bColored);
		if (OutLook.Pieces.IsValidIndex(Index))
		{
			OutLook.Pieces[Index] = Piece;
		}
	}
	const int32 NameBytes = In.Byte();
	if (In.bOk && In.At + NameBytes <= Data.Num())
	{
		const FUTF8ToTCHAR Name(reinterpret_cast<const ANSICHAR*>(Data.GetData() + In.At), NameBytes);
		OutLook.Name = FString(Name.Length(), Name.Get());
	}
	OutLook.bMade = In.bOk;
	OutLook.Sanitize();
	return In.bOk;
}

// ---------------------------------------------------------------------------------------------------- The parts on a body

void UChaosImpactMyCharaParts::Apply(USkinnedMeshComponent* Body, const FChaosImpactMyCharaLook& Look)
{
	const USkinnedAsset* Asset = Body ? Body->GetSkinnedAsset() : nullptr;
	if (!Asset || !GetOwner())
	{
		return;
	}
	if (OnBody.Get() != Body)
	{
		for (FOn& Was : On)
		{
			if (Was.Pivot)
			{
				Was.Pivot->DestroyComponent();
			}
			if (Was.Mesh)
			{
				Was.Mesh->DestroyComponent();
			}
		}
		On.Reset();
		OnBody = Body;
	}
	const int32 Count = static_cast<int32>(EChaosImpactMyCharaSlot::Count);
	On.SetNum(Count);
	AnchorInBone.SetNum(Count);
	// The bones' places as the body was made (where the kinds' places are measured from).
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	TArray<FTransform> Space;
	Space.SetNum(Ref.GetNum());
	for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
	{
		const int32 Parent = Ref.GetParentIndex(Bone);
		Space[Bone] = Parent == INDEX_NONE ? Ref.GetRefBonePose()[Bone] : Ref.GetRefBonePose()[Bone] * Space[Parent];
	}
	UMaterialInterface* PartLook = LoadObject<UMaterialInterface>(nullptr, *(ChaosImpactMyChara::Folder + TEXT("/M_CI_MyCharaPart.M_CI_MyCharaPart")));
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const EChaosImpactMyCharaSlot Kind = static_cast<EChaosImpactMyCharaSlot>(Index);
		const FChaosImpactMyCharaSlotInfo& Info = ChaosImpactMyChara::GetSlot(Kind);
		const FChaosImpactMyCharaPiece Piece = Look.Pieces.IsValidIndex(Index) ? Look.Pieces[Index] : FChaosImpactMyCharaPiece();
		FOn& Part = On[Index];
		const int32 BoneIndex = Ref.FindBoneIndex(Info.Bone);
		if (BoneIndex != INDEX_NONE)
		{
			AnchorInBone[Index] = FTransform(Info.Anchor * ChaosImpactMyChara::ImportScale).GetRelativeTransform(Space[BoneIndex]);
		}
		UStaticMesh* Mesh = BoneIndex != INDEX_NONE ? ChaosImpactMyChara::LoadPart(Kind, Piece.Choice) : nullptr;
		if (!Mesh)
		{
			if (Part.Pivot)
			{
				Part.Pivot->SetVisibility(false, true);
			}
			Part.Choice = INDEX_NONE;
			continue;
		}
		if (!Part.Pivot)
		{
			Part.Pivot = NewObject<USceneComponent>(GetOwner());
			Part.Pivot->SetupAttachment(Body, Info.Bone);
			Part.Pivot->RegisterComponent();
			Part.Mesh = NewObject<UStaticMeshComponent>(GetOwner());
			Part.Mesh->SetupAttachment(Part.Pivot);
			Part.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part.Mesh->SetCastShadow(false);
			Part.Mesh->RegisterComponent();
			Keep.Add(Part.Pivot);
			Keep.Add(Part.Mesh);
		}
		Part.Pivot->SetVisibility(true, true);
		if (Part.Choice != Piece.Choice || Part.Mesh->GetStaticMesh() != Mesh)
		{
			Part.Choice = Piece.Choice;
			Part.Mesh->SetStaticMesh(Mesh);
			// Centred on itself (its file has it somewhere on a sheet), so it turns and sizes about its own middle.
			Part.Mesh->SetRelativeLocation(-Mesh->GetBounds().Origin);
			Part.Looks.Reset();
			for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
			{
				UMaterialInstanceDynamic* Made = UMaterialInstanceDynamic::Create(PartLook ? PartLook : Mesh->GetMaterial(Slot), this);
				Part.Mesh->SetMaterial(Slot, Made);
				Part.Looks.Add(Made);
			}
		}
		// Its colours: the main one (the first material) the player's if set; the rest as made.
		const TArray<FStaticMaterial>& Materials = Mesh->GetStaticMaterials();
		for (int32 Slot = 0; Slot < Part.Looks.Num(); ++Slot)
		{
			const FLinearColor Made = ChaosImpactMyChara::GetSlotColor(Materials.IsValidIndex(Slot) ? Materials[Slot].MaterialSlotName : NAME_None);
			if (Part.Looks[Slot])
			{
				Part.Looks[Slot]->SetVectorParameterValue(TEXT("Color"), Slot == 0 && Piece.bColored ? Piece.Color : Made);
			}
		}
		// Its place: its kind's, moved as the player moved it (the body's own space), turned and sized about itself; on the
		// bone, as the bone was when the body was made.
		const FTransform InBody(Piece.Rotation.Quaternion(), Info.Anchor * ChaosImpactMyChara::ImportScale + Piece.Offset, Piece.Scale);
		Part.Pivot->SetRelativeTransform(InBody.GetRelativeTransform(Space[BoneIndex]));
	}
}

UStaticMeshComponent* UChaosImpactMyCharaParts::GetPartMesh(const EChaosImpactMyCharaSlot Slot) const
{
	const int32 Index = static_cast<int32>(Slot);
	return On.IsValidIndex(Index) && On[Index].Choice != INDEX_NONE ? On[Index].Mesh.Get() : nullptr;
}

UChaosImpactMyCharaParts::UChaosImpactMyCharaParts()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UChaosImpactMyCharaParts::TickComponent(const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Follow();
}

void UChaosImpactMyCharaParts::Follow()
{
	for (const FOn& Part : On)
	{
		if (Part.Pivot && Part.Choice != INDEX_NONE)
		{
			Part.Pivot->UpdateComponentToWorld();
		}
	}
}

void UChaosImpactMyCharaParts::OnComponentDestroyed(const bool bDestroyingHierarchy)
{
	for (FOn& Part : On)
	{
		for (USceneComponent* Piece : TArray<USceneComponent*>{Part.Mesh, Part.Pivot})
		{
			if (IsValid(Piece) && !Piece->IsBeingDestroyed())
			{
				Piece->DestroyComponent();
			}
		}
	}
	On.Reset();
	OnBody.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

bool UChaosImpactMyCharaParts::GetSlotWorld(const EChaosImpactMyCharaSlot Slot, FVector& OutLocation) const
{
	const int32 Index = static_cast<int32>(Slot);
	const USkinnedMeshComponent* Body = OnBody.Get();
	if (!Body || !AnchorInBone.IsValidIndex(Index))
	{
		return false;
	}
	OutLocation = (AnchorInBone[Index] * Body->GetSocketTransform(ChaosImpactMyChara::GetSlot(Slot).Bone)).GetLocation();
	return true;
}

void UChaosImpactMyCharaParts::SetPartsVisible(const bool bShow)
{
	for (int32 Index = 0; Index < On.Num(); ++Index)
	{
		if (On[Index].Pivot)
		{
			On[Index].Pivot->SetVisibility(bShow && On[Index].Choice != INDEX_NONE, true);
		}
	}
}
