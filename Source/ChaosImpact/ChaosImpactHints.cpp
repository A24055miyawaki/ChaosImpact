#include "ChaosImpactHints.h"

#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPhonePad.h"
#include "ChaosImpactScreen.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Widgets/Input/SVirtualJoystick.h"
#include "InputCoreTypes.h"

namespace
{
	using EDevice = EChaosImpactDevice;

	/** The machine's last press. */
	EDevice LastDevice = EDevice::KeyboardMouse;
	bool bTracking = false;
	/** スマホコントローラー: the last press came from a phone. */
	bool bLastFromPhone = false;

	/** Watches every press before the game and the menus see it (which device it came from). */
	class FHintInputWatcher final : public IInputProcessor
	{
	public:
		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}

		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			Note(InKeyEvent.GetKey(), InKeyEvent.GetInputDeviceId().GetId());
			return false;
		}

		virtual bool HandleAnalogInputEvent(FSlateApplication& SlateApp, const FAnalogInputEvent& InAnalogInputEvent) override
		{
			// (A stick pushed well over, not one resting a little off centre.)
			if (InAnalogInputEvent.GetKey().IsGamepadKey() && FMath::Abs(InAnalogInputEvent.GetAnalogValue()) > 0.5f)
			{
				Note(InAnalogInputEvent.GetKey(), InAnalogInputEvent.GetInputDeviceId().GetId());
			}
			return false;
		}

		virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			if (!MouseEvent.IsTouchEvent())
			{
				LastDevice = EDevice::KeyboardMouse;
				bLastFromPhone = false;
			}
			return false;
		}

		virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			// (Moved on purpose, not nudged.)
			if (!MouseEvent.IsTouchEvent() && MouseEvent.GetCursorDelta().Size() > 4.0f)
			{
				LastDevice = EDevice::KeyboardMouse;
				bLastFromPhone = false;
			}
			return false;
		}

		virtual const TCHAR* GetDebugName() const override { return TEXT("ChaosImpactHintInputWatcher"); }

	private:
		static void Note(const FKey& Key, const int32 InputDeviceId)
		{
			LastDevice = Key.IsGamepadKey() ? ChaosImpactSettings::DetectPadDeviceForInput(InputDeviceId) : EDevice::KeyboardMouse;
			bLastFromPhone = Key.IsGamepadKey() && UChaosImpactPhonePadSubsystem::IsPhoneInputDevice(InputDeviceId);
		}
	};

	EDevice FromChoice(const EChaosImpactPadChoice Choice, const EDevice Detected)
	{
		switch (Choice)
		{
		case EChaosImpactPadChoice::Xbox: return EDevice::Xbox;
		case EChaosImpactPadChoice::PlayStation: return EDevice::PlayStation;
		case EChaosImpactPadChoice::Switch: return EDevice::Switch;
		default: return Detected;
		}
	}

	/** What a template name means on a controller (and what the keyboard shows when the template gives nothing). */
	bool PadKeyFor(const FString& Name, FKey& OutKey)
	{
		static const TMap<FString, FKey> Keys = {
			{TEXT("A"), EKeys::Gamepad_FaceButton_Bottom}, {TEXT("B"), EKeys::Gamepad_FaceButton_Right},
			{TEXT("X"), EKeys::Gamepad_FaceButton_Left}, {TEXT("Y"), EKeys::Gamepad_FaceButton_Top},
			{TEXT("LB"), EKeys::Gamepad_LeftShoulder}, {TEXT("RB"), EKeys::Gamepad_RightShoulder},
			{TEXT("LT"), EKeys::Gamepad_LeftTrigger}, {TEXT("RT"), EKeys::Gamepad_RightTrigger},
			{TEXT("L3"), EKeys::Gamepad_LeftThumbstick}, {TEXT("R3"), EKeys::Gamepad_RightThumbstick},
			{TEXT("Start"), EKeys::Gamepad_Special_Right}, {TEXT("Select"), EKeys::Gamepad_Special_Left},
			{TEXT("Up"), EKeys::Gamepad_DPad_Up}, {TEXT("Down"), EKeys::Gamepad_DPad_Down},
			{TEXT("Left"), EKeys::Gamepad_DPad_Left}, {TEXT("Right"), EKeys::Gamepad_DPad_Right},
		};
		if (const FKey* Found = Keys.Find(Name))
		{
			OutKey = *Found;
			return true;
		}
		return false;
	}

	FString KeyboardDefault(const FString& Name)
	{
		static const TMap<FString, FString> Defaults = {
			{TEXT("Confirm"), TEXT("Enter")}, {TEXT("Back"), TEXT("Esc")}, {TEXT("DPad"), TEXT("矢印キー")},
			{TEXT("LStick"), TEXT("WASD")}, {TEXT("RStick"), TEXT("マウス")}, {TEXT("Start"), TEXT("Esc")},
			{TEXT("Up"), TEXT("↑")}, {TEXT("Down"), TEXT("↓")}, {TEXT("Left"), TEXT("←")}, {TEXT("Right"), TEXT("→")},
		};
		const FString* Found = Defaults.Find(Name);
		return Found ? *Found : FString();
	}

	/** スマホコントローラー: the hint being written is for a phone (1: in a menu, 2: playing), 0: not. */
	int32 GPhoneHints = 0;

	/** A phone's button by a template's name: as its own buttons are labelled (in play: what they do). */
	FString PhoneName(const FString& Name, const bool bPlay)
	{
		const auto Is = [&Name](const TCHAR* Token) { return Name.Equals(Token, ESearchCase::IgnoreCase); };
		if (Is(TEXT("Confirm"))) { return TEXT("［決定］"); }
		if (Is(TEXT("Back"))) { return TEXT("［もどる］"); }
		if (Is(TEXT("A"))) { return bPlay ? TEXT("［ジャンプ］") : TEXT("［決定］"); }
		if (Is(TEXT("B"))) { return bPlay ? TEXT("［ダッシュ］") : TEXT("［もどる］"); }
		if (Is(TEXT("X"))) { return bPlay ? TEXT("［投げる］") : TEXT("［X］"); }
		if (Is(TEXT("Y"))) { return bPlay ? TEXT("［タックル］") : TEXT("［Y］"); }
		if (Is(TEXT("LB"))) { return bPlay ? TEXT("［入れ替え］") : TEXT("［L］"); }
		if (Is(TEXT("RB"))) { return bPlay ? TEXT("［ダッシュ］") : TEXT("［R］"); }
		if (Is(TEXT("LT"))) { return TEXT("［やめる］"); }
		if (Is(TEXT("RT"))) { return TEXT("［投げる］"); }
		if (Is(TEXT("Start"))) { return TEXT("［ポーズ］"); }
		if (Is(TEXT("Select"))) { return TEXT("［メニュー］"); }
		if (Is(TEXT("R3"))) { return TEXT("［全体マップ］"); }
		if (Is(TEXT("L3"))) { return TEXT("［ルール］"); }
		if (Is(TEXT("DPad"))) { return TEXT("［十字キー］"); }
		if (Is(TEXT("Up"))) { return TEXT("［十字キー▲］"); }
		if (Is(TEXT("Down"))) { return TEXT("［十字キー▼］"); }
		if (Is(TEXT("Left"))) { return TEXT("［十字キー◀］"); }
		if (Is(TEXT("Right"))) { return bPlay ? TEXT("［合体］") : TEXT("［十字キー▶］"); }
		if (Is(TEXT("LStick"))) { return TEXT("［スティック］"); }
		if (Is(TEXT("RStick"))) { return TEXT("［向き］"); }
		return FString::Printf(TEXT("［%s］"), *Name);
	}

	/** One player alone, a pad's hint, and the phone the last thing pressed: written in the phone's own names. */
	bool UsePhoneNames(const EDevice Device)
	{
		return bLastFromPhone && Device != EDevice::KeyboardMouse && UChaosImpactPhonePadSubsystem::IsSoleLocalPlayer();
	}

	/** A pad button by its key, in the phone's names. */
	FString PhoneKeyName(const FKey& Key)
	{
		const TCHAR* Name = Key == EKeys::Gamepad_FaceButton_Bottom ? TEXT("A") : Key == EKeys::Gamepad_FaceButton_Right ? TEXT("B")
			: Key == EKeys::Gamepad_FaceButton_Left ? TEXT("X") : Key == EKeys::Gamepad_FaceButton_Top ? TEXT("Y")
			: Key == EKeys::Gamepad_LeftShoulder ? TEXT("LB") : Key == EKeys::Gamepad_RightShoulder ? TEXT("RB")
			: Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_LeftTriggerAxis ? TEXT("LT")
			: Key == EKeys::Gamepad_RightTrigger || Key == EKeys::Gamepad_RightTriggerAxis ? TEXT("RT")
			: Key == EKeys::Gamepad_Special_Right ? TEXT("Start") : Key == EKeys::Gamepad_Special_Left ? TEXT("Select")
			: Key == EKeys::Gamepad_LeftThumbstick ? TEXT("L3") : Key == EKeys::Gamepad_RightThumbstick ? TEXT("R3")
			: Key == EKeys::Gamepad_DPad_Up ? TEXT("Up") : Key == EKeys::Gamepad_DPad_Down ? TEXT("Down")
			: Key == EKeys::Gamepad_DPad_Left ? TEXT("Left") : Key == EKeys::Gamepad_DPad_Right ? TEXT("Right") : nullptr;
		return Name ? PhoneName(Name, UChaosImpactPhonePadSubsystem::IsLastPhonePlaying()) : FString();
	}

	FString PadName(const FString& Name, const EDevice Device)
	{
		if (GPhoneHints != 0)
		{
			return PhoneName(Name, GPhoneHints == 2);
		}
		if (UsePhoneNames(Device))
		{
			return PhoneName(Name, UChaosImpactPhonePadSubsystem::IsLastPhonePlaying());
		}
		if (Name == TEXT("Confirm"))
		{
			return ChaosImpactHints::Confirm(Device);
		}
		if (Name == TEXT("Back"))
		{
			return ChaosImpactHints::Back(Device);
		}
		if (Name == TEXT("DPad"))
		{
			return Device == EDevice::PlayStation ? TEXT("方向キー") : Device == EDevice::Switch ? TEXT("十字ボタン") : TEXT("十字キー");
		}
		if (Name == TEXT("LStick"))
		{
			return TEXT("左スティック");
		}
		if (Name == TEXT("RStick"))
		{
			return TEXT("右スティック");
		}
		FKey Key;
		if (PadKeyFor(Name, Key))
		{
			return ChaosImpactSettings::GetKeyName(Key, Device);
		}
		// (Not a button: written as it is.)
		return Name;
	}

	/** Index of the brace closing the one at Open (nested braces skipped), INDEX_NONE when there is none. */
	int32 FindClose(const FString& Text, const int32 Open)
	{
		int32 Depth = 0;
		for (int32 Index = Open; Index < Text.Len(); ++Index)
		{
			if (Text[Index] == TEXT('{'))
			{
				++Depth;
			}
			else if (Text[Index] == TEXT('}') && --Depth == 0)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}
}

