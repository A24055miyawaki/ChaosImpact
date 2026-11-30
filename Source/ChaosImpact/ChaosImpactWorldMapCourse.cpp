// The world map's コースセレクト (2026-11-22): opened over the map (Tab, the pad's View / Select button, the phone's button),
// it shows one world at a time (its whole map, the card of each of its stages) and goes straight to the stage picked: on
// this map a warp onto it, in another world that world's map through its loading screen, the player on the stage.
#include "ChaosImpactWorldMap.h"

#include "ChaosImpactCharacter.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMapWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"

float AChaosImpactWorldMap::GetCourseAge() const
{
	return CourseOpenedAt < 0.0 ? 0.0f : static_cast<float>(FPlatformTime::Seconds() - CourseOpenedAt);
}

float AChaosImpactWorldMap::GetCourseWorldAge() const
{
	return CourseWorldAt < 0.0 ? 10.0f : static_cast<float>(FPlatformTime::Seconds() - CourseWorldAt);
}

bool AChaosImpactWorldMap::IsCourseStageOpen(const int32 Stage) const
{
	return Progress && Stage >= 1 && Stage <= ChaosImpactSolo::StageCount && (Progress->bUnlockAll || Progress->IsAvailable(Stage) || Progress->IsCleared(Stage));
}

bool AChaosImpactWorldMap::IsCourseWorldOpen(const int32 World) const
{
	for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld; ++I)
	{
		if (IsCourseStageOpen((World - 1) * ChaosImpactSolo::StagesPerWorld + 1 + I))
		{
			return true;
		}
	}
	return false;
}

int32 AChaosImpactWorldMap::GetCourseHere(const int32 World) const
{
	if (World == MapIndex)
	{
		const int32 Here = FocusedNode ? FocusedNode : (Progress ? Progress->LastNode : 0);
		return ChaosImpactSolo::GetWorld(Here) == World ? Here : 0;
	}
	return 0;
}

bool AChaosImpactWorldMap::OpenCourseSelect()
{
	if (bCourse || bLeaving || bArriving || bDashing || AutoRoute.Num() || IsRevealing() || EnterStartedAt >= 0.0)
	{
		return false;
	}
	SetOverview(false);
	bCourse = true;
	CourseOpenedAt = FPlatformTime::Seconds();
	CourseWorldAt = -1.0;
	CourseWorld = FMath::Clamp(MapIndex, 1, ChaosImpactSolo::WorldCount);
	// (On a stage: that one; else the furthest open one of this world.)
	CourseIndex = 0;
	const int32 First = (CourseWorld - 1) * ChaosImpactSolo::StagesPerWorld + 1;
	if (ChaosImpactSolo::GetWorld(FocusedNode) == CourseWorld)
	{
		CourseIndex = FocusedNode - First;
	}
	else
	{
		for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld; ++I)
		{
			CourseIndex = IsCourseStageOpen(First + I) ? I : CourseIndex;
		}
	}
	CourseRepeatAt = CourseOpenedAt + 0.25;
	CourseMouse = FVector2D(-10.0, -10.0);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiOpen);
	return true;
}

void AChaosImpactWorldMap::CloseCourseSelect()
{
	if (!bCourse)
	{
		return;
	}
	bCourse = false;
	bConfirmHeld = true;
	bClickHeld = true;
	// (A direction still held from the menu must not send the player running.)
	DashArrivedAt = FPlatformTime::Seconds() + 0.25;
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiBack);
}

void AChaosImpactWorldMap::StepCourse(const int32 Delta)
{
	const int32 Next = FMath::Clamp(CourseIndex + Delta, 0, ChaosImpactSolo::StagesPerWorld - 1);
	if (Next != CourseIndex)
	{
		CourseIndex = Next;
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiMove);
		return;
	}
	// Off the end of a world's row: on into the next (or back) world open.
	StepCourseWorld(Delta);
	if (CourseWorldAt >= 0.0 && GetCourseWorldAge() < 0.05f)
	{
		CourseIndex = Delta > 0 ? 0 : ChaosImpactSolo::StagesPerWorld - 1;
	}
}

void AChaosImpactWorldMap::StepCourseWorld(const int32 Delta)
{
	for (int32 World = CourseWorld + Delta; World >= 1 && World <= ChaosImpactSolo::WorldCount; World += Delta)
	{
		if (IsCourseWorldOpen(World))
		{
			CourseWorld = World;
			CourseWorldAt = FPlatformTime::Seconds();
			CourseWorldDirection = Delta > 0 ? 1 : -1;
			// (Its stage the player is on, else its first.)
			const int32 Here = GetCourseHere(World);
			CourseIndex = Here ? Here - ((World - 1) * ChaosImpactSolo::StagesPerWorld + 1) : 0;
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiTab);
			return;
		}
	}
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
}

