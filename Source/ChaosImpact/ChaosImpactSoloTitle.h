#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactSoloTitle.generated.h"

class ACameraActor;
class UChaosImpactSoloTitleWidget;

/** What solo mode's title shows: the logo waiting for a press, the three files, a file about to be erased. */
UENUM()
enum class EChaosImpactSoloTitleStep : uint8
{
	Press,
	Files,
	ConfirmErase,
	/** (2026-11-22) A new file: its difficulty picked first. */
	Difficulty,
	Leaving
};

/** One file's card on the title. */
struct FChaosImpactSoloFileView
{
	bool bExists = false;
	int32 Cleared = 0;
	int32 Total = 30;
	/** 1 or 2: the map the file is on. */
	int32 Map = 1;
	/** Where the player last stood (its region and name). */
	FString Area;
	FString Place;
	FDateTime LastPlayed;
	bool bAllClear = false;
	/** Its difficulty (ChaosImpactSolo::Difficulty*). */
	int32 Difficulty = 1;
};

/**
 * Solo mode's own title (its level is /Game/ChaosImpact/solo/Title/Lvl_SoloTitle, opened with ?CISoloTitle=1; the
 * player controller makes one of these there): stage 15's sky temple at dusk behind the logo, the camera drifting
 * slowly; a press opens the three files (each with how far it has come), a file is started or carried on, or erased
 * after asking; back returns to the game's title.
 */
UCLASS(NotPlaceable)
class CHAOSIMPACT_API AChaosImpactSoloTitle : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactSoloTitle();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	static AChaosImpactSoloTitle* Find(const UObject* WorldContext);
	/** The camera's tag in the title level (its view; the title drifts it). */
	static const FName CameraTag;

	EChaosImpactSoloTitleStep GetStep() const { return Step; }
	/** Seconds since the title opened, and since the step changed. */
	float GetAge() const { return Age; }
	float GetStepAge() const { return StepAge; }
	/** The file picked (0-2). */
	int32 GetSelected() const { return Selected; }
	/** On the erase question: true when "はい" is picked. */
	bool IsEraseYes() const { return bEraseYes; }
	/** The mouse is over the picked file's erase button. */
	bool IsEraseHovered() const { return bEraseHovered; }
	const FChaosImpactSoloFileView& GetFile(int32 Index) const { return Files[FMath::Clamp(Index, 0, 2)]; }

	// ---- Actions (the input calls these; tests too)
	/** From the logo to the files. */
	void OpenFiles();
	/** Starts (or carries on) a file: 0-2. */
	void StartFile(int32 Index);
	/** Asks before erasing a file (0-2) that exists. */
	void AskErase(int32 Index);
	/** Answers the question. */
	void AnswerErase(bool bYes);
	/** Back a step (from the logo: the game's title). */
	void Back();
	/** The new file's difficulty: the one picked (0-3), whether カオス may be picked, picking one, and starting with it. */
	int32 GetDifficultyPick() const { return DifficultyPick; }
	bool IsExtremeOpen() const { return bExtremeOpen; }
	/** (2026-11-22) After the first clear: what it opened, one after the other (0 元ドッチ・ボール大統領, 1 カオス; -1 none now). */
	int32 GetNotice() const { return Notice; }
	float GetNoticeAge() const { return NoticeAge; }
	/** On to the next announcement (or done). */
	void NextNotice();
	void PickDifficulty(int32 Mode);
	void ConfirmDifficulty();

private:
	void UpdateInput(APlayerController* PC, float DeltaSeconds);
	void UpdateCamera(float DeltaSeconds);
	void ReadFiles();
	void SetStep(EChaosImpactSoloTitleStep NewStep);
	void Move(int32 Direction);

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;
	UPROPERTY(Transient)
	TObjectPtr<UChaosImpactSoloTitleWidget> Widget;

	FTransform CameraHome;
	EChaosImpactSoloTitleStep Step = EChaosImpactSoloTitleStep::Press;
	float Age = 0.0f;
	float StepAge = 0.0f;
	int32 Selected = 0;
	bool bEraseYes = false;
	int32 DifficultyPick = 1;
	int32 Notice = -1;
	float NoticeAge = 0.0f;
	bool bExtremeOpen = false;
	bool bEraseHovered = false;
	int32 LeavingTo = 0;
	FChaosImpactSoloFileView Files[3];
	float StickX = 0.0f;
	/** The secret command on the file list (↑↑↓↓←→←→ B A): how far along it is, and the file it was begun on. */
	int32 CommandStep = 0;
	int32 CommandFile = 0;
	/** Reads the command; true when this frame's key went to it (it must not also move, go back or start). */
	bool ReadSecretCommand(APlayerController* PC);
	/** That file made a save with every stage cleared. */
	void MakeAllClearFile(int32 Index);
	FVector2D LastMouse = FVector2D(-1.0, -1.0);
	/** スマホ版: the finger (a tap acts as the finger lifts, where it went down). */
	bool bFingerDown = false;
	FVector2D FingerAt = FVector2D::ZeroVector;
	FVector2D FingerStart = FVector2D::ZeroVector;
	bool bPawnHidden = false;
};