void ChaosImpactHints::StartTracking()
{
	if (bTracking || !FSlateApplication::IsInitialized())
	{
		return;
	}
	bTracking = true;
	// Ahead of the game's own (the menus answer and keep their keys in theirs): it only watches, and must see every press,
	// or a controller working a menu was still taken for the mouse (and a cursor sitting still took the choice back).
	FSlateApplication::Get().RegisterInputPreProcessor(MakeShared<FHintInputWatcher>(), EInputPreProcessorType::PreGame);
}

void ChaosImpactHints::SetLastDeviceForTests(const EChaosImpactDevice Device)
{
	LastDevice = Device;
}

EChaosImpactDevice ChaosImpactHints::GetLastDevice()
{
	StartTracking();
	return LastDevice;
}

EChaosImpactDevice ChaosImpactHints::GetDevice(const APlayerController* Player)
{
	StartTracking();
	const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(Player);
	if (!Controller)
	{
		return LastDevice;
	}
	if (Controller->IsPhoneSolo())
	{
		// スマホ版: the touch screen, whatever else the phone reports.
		return EDevice::KeyboardMouse;
	}
	if (!Controller->FollowsLastDevice())
	{
		// Several on one machine: each their own device.
		return ChaosImpactSettings::GetPlayerDevice(Player);
	}
	if (LastDevice == EDevice::KeyboardMouse)
	{
		return EDevice::KeyboardMouse;
	}
	return FromChoice(ChaosImpactSettings::GetProfile(ChaosImpactSettings::GetPlayerProfile(Player)).Pad, LastDevice);
}