void AChaosImpactWorldMap::PickCourse(const int32 Index)
{
	if (Index >= 0 && Index < ChaosImpactSolo::StagesPerWorld && Index != CourseIndex)
	{
		CourseIndex = Index;
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiMove);
	}
}

bool AChaosImpactWorldMap::ConfirmCourse()
{
	const int32 Stage = GetCourseStage();
	AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!bCourse || !PC || !Progress || !IsCourseStageOpen(Stage))
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("World map %d: course select to stage %d (world %d)"), MapIndex, Stage, CourseWorld);
	if (CourseWorld == MapIndex)
	{
		CloseCourseSelect();
		if (Stage != FocusedNode)
		{
			WarpToNode(Stage);
		}
		return true;
	}
	// Another world: its map, through the loading screen, the player on the stage.
	bCourse = false;
	bLeaving = true;
	Progress->LastNode = Stage;
	Progress->Save();
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MapEnter);
	PC->OpenSoloWorldMap(CourseWorld, Stage, true);
	return true;
}

void AChaosImpactWorldMap::UpdateCourseInput(AChaosImpactPlayerController* PC)
{
	const double Now = FPlatformTime::Seconds();
	const auto Pressed = [PC](std::initializer_list<FKey> Keys)
	{
		for (const FKey& Key : Keys)
		{
			if (PC->WasInputKeyJustPressed(Key))
			{
				return true;
			}
		}
		return false;
	};
	if (Now < CourseRepeatAt - 0.2)
	{
		return;
	}
	// Back: B, Tab, the View / Select button, Backspace, the right mouse button (Esc: the pause button closes it, the
	// player controller's TogglePauseMenu).
	// (The pad's decide and back as the player has them: on a Switch the right button decides when set so.)
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(PC);
	const FKey PadConfirm = ChaosImpactHints::ConfirmKey(ChaosImpactHints::IsPad(Device) ? Device : EChaosImpactDevice::Xbox);
	const FKey PadBack = ChaosImpactHints::BackKey(ChaosImpactHints::IsPad(Device) ? Device : EChaosImpactDevice::Xbox);
	if (Pressed({PadBack, EKeys::Tab, EKeys::Gamepad_Special_Left, EKeys::BackSpace, EKeys::RightMouseButton, EKeys::Android_Back}))
	{
		CloseCourseSelect();
		return;
	}
	if (Pressed({PadConfirm, EKeys::Enter, EKeys::SpaceBar}))
	{
		ConfirmCourse();
		return;
	}
	// The mouse wheel steps through the stages too.
	if (Pressed({EKeys::MouseScrollDown}))
	{
		StepCourse(1);
		return;
	}
	if (Pressed({EKeys::MouseScrollUp}))
	{
		StepCourse(-1);
		return;
	}
	if (Pressed({EKeys::Q, EKeys::Gamepad_LeftShoulder, EKeys::PageUp, EKeys::Gamepad_LeftTrigger}))
	{
		StepCourseWorld(-1);
		return;
	}
	if (Pressed({EKeys::E, EKeys::Gamepad_RightShoulder, EKeys::PageDown, EKeys::Gamepad_RightTrigger}))
	{
		StepCourseWorld(1);
		return;
	}
	if (Pressed({EKeys::A, EKeys::Left, EKeys::Gamepad_DPad_Left}))
	{
		StepCourse(-1);
		return;
	}
	if (Pressed({EKeys::D, EKeys::Right, EKeys::Gamepad_DPad_Right}))
	{
		StepCourse(1);
		return;
	}
	// The stick: a step as it is pushed, then again every so often while held.
	const float StickX = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
	const int32 Stick = StickX > 0.6f ? 1 : StickX < -0.6f ? -1 : 0;
	if (Stick == 0)
	{
		CourseStickHeld = 0;
	}
	else if (Stick != CourseStickHeld || Now >= CourseRepeatAt)
	{
		CourseRepeatAt = Now + (Stick != CourseStickHeld ? 0.4 : 0.16);
		CourseStickHeld = Stick;
		StepCourse(Stick);
		return;
	}
	// The mouse, or a finger: a card picks it (the picked one goes there), the arrows change the world, back closes.
	bool bPoint = false;
	FVector2D Point = FVector2D::ZeroVector;
	float TouchX = 0.0f, TouchY = 0.0f;
	bool bFinger = false;
	PC->GetInputTouchState(ETouchIndex::Touch1, TouchX, TouchY, bFinger);
	if (PC->WasInputKeyJustPressed(EKeys::TouchKeys[ETouchIndex::Touch1]) || (bFinger && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton)))
	{
		bPoint = true;
		Point = FVector2D(TouchX, TouchY);
	}
	else if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && PC->GetMousePosition(TouchX, TouchY))
	{
		bPoint = true;
		Point = FVector2D(TouchX, TouchY);
	}
	const float DpiScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.01f);
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	const FVector2D Size(SizeX / DpiScale, SizeY / DpiScale);
	if (!bPoint)
	{
		// The mouse moved over a card: that one is picked (as a pointer does in the menus).
		float MouseX = 0.0f, MouseY = 0.0f;
		if (!bFinger && !UChaosImpactMenuWidget::IsPhoneBuild() && PC->GetMousePosition(MouseX, MouseY))
		{
			const FVector2D Mouse(MouseX, MouseY);
			if (!CourseMouse.Equals(Mouse, 2.0))
			{
				const bool bFirst = CourseMouse.X < -1.0;
				CourseMouse = Mouse;
				for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld && !bFirst; ++I)
				{
					if (UChaosImpactWorldMapWidget::CourseCardRect(Size, I).IsInside(Mouse / DpiScale))
					{
						PickCourse(I);
					}
				}
			}
		}
		return;
	}
	const FVector2D Local = Point / DpiScale;
	if (UChaosImpactWorldMapWidget::CourseBackRect(Size).IsInside(Local))
	{
		CloseCourseSelect();
		return;
	}
	for (const int32 Direction : {-1, 1})
	{
		if (UChaosImpactWorldMapWidget::CourseArrowRect(Size, Direction).IsInside(Local))
		{
			StepCourseWorld(Direction);
			return;
		}
	}
	for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld; ++I)
	{
		if (UChaosImpactWorldMapWidget::CourseCardRect(Size, I).IsInside(Local))
		{
			if (I == CourseIndex)
			{
				ConfirmCourse();
			}
			else
			{
				PickCourse(I);
			}
			return;
		}
	}
}

