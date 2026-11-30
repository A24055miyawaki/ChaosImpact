#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactWorldMap.generated.h"

class ACameraActor;
class AChaosImpactCharacter;
class UChaosImpactSoloProgress;
class UChaosImpactWorldMapWidget;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;
class UTexture2D;

/**
 * Solo mode's world map: a raised board (a diorama of the world) that the player's own character walks on, along the
 * lines between the stages; standing on a stage's pedestal and pressing the confirm button plays it.
 *
 * At first fog covers the whole board but the first stage. Each stage cleared clears the fog off the stages it opens,
 * with the camera going over to watch (once). Since 2026-11-22 every world has a map of its own (six, each its own land:
 * the harbour town, the frosted forest, the islands in the sky, the ice state, the fire state, the capital). The road runs
 * off one map's edge and onto the next (running onto its end: a loading screen, then the player runs in on the next map);
 * between worlds 3 and 4 the sky gate is gone through (a flash of white), as before.
 *
 * Everything (the board, the regions' miniatures, the paths, the pedestals, the fog) is built by this actor from the
 * layout in its .cpp, so a level only needs this actor (Map Index), its lights and a player start.
 */
UCLASS(meta=(DisplayName="Chaos Impact World Map"))
class CHAOSIMPACT_API AChaosImpactWorldMap : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactWorldMap();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Its world (1-6; worlds 1-3 are 占領された世界, 4-6 デットボール合衆国, dark all over). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|World Map", meta=(ClampMin="1", ClampMax="6"))
	int32 MapIndex = 1;
	bool IsDark() const { return MapIndex >= 4; }

	/** Each world's colours (its land, its roads, its fog, what lies below it). */
	struct FTheme
	{
		FLinearColor BoardTop;
		FLinearColor BoardSide;
		FLinearColor RoadEdge;
		FLinearColor RoadDash;
		float DashGlow = 3.0f;
		FLinearColor Stone;
		FLinearColor TopOpen;
		FLinearColor FogColor;
		FLinearColor FogShade;
		FLinearColor BelowHollow;
		FLinearColor BelowCrest;
		float BelowIntensity = 1.2f;
		FLinearColor Dust;
		FLinearColor Ring;
		float BoardRadius = 1800.0f;
	};
	const FTheme& GetTheme() const;

	/** The world map in the current world, if any. */
	static AChaosImpactWorldMap* Find(const UObject* WorldContext);

	// ---- For the HUD and tests

	/** The node the player stands on (a stage number or a gate), 0 when between nodes. */
	int32 GetFocusedNode() const { return FocusedNode; }
	/** Confirm and clicks count now (the map has been up a moment and every button was let go since arriving). */
	bool IsReadyForInput() const { return bInputReleasedSinceArrival; }
	/** How far the focused node's card has slid in (0-1). */
	float GetCardAlpha() const { return CardAlpha; }
	/** Running in along the road from the last map (or off along it to the next). */
	bool IsOnRoad() const { return bArriving || bEnterRoad; }
	/** The fog is being cleared off newly opened stages (the player waits). */
	bool IsRevealing() const { return RevealStep != ERevealStep::None; }
	/** The whole map seen from above (M, the mouse wheel or the pad's Y): 0 walking - 1 overview. */
	bool IsOverview() const { return bOverview; }
	float GetOverviewBlend() const { return OverviewBlend; }
	/** Opens or closes the whole-map view. */
	void SetOverview(bool bOn);
	/** Seconds since the reveal began (for its call-out), or -1. */
	float GetRevealSeconds() const;
	/** The node the fog is clearing off now (0 while the camera travels or waits). */
	int32 GetRevealingNode() const { return RevealStep == ERevealStep::Clear && RevealQueue.Num() ? RevealQueue[0] : 0; }
	/** Seconds into the current step of the reveal. */
	float GetRevealStepSeconds() const { return RevealTime; }
	UChaosImpactSoloProgress* GetProgress() const { return Progress; }
	TArray<int32> GetNodeIds() const;
	bool HasNode(int32 Id) const;
	FVector GetNodeLocation(int32 Id) const;
	/** Every stage of this map is cleared: no fog left anywhere on it. */
	bool IsMapComplete() const;
	/** How far the fog has gone off the whole map (0 - 1, 1 once every stage of it is cleared). */
	float GetFullClear() const { return FullClear; }
	/** How clear of fog a node is (0 hidden - 1 revealed). */
	float GetNodeReveal(int32 Id) const;
	/** A point the player may stand on (on a path that is open, or a revealed node's pedestal). */
	bool IsWalkable(const FVector& Location) const;
	/** The nearest point the player may stand on. */
	FVector ClampToPaths(const FVector& Location) const;
	/** Plays the focused stage (or goes through the focused gate). Returns false when it cannot. */
	bool ConfirmFocused();

	// ---- The journey (ChaosImpactWorldMapTravel.cpp): running stage to stage, the way into a stage, the worlds' banners.
	bool IsDashing() const { return bDashing; }
	/** Picking a stage: 0 before, rising to 1 as the circle shuts on the player (the level then loads). */
	float GetIris() const;
	/** White over everything: going through the gate, and coming out of it on the other map. */
	float GetWhite() const;
	FVector GetPlayerLocation() const;
	/** A world's banner across the screen: its world, how long it has shown (< 0: none now), and whether it is WORLD CLEAR. */
	int32 GetBannerWorld() const { return BannerWorld; }
	float GetBannerAge() const;
	bool IsBannerClear() const { return bBannerClear; }
	/** Tests: run to the stage that way (as a push of the stick on a stage would). */
	int32 PickDashTarget(const FVector& Direction) const;
	void BeginDash(int32 Target);
	/** Development (not in shipping builds): the focused stage counts as cleared (the C key on the map). */
	bool DevClearFocused();
	/** The focused stage counted as cleared (what it opens comes out of the fog as after a real clear). */
	bool ClearFocused();
	/** Walks the player along the paths to a node (as a click on it does). */
	void WalkTo(int32 Id);
	/** Straight onto a pedestal (from the whole map's view: a stage already open). */
	void WarpToNode(int32 Id);
	/** Re-reads the progress (a development unlock or reset) and shows it at once. */
	void RefreshFromProgress();

	// ---- コースセレクト (2026-11-22, ChaosImpactWorldMapCourse.cpp): a menu over the map to pick any open stage of any world
	// reached, and go straight there (on this map a warp, another world's map through its loading screen).
	bool IsCourseSelect() const { return bCourse; }
	int32 GetCourseWorld() const { return CourseWorld; }
	int32 GetCourseIndex() const { return CourseIndex; }
	/** The stage picked (its world's first + the index). */
	int32 GetCourseStage() const { return (CourseWorld - 1) * 5 + 1 + CourseIndex; }
	/** Seconds since it opened, and since the world last changed (and which way: -1 back, 1 on). */
	float GetCourseAge() const;
	float GetCourseWorldAge() const;
	int32 GetCourseWorldDirection() const { return CourseWorldDirection; }
	/** A world any of whose stages is open; a stage that can be gone to (open or cleared). */
	bool IsCourseWorldOpen(int32 World) const;
	bool IsCourseStageOpen(int32 Stage) const;
	/** The stage the player was last on in that world (the map's "you are here"), 0 if none. */
	int32 GetCourseHere(int32 World) const;
	bool OpenCourseSelect();
	void CloseCourseSelect();
	void StepCourse(int32 Delta);
	void StepCourseWorld(int32 Delta);
	void PickCourse(int32 Index);
	/** Goes to the picked stage (false: it cannot be gone to). */
	bool ConfirmCourse();

	// ---- (2026-11-22) The file's difficulty, picked from cards over the map (the pause menu's 難易度).
	bool IsDifficultyPick() const { return bDifficultyPick; }
	int32 GetDifficultyPick() const { return DifficultyPick; }
	bool IsDifficultyExtremeOpen() const { return bDifficultyExtremeOpen; }
	/** (2026-11-26) A カオス file stays カオス (the others cannot be chosen on it). */
	bool IsDifficultyFixed() const { return bDifficultyFixed; }
	float GetDifficultyPickAge() const;
	void OpenDifficultyPick();
	void CloseDifficultyPick();
	void PickDifficulty(int32 Mode);
	/** The picked one made the file's (saved at once, in the map's own progress too). */
	void ConfirmDifficulty();

	/** Half the width of a path the player can walk (from its centre line). */
	static constexpr float PathHalfWidth = 95.0f;
	static constexpr float NodeRadius = 230.0f;

	enum class ERevealStep : uint8 { None, Wait, Travel, Clear, Return };