FKey ChaosImpactHints::ConfirmKey(const EChaosImpactDevice Device)
{
	if (Device == EDevice::KeyboardMouse)
	{
		return EKeys::Enter;
	}
	return Device == EDevice::Switch && ChaosImpactSettings::IsSwitchConfirmRight() ? EKeys::Gamepad_FaceButton_Right
		: EKeys::Gamepad_FaceButton_Bottom;
}

FKey ChaosImpactHints::BackKey(const EChaosImpactDevice Device)
{
	if (Device == EDevice::KeyboardMouse)
	{
		return EKeys::Escape;
	}
	return ConfirmKey(Device) == EKeys::Gamepad_FaceButton_Right ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Gamepad_FaceButton_Right;
}

FString ChaosImpactHints::Confirm(const EChaosImpactDevice Device)
{
	if (UsePhoneNames(Device))
	{
		return TEXT("［決定］");
	}
	return Device == EDevice::KeyboardMouse ? FString(TEXT("Enter")) : ChaosImpactSettings::GetKeyName(ConfirmKey(Device), Device);
}

FString ChaosImpactHints::Back(const EChaosImpactDevice Device)
{
	if (UsePhoneNames(Device))
	{
		return TEXT("［もどる］");
	}
	return Device == EDevice::KeyboardMouse ? FString(TEXT("Esc")) : ChaosImpactSettings::GetKeyName(BackKey(Device), Device);
}