// =====================================================================================================================
// The file's difficulty, picked from cards (2026-11-22).

float AChaosImpactWorldMap::GetDifficultyPickAge() const
{
	return DifficultyPickAt < 0.0 ? 0.0f : static_cast<float>(FPlatformTime::Seconds() - DifficultyPickAt);
}

void AChaosImpactWorldMap::OpenDifficultyPick()
{
	if (!Progress)
	{
		return;
	}
	CloseCourseSelect();
	SetOverview(false);
	bDifficultyPick = true;
	// (2026-11-26, the user: カオス is for the second time through.) It is chosen only when a new file is made (once the game
	// has been cleared); a file never changes to it on the way, and a カオス file never changes away from it.
	bDifficultyFixed = Progress->Difficulty == ChaosImpactSolo::DifficultyExtreme;
	bDifficultyExtremeOpen = bDifficultyFixed;
	DifficultyPick = FMath::Clamp(Progress->Difficulty, 0, bDifficultyExtremeOpen ? 3 : 2);
	DifficultyPickAt = FPlatformTime::Seconds();
	CourseRepeatAt = DifficultyPickAt + 0.25;
	CourseMouse = FVector2D(-10.0, -10.0);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiOpen);
}

void AChaosImpactWorldMap::CloseDifficultyPick()
{
	if (!bDifficultyPick)
	{
		return;
	}
	bDifficultyPick = false;
	bConfirmHeld = true;
	bClickHeld = true;
	DashArrivedAt = FPlatformTime::Seconds() + 0.25;
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiBack);
}

void AChaosImpactWorldMap::PickDifficulty(const int32 Mode)
{
	const int32 Last = bDifficultyExtremeOpen ? ChaosImpactSolo::DifficultyExtreme : ChaosImpactSolo::DifficultyHard;
	if (Mode < 0 || Mode > ChaosImpactSolo::DifficultyExtreme)
	{
		return;
	}
	if (Mode > Last || (bDifficultyFixed && Mode != ChaosImpactSolo::DifficultyExtreme))
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		return;
	}
	if (Mode != DifficultyPick)
	{
		DifficultyPick = Mode;
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiMove);
	}
}