private:
	struct FNode
	{
		int32 Id = 0;
		FVector2D At = FVector2D::ZeroVector;
		/** 0-1, animated while the fog clears off it. */
		float Reveal = 0.0f;
		bool bRevealed = false;
		TObjectPtr<UStaticMeshComponent> Crystal = nullptr;
		TObjectPtr<UProceduralMeshComponent> Top = nullptr;
		TObjectPtr<UProceduralMeshComponent> Ring = nullptr;
		TObjectPtr<UTextRenderComponent> Number = nullptr;
		TObjectPtr<UStaticMeshComponent> FlagCloth = nullptr;
		TObjectPtr<UStaticMeshComponent> FlagBall = nullptr;
		TObjectPtr<UPointLightComponent> Light = nullptr;
		TArray<TObjectPtr<USceneComponent>> Lock;
		/** Scenery belonging to this node: hidden while it is in the fog. */
		TArray<TObjectPtr<USceneComponent>> Parts;
		float Spin = 0.0f;
	};
	struct FEdge
	{
		int32 From = 0;
		int32 To = 0;
		TArray<FVector> Points;
		bool bOpen = false;
		TArray<TObjectPtr<USceneComponent>> Parts;
	};

	// ---- Building
	void Build();
	void ClearBuilt();
	void LoadAssets();
	void MakeLayout();
	void BuildBoard();
	void BuildPaths();
	void BuildNodes();
	void BuildFog();
	/** Each world's land and what stands on it (ChaosImpactWorldMapWorlds.cpp). */
	void BuildScenery();
	void BuildWorld1();
	void BuildWorld2();
	void BuildWorld3();
	void BuildWorld4();
	void BuildWorld5();
	void BuildWorld6();
	/** A road's end: the arch at the board's edge, and the bridge going on off it into the distance. */
	void BuildRoadEnd(const FNode& Node);
	/** While the scenery is placed: anything put on a road or a pedestal is written to the log (to be moved). */
	bool bCheckScenery = false;
	int32 SceneryOverlaps = 0;
	/** Clear of every road and pedestal by Margin. */
	bool IsClearOfPaths(const FVector2D& P, float Margin) const;
	FVector2D NodeAt(int32 Id) const;
	/** The nearest spot to Want clear of the roads and pedestals by Margin. */
	FVector2D FindClearSpot(const FVector2D& Want, float Margin) const;
	/** The stage (not a road's end) nearest P. */
	int32 NearestStage(const FVector2D& P, float& OutDistance) const;
	/** A road's end: the way on, out over the edge. */
	FVector2D GetRoadOutward(int32 Id) const;
	/** A strip along a polyline (an extra road, a river of lava, a rail), lit or glowing. */
	UProceduralMeshComponent* AddStrip(const TArray<FVector>& Points, float Width, float Top, float Thick, const FLinearColor& Color,
		int32 Node, bool bGlow = false, float Glow = 3.0f, bool bCollide = false);
	/** Smooth curve from one node to another, bending sideways by Bend (cm) in the middle. */
	TArray<FVector> CurveBetween(const FVector2D& A, const FVector2D& B, float Bend) const;

	UMaterialInstanceDynamic* Mid(UMaterialInterface* Base, const FLinearColor& Color, float Extra = -1.0f);
	UStaticMeshComponent* AddMesh(UStaticMesh* Mesh, const FVector& Location, const FRotator& Rotation, const FVector& Scale,
		UMaterialInterface* Material, int32 Node = 0, bool bCollide = false);
	/** A painted block (the engine cube, a metre each way, about its middle). */
	UStaticMeshComponent* AddBlock(const FVector& Center, const FVector& Size, const FLinearColor& Color, int32 Node = 0, float Yaw = 0.0f);
	UStaticMeshComponent* AddShape(UStaticMesh* Mesh, const FVector& Location, const FVector& Scale, const FLinearColor& Color,
		int32 Node = 0, const FRotator& Rotation = FRotator::ZeroRotator, bool bGlow = false, float GlowIntensity = 4.0f);
	UProceduralMeshComponent* AddProc(const FString& Name, int32 Node, UMaterialInterface* Material, bool bCollide);
	/** A plate: Outline extruded down from Top, its top edge bevelled. */
	UProceduralMeshComponent* AddSlab(const TArray<FVector2D>& Outline, float Top, float Thickness, float Bevel,
		const FLinearColor& TopColor, const FLinearColor& SideColor, int32 Node = 0, bool bCollide = false, UMaterialInterface* Material = nullptr);
	UTextRenderComponent* AddText(const FString& Text, const FVector& Location, const FRotator& Rotation, float Size,
		const FLinearColor& Color, int32 Node = 0);
	UPointLightComponent* AddLight(const FVector& Location, const FLinearColor& Color, float Intensity, float Radius, int32 Node = 0);
	void Own(USceneComponent* Part, int32 Node);
	/** A ring of points (a circle or an ellipse), jagged by Jitter (0-1) like a broken edge. */
	static TArray<FVector2D> Blob(const FVector2D& Center, const FVector2D& Radius, int32 Points, float Jitter, float Seed);
	/** The convex hull of circles round the given points (a region's plate). */
	static TArray<FVector2D> HullAround(const TArray<FVector2D>& Points, float Radius, float Jitter, float Seed);

	// ---- Scenery pieces
	void AddTree(const FVector2D& At, float Height, const FLinearColor& Leaves, int32 Node, float Seed);
	void AddBuilding(const FVector2D& At, const FVector& Size, const FLinearColor& Color, const FLinearColor& Windows, int32 Node, float Yaw = 0.0f);
	void AddFlagPole(const FVector2D& At, const FLinearColor& Color, int32 Node, float Height = 260.0f);
	void AddCloudPuff(const FVector& At, float Size, int32 Node, const FLinearColor& Color);
	void AddPillar(const FVector2D& At, float Height, float Radius, const FLinearColor& Color, int32 Node);
	void AddSnowTree(const FVector2D& At, float Height, int32 Node, float Seed);
	/** A shima-enaga (the ball's bird) sitting on the board, hopping now and then. */
	void AddSimae(const FVector& At, float Yaw, float Scale, int32 Node);

	// ---- Play
	void PlacePlayer();
	AChaosImpactCharacter* GetPlayer() const;
	void UpdateConstraint(AChaosImpactCharacter* Player);
	void UpdateFocus(AChaosImpactCharacter* Player, float DeltaSeconds);
	void UpdateInput(AChaosImpactCharacter* Player);
	void UpdateAutoWalk(AChaosImpactCharacter* Player);
	void UpdateTravel(AChaosImpactCharacter* Player, float DeltaSeconds);
	/** The route along the open paths to a stage (BeginDash runs it). */
	void RouteTo(int32 Id);
	void BeginEnter(int32 Node, bool bGate);
	/** Onto a road's end: on along the road off the board, the screen shutting, then the next map (UpdateEnter). */
	void BeginRoadLeave(int32 Node);
	/** Come onto this map by the road: in along it from off the board to its end, then on to the first stage. */
	void UpdateArrival(AChaosImpactCharacter* Player, float DeltaSeconds);
	void UpdateEnter();
	float GetEnterTime() const;
	void ShowWorldBanner(int32 WorldNumber, bool bClear, bool bFanfare = true);
	void NoteWorldEntered(int32 Node);
	void UpdateCamera(AChaosImpactCharacter* Player, float DeltaSeconds);
	void UpdateCourseInput(class AChaosImpactPlayerController* PC);
	void UpdateDifficultyInput(class AChaosImpactPlayerController* PC);
	bool bDifficultyPick = false;
	bool bDifficultyExtremeOpen = false;
	bool bDifficultyFixed = false;
	int32 DifficultyPick = 1;
	double DifficultyPickAt = -1.0;
	bool bCourse = false;
	int32 CourseWorld = 1;
	int32 CourseIndex = 0;
	int32 CourseWorldDirection = 0;
	double CourseOpenedAt = -1.0;
	double CourseWorldAt = -1.0;
	double CourseRepeatAt = 0.0;
	int32 CourseStickHeld = 0;
	/** Where the mouse was (a move over a card picks it; not where it happened to rest when the menu opened). */
	FVector2D CourseMouse = FVector2D(-10.0, -10.0);
	void UpdateReveal(float DeltaSeconds);
	void UpdateNodeLook(float DeltaSeconds);
	/** Applies the progress to every node and path (Animate: newly opened ones start in the fog). */
	void ApplyProgress(bool bAnimate);
	void UpdateEdgesOpen();
	void PaintFogMask();
	/** The open path network's nearest point to Location (and which edge, and how far along it). */
	FVector NearestOnNetwork(const FVector& Location, int32* OutEdge = nullptr, int32* OutSegment = nullptr) const;
	int32 NodeIndex(int32 Id) const;
	/** A route along open paths from where the player stands to a point on the network. */
	bool PlanRoute(const FVector& From, const FVector& To, TArray<FVector>& OutRoute) const;
	void SetPlayerFrozen(bool bFrozen);

	TArray<FNode> Nodes;
	TArray<FEdge> Edges;
	/** Built parts (cleared before a rebuild). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Built;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FogMaterials;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FogMask;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FogSheets;
	/** The fog going off the whole map once it is all cleared (0 - 1). */
	float FullClear = 0.0f;
	bool bComplete = false;
	UPROPERTY(Transient)
	TObjectPtr<UChaosImpactSoloProgress> Progress;
	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> MapCamera;
	UPROPERTY(Transient)
	TObjectPtr<UChaosImpactWorldMapWidget> Widget;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> MidCache;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PlaneMesh;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> LitMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GlowMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> WaterMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> FogMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CloudSeaMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TextMaterial;

	FBox2D BoardBounds = FBox2D(ForceInit);
	TArray<uint8> MaskPixels;
	int32 MaskWidth = 0;
	int32 MaskHeight = 0;
	bool bMaskDirty = true;

	int32 FocusedNode = 0;
	int32 CardNode = 0;
	float CardAlpha = 0.0f;
	bool bPlaced = false;
	bool bLeaving = false;
	FVector CameraFocus = FVector::ZeroVector;
	/** The focus's spring speed (the camera eases off and into place instead of chasing at a fixed rate). */
	FVector CameraFocusVelocity = FVector::ZeroVector;
	/**
	 * A long move of the camera (to a stage coming out of the fog, back to the player, to a stage warped to) is one
	 * clear イージーイーズ glide: from TweenFrom, gathering speed, quickest midway, settling onto its target. Negative
	 * TweenTime: none (the camera follows on its spring).
	 */
	FVector TweenFrom = FVector::ZeroVector;
	float TweenTime = -1.0f;
	float TweenSeconds = 1.0f;
	FVector LastWant = FVector::ZeroVector;
	bool IsCameraGliding() const { return TweenTime >= 0.0f && TweenTime < TweenSeconds; }
	bool bCameraFocusSet = false;

	/** Reveal: nodes that come out of the fog this time, in order. */
	TArray<int32> RevealQueue;
	ERevealStep RevealStep = ERevealStep::None;
	float RevealTime = 0.0f;
	double RevealStartedAt = 0.0;
	FVector RevealTarget = FVector::ZeroVector;

	/** A click's route along the paths. */
	TArray<FVector> AutoRoute;
	bool bDashing = false;
	int32 DashTarget = 0;
	double DashArrivedAt = -1.0;
	double LastDustAt = 0.0;
	double EnterStartedAt = -1.0;
	int32 EnterNode = 0;
	bool bEnterGate = false;
	/** Off along the road (the way it goes), or in along it (from where, to which end; then the stage to run on to). */
	bool bEnterRoad = false;
	FVector LeaveDirection = FVector::ForwardVector;
	bool bArriving = false;
	bool bArrivalStarted = false;
	int32 ArriveNode = 0;
	int32 AutoDashNode = 0;
	double ArriveStartedAt = -1.0;
	bool bEnterOpened = false;
	double ArriveWhiteAt = -1.0;
	int32 BannerWorld = 0;
	double BannerAt = -1.0;
	bool bBannerClear = false;
	int32 LastWorld = 0;
	float SavedAcceleration = -1.0f;
	float SavedBraking = 0.0f;
	int32 AutoIndex = 0;
	/** How long the current route has been walked (its start eases in). */
	float AutoWalkTime = 0.0f;
	int32 AutoGoalNode = 0;
	/**
	 * Confirm and clicks count only once the map has been up a moment with every button let go: a press carried over
	 * from the loading screen (its mini-game is played with the same buttons) must not walk straight into stage 1.
	 */
	double InputReadyAt = -1.0;
	bool bInputReleasedSinceArrival = false;
	bool bConfirmHeld = true;
	bool bClickHeld = true;
	bool bOverview = false;
	/** Into and out of the whole-map view: OverviewLinear goes across at an even pace, OverviewBlend is it eased. */
	float OverviewLinear = 0.0f;
	float OverviewBlend = 0.0f;
	bool bOverviewKeyHeld = true;
	/** スマホ版: the finger on the screen (a tap on the card plays, on the whole map's button toggles it). */
	bool bTapDown = false;
	FVector2D TapStart = FVector2D::ZeroVector;
	FVector2D TapLast = FVector2D::ZeroVector;
	double TapStartAt = 0.0;
	FBox2D NodeBounds = FBox2D(ForceInit);
	/** The birds (their roots), hopping in Tick. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Birds;
	TArray<float> BirdGround;
	double ArrivedAt = 0.0;
};
