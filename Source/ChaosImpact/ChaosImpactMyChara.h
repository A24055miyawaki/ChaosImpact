// キャラクリエイト / マイキャラ (2026-11-20): a character made from the base body (/Game/ChaosImpact/MyChara/SK_MyChara) and
// parts put on its face, head and wrist, each part's kind, place, turn, size and colour the player's own, the shirt's sleeves,
// and paint over the body as in カラーエディット. Ten are kept (UChaosImpactMyCharaSave); a character's look goes online as
// data (FChaosImpactMyCharaLook). The parts are put on by UChaosImpactMyCharaParts, riding the body's head and wrist bones.
#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactBodyPaint.h"
#include "Components/SceneComponent.h"
#include "GameFramework/SaveGame.h"
#include "ChaosImpactMyChara.generated.h"

class UMaterialInstanceDynamic;
class USkinnedMeshComponent;
class USkeletalMesh;
class UStaticMesh;
class UStaticMeshComponent;

/** The kinds of part, in the order the maker lists them. */
enum class EChaosImpactMyCharaSlot : uint8
{
	Hair,
	Eyebrows,
	Eye,
	Nose,
	Mouth,
	Beard,
	Mole,
	Wrist,
	Count
};

/** One kind of part: what it is called, where it goes on the body (component space of the base body, cm), on which bone. */
struct FChaosImpactMyCharaSlotInfo
{
	const TCHAR* Name;
	const TCHAR* Folder;
	FVector Anchor;
	FName Bone;
	/** Can be left off (hair, beard, mole and wrist): the list starts with なし. */
	bool bOptional;
};

/** One part to choose: its asset (Parts/SM_MyChara_<Folder>_<Asset>) and what the maker calls it. */
struct FChaosImpactMyCharaPartInfo
{
	const TCHAR* Asset;
	const TCHAR* Name;
};

/** One part as the player set it. */
USTRUCT()
struct FChaosImpactMyCharaPiece
{
	GENERATED_BODY()

	/** Which part of its kind (INDEX_NONE: none). */
	UPROPERTY()
	int32 Choice = 0;

	/** Moved from where its kind goes (cm, the body's own space: X across, Y out of the face, Z up). */
	UPROPERTY()
	FVector Offset = FVector::ZeroVector;

	/** Turned (degrees: pitch, yaw, roll). */
	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;

	/** Size (each way; 1 as made). */
	UPROPERTY()
	FVector Scale = FVector::OneVector;

	/** Its colour (its main material; others keep theirs), when bColored. */
	UPROPERTY()
	FLinearColor Color = FLinearColor::Black;

	UPROPERTY()
	bool bColored = false;
};

/** A マイキャラ, as kept and as sent. */
USTRUCT()
struct FChaosImpactMyCharaLook
{
	GENERATED_BODY()

	UPROPERTY()
	FString Name;

	/** 0 半袖, 1 長袖. */
	UPROPERTY()
	uint8 Sleeves = 0;

	/** The body's colours (シャツ, ズボン, はだ, かみ, くつ; alpha 0: as its texture). */
	UPROPERTY()
	TArray<FLinearColor> BodyColors;

	/** One per EChaosImpactMyCharaSlot. */
	UPROPERTY()
	TArray<FChaosImpactMyCharaPiece> Pieces;

	/** Its paint over the body (as カラーエディット keeps a preset's). */
	UPROPERTY()
	TArray<FChaosImpactPaintLayerData> Paint;

	/** Made (an empty slot is not). */
	UPROPERTY()
	bool bMade = false;

	/** Every kind of part there, at its first choice (or none where it may be left off), as made. */
	void Reset();
	/** As many pieces as there are kinds, each choice in range. */
	void Sanitize();
};

/** The ten マイキャラ. */
UCLASS()
class CHAOSIMPACT_API UChaosImpactMyCharaSave : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 SlotCount = 10;

	UPROPERTY()
	TArray<FChaosImpactMyCharaLook> Slots;

	/** The one last made or picked. */
	UPROPERTY()
	int32 LastSlot = 0;

	/** The ten (read once, then kept: the same object every time, so change a copy of a look and put it back to save). */
	static UChaosImpactMyCharaSave* Load();
	void Save();
	/** That slot's look (made, or a fresh default when empty). */
	FChaosImpactMyCharaLook GetLook(int32 Slot) const;
};