FString ChaosImpactHints::Key(const EChaosImpactDevice Device, const FKey& PadKey, const FString& KeyboardText)
{
	if (UsePhoneNames(Device))
	{
		if (const FString Phone = PhoneKeyName(PadKey); !Phone.IsEmpty())
		{
			return Phone;
		}
	}
	return Device == EDevice::KeyboardMouse ? KeyboardText : ChaosImpactSettings::GetKeyName(PadKey, Device);
}

FString ChaosImpactHints::Text(const EChaosImpactDevice Device, const FString& Template)
{
	const bool bPad = IsPad(Device);
	// スマホ版 (no controller in use): neither the keys' nor the pad's lines; the screen is tapped (the menus' back button).
	static const bool bTouchScreen = SVirtualJoystick::ShouldDisplayTouchInterface() || FParse::Param(FCommandLine::Get(), TEXT("CITouch"));
	const bool bTouch = bTouchScreen && !bPad;
	FString Out;
	Out.Reserve(Template.Len() + 16);
	for (int32 Index = 0; Index < Template.Len(); ++Index)
	{
		if (Template[Index] != TEXT('{'))
		{
			Out.AppendChar(Template[Index]);
			continue;
		}
		const int32 Close = FindClose(Template, Index);
		if (Close == INDEX_NONE)
		{
			Out.Append(Template.Mid(Index));
			break;
		}
		const FString Inside = Template.Mid(Index + 1, Close - Index - 1);
		Index = Close;
		if (Inside.StartsWith(TEXT("touch:")))
		{
			// (スマホ版 by touch only: how a finger does it.)
			if (bTouch)
			{
				Out.Append(Inside.Mid(6));
			}
			continue;
		}
		if (Inside.StartsWith(TEXT("pad:")) || Inside.StartsWith(TEXT("kb:")))
		{
			const bool bForPad = Inside.StartsWith(TEXT("pad:"));
			if (bForPad == bPad && !bTouch)
			{
				Out.Append(Text(Device, Inside.Mid(bForPad ? 4 : 3)));
			}
			continue;
		}
		FString Name = Inside, Keyboard;
		const bool bGiven = Inside.Split(TEXT("|"), &Name, &Keyboard);
		Out.Append(bPad ? PadName(Name, Device) : bGiven ? Keyboard : KeyboardDefault(Name));
	}
	return Out;
}

FString ChaosImpactHints::Text(const APlayerController* Player, const FString& Template)
{
	// スマホコントローラー: a phone player's hints in the phone's own button names.
	if (const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(Player);
		Controller && UChaosImpactPhonePadSubsystem::IsPhoneController(Controller))
	{
		const int32 Was = GPhoneHints;
		GPhoneHints = Controller->GetCurrentScreen() == EChaosImpactScreen::Playing ? 2 : 1;
		const FString Out = Text(EChaosImpactDevice::Xbox, Template);
		GPhoneHints = Was;
		return Out;
	}
	return Text(GetDevice(Player), Template);
}