void AChaosImpactWorldMap::ConfirmDifficulty()
{
	if (!bDifficultyPick || !Progress)
	{
		return;
	}
	// (The map keeps its own copy of the file and saves it later on: the choice goes into that very copy, so it is not
	// put back by a later save. That was why a change sometimes did not take.)
	Progress->Difficulty = DifficultyPick;
	Progress->Save();
	UE_LOG(LogTemp, Display, TEXT("World map: difficulty now %s"), ChaosImpactSolo::GetDifficultyName(DifficultyPick));
	bDifficultyPick = false;
	bConfirmHeld = true;
	bClickHeld = true;
	DashArrivedAt = FPlatformTime::Seconds() + 0.25;
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiValue);
}

void AChaosImpactWorldMap::UpdateDifficultyInput(AChaosImpactPlayerController* PC)
{
	const double Now = FPlatformTime::Seconds();
	if (Now < CourseRepeatAt - 0.2)
	{
		return;
	}
	const auto Pressed = [PC](std::initializer_list<FKey> Keys)
	{
		for (const FKey& Key : Keys)
		{
			if (PC->WasInputKeyJustPressed(Key))
			{
				return true;
			}
		}
		return false;
	};
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(PC);
	const EChaosImpactDevice Pad = ChaosImpactHints::IsPad(Device) ? Device : EChaosImpactDevice::Xbox;
	if (Pressed({ChaosImpactHints::BackKey(Pad), EKeys::BackSpace, EKeys::RightMouseButton, EKeys::Android_Back}))
	{
		CloseDifficultyPick();
		return;
	}
	if (Pressed({ChaosImpactHints::ConfirmKey(Pad), EKeys::Enter, EKeys::SpaceBar}))
	{
		ConfirmDifficulty();
		return;
	}
	const int32 Last = bDifficultyExtremeOpen ? 3 : 2;
	if (Pressed({EKeys::A, EKeys::Left, EKeys::Gamepad_DPad_Left}))
	{
		PickDifficulty(FMath::Max(DifficultyPick - 1, 0));
		return;
	}
	if (Pressed({EKeys::D, EKeys::Right, EKeys::Gamepad_DPad_Right}))
	{
		PickDifficulty(FMath::Min(DifficultyPick + 1, Last));
		return;
	}
	const float StickX = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
	const int32 Stick = StickX > 0.6f ? 1 : StickX < -0.6f ? -1 : 0;
	if (Stick == 0)
	{
		CourseStickHeld = 0;
	}
	else if (Stick != CourseStickHeld || Now >= CourseRepeatAt)
	{
		CourseRepeatAt = Now + (Stick != CourseStickHeld ? 0.4 : 0.2);
		CourseStickHeld = Stick;
		PickDifficulty(FMath::Clamp(DifficultyPick + Stick, 0, Last));
		return;
	}
	// The mouse or a finger: over a card picks it, a press on the picked one makes it the file's.
	const float DpiScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.01f);
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	const FVector2D Size(SizeX / DpiScale, SizeY / DpiScale);
	float X = 0.0f, Y = 0.0f;
	bool bFinger = false;
	PC->GetInputTouchState(ETouchIndex::Touch1, X, Y, bFinger);
	bool bPress = false;
	FVector2D Point;
	if (PC->WasInputKeyJustPressed(EKeys::TouchKeys[ETouchIndex::Touch1]))
	{
		bPress = true;
		Point = FVector2D(X, Y);
	}
	else if (PC->GetMousePosition(X, Y))
	{
		Point = FVector2D(X, Y);
		bPress = PC->WasInputKeyJustPressed(EKeys::LeftMouseButton);
		if (!bPress && !CourseMouse.Equals(Point, 2.0))
		{
			const bool bFirst = CourseMouse.X < -1.0;
			CourseMouse = Point;
			for (int32 Mode = 0; Mode <= Last && !bFirst; ++Mode)
			{
				if (UChaosImpactWorldMapWidget::DifficultyCardRect(Size, Mode).IsInside(Point / DpiScale))
				{
					PickDifficulty(Mode);
				}
			}
			return;
		}
	}
	if (!bPress)
	{
		return;
	}
	if (UChaosImpactWorldMapWidget::CourseBackRect(Size).IsInside(Point / DpiScale))
	{
		CloseDifficultyPick();
		return;
	}
	for (int32 Mode = 0; Mode < 4; ++Mode)
	{
		if (UChaosImpactWorldMapWidget::DifficultyCardRect(Size, Mode).IsInside(Point / DpiScale))
		{
			if (Mode == DifficultyPick)
			{
				ConfirmDifficulty();
			}
			else
			{
				PickDifficulty(Mode);
			}
			return;
		}
	}
}