namespace ChaosImpactMyChara
{
	inline const FString Folder = TEXT("/Game/ChaosImpact/MyChara");
	/** The body and its parts are imported at this scale (Scripts/Characters/import_mychara.py): the places of the kinds of
	 *  part are measured in the file's own. */
	inline constexpr float ImportScale = 0.75f;
	/** The body's parts as its material divides it (Scripts/Characters/CustomColour/mychara_masks.py): the five kept in a look
	 *  (シャツ, ズボン, はだ, かみ, くつ: the hair and the shoes one black in the texture, told apart by where they are on the
	 *  body), then そで (the sleeves' part, coloured as the shirt or the skin). */
	inline constexpr int32 BodyColourCount = 5;
	/** The puppet's part colours for a look (its body colours, and its sleeves as the shirt's or the skin's). */
	CHAOSIMPACT_API TArray<FLinearColor> GetPartColours(const FChaosImpactMyCharaLook& Look);
	/** A look as sent online (its parts and colours, not its paint): small, and read back with Decode. */
	CHAOSIMPACT_API TArray<uint8> Encode(const FChaosImpactMyCharaLook& Look);
	CHAOSIMPACT_API bool Decode(const TArray<uint8>& Data, FChaosImpactMyCharaLook& OutLook);
	CHAOSIMPACT_API const FChaosImpactMyCharaSlotInfo& GetSlot(EChaosImpactMyCharaSlot Slot);
	CHAOSIMPACT_API const TArray<FChaosImpactMyCharaPartInfo>& GetParts(EChaosImpactMyCharaSlot Slot);
	CHAOSIMPACT_API UStaticMesh* LoadPart(EChaosImpactMyCharaSlot Slot, int32 Choice);
	/** A part's own colour for one of its materials (by the material's name in its file: Kuro, Siro, Aka...). */
	CHAOSIMPACT_API FLinearColor GetSlotColor(FName MaterialSlot);
	/** The palette offered for parts (and paint). */
	CHAOSIMPACT_API const TArray<FLinearColor>& GetPalette();
	/** The slots holding a made マイキャラ, in order (what the character select offers). */
	CHAOSIMPACT_API TArray<int32> GetMadeSlots();
	/** The look of a slot (INDEX_NONE or an empty one: the last made or picked). */
	CHAOSIMPACT_API FChaosImpactMyCharaLook GetSavedLook(int32 Slot);
}

/**
 * The parts of a マイキャラ, put on a body (the puppet's skinned model, or a plain skeletal mesh): each on its bone at its
 * kind's place, then moved, turned, sized and coloured as the look says. Apply again whenever the look changes.
 */
UCLASS()
class CHAOSIMPACT_API UChaosImpactMyCharaParts : public USceneComponent
{
	GENERATED_BODY()

public:
	UChaosImpactMyCharaParts();
	/** Each frame after the body is posed: the parts put back on their bones (a posed model's bones move after its children
	 *  were placed, which would leave the face behind while it runs or jumps). */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/** The parts on their bones now. */
	void Follow();
	/** Puts the look's parts on Body (built afresh only where a part's choice changed). */
	void Apply(USkinnedMeshComponent* Body, const FChaosImpactMyCharaLook& Look);
	/** The part of a kind (its mesh), if one is on. */
	UStaticMeshComponent* GetPartMesh(EChaosImpactMyCharaSlot Slot) const;
	void SetPartsVisible(bool bShow);
	/** Where a kind of part goes on the body now (its place, before the player's moving), in world space. */
	bool GetSlotWorld(EChaosImpactMyCharaSlot Slot, FVector& OutLocation) const;
	/** The body the parts are on (its component space is the space a piece's offset is in). */
	USkinnedMeshComponent* GetBody() const { return OnBody.Get(); }

protected:
	/** Its parts belong to the owning actor: removed with it (a model rebuilt would otherwise leave the old face behind). */
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	struct FOn
	{
		TObjectPtr<USceneComponent> Pivot;
		TObjectPtr<UStaticMeshComponent> Mesh;
		int32 Choice = INDEX_NONE;
		TArray<TObjectPtr<UMaterialInstanceDynamic>> Looks;
	};
	TArray<FOn> On;
	/** Each kind's place on its bone (from the body as made). */
	TArray<FTransform> AnchorInBone;
	TWeakObjectPtr<USkinnedMeshComponent> OnBody;
	UPROPERTY() TArray<TObjectPtr<UObject>> Keep;
};
