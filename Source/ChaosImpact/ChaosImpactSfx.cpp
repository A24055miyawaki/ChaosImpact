#include "ChaosImpactSfx.h"

#include "ChaosImpact.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPhonePad.h"
#include "Components/AudioComponent.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	/** How far a sound carries. */
	enum class ESfxReach : uint8 { Screen, Near, Mid, Far };

	struct FSfxSpec
	{
		/** SFX_<Name>_NN. */
		const TCHAR* Name;
		uint8 Variants;
		float Volume;
		/** Each play's pitch is 1 +- this, so repeats do not sound copied. */
		float PitchJitter;
		ESfxReach Reach;
		/** It does not start again within this (seconds): no stacking when many happen at once. */
		float MinInterval;
	};

	// In the order of EChaosImpactSfx. Volumes balance on top of the levels the sounds were made at.
	constexpr FSfxSpec Specs[] =
	{
		{TEXT("UI_Move"), 3, 0.9f, 0.03f, ESfxReach::Screen, 0.03f},
		{TEXT("UI_Confirm"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.05f},
		{TEXT("UI_Back"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.05f},
		{TEXT("UI_Deny"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.12f},
		{TEXT("UI_Tab"), 1, 1.0f, 0.03f, ESfxReach::Screen, 0.05f},
		{TEXT("UI_Value"), 2, 0.9f, 0.02f, ESfxReach::Screen, 0.03f},
		{TEXT("UI_Open"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.1f},
		{TEXT("UI_Type"), 3, 0.9f, 0.04f, ESfxReach::Screen, 0.02f},
		{TEXT("UI_Erase"), 1, 0.9f, 0.03f, ESfxReach::Screen, 0.03f},
		{TEXT("UI_Start"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("UI_Select"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.1f},
		{TEXT("UI_Ready"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.1f},
		{TEXT("UI_Reveal"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Match_Tick"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Match_Go"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Match_Ready"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Match_Starting"), 1, 0.9f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Match_Minute"), 1, 0.9f, 0.0f, ESfxReach::Screen, 2.0f},
		{TEXT("Match_Finish"), 1, 1.0f, 0.0f, ESfxReach::Screen, 2.0f},
		{TEXT("Match_Cheer"), 1, 0.8f, 0.0f, ESfxReach::Screen, 2.0f},
		{TEXT("Match_Confetti"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Match_KO"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.2f},
		{TEXT("Char_Jump"), 2, 0.9f, 0.04f, ESfxReach::Near, 0.05f},
		{TEXT("Char_Land"), 3, 0.9f, 0.04f, ESfxReach::Near, 0.06f},
		{TEXT("Char_Dash"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.04f},
		{TEXT("Char_Pickup"), 2, 1.0f, 0.04f, ESfxReach::Near, 0.03f},
		{TEXT("Char_Throw"), 3, 1.0f, 0.04f, ESfxReach::Mid, 0.03f},
		{TEXT("Char_ThrowHeavy"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.05f},
		{TEXT("Char_ChargeReady"), 1, 0.8f, 0.0f, ESfxReach::Screen, 0.1f},
		{TEXT("Char_Hit"), 3, 1.0f, 0.04f, ESfxReach::Mid, 0.03f},
		{TEXT("Char_KO"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Char_Respawn"), 1, 0.9f, 0.0f, ESfxReach::Mid, 0.05f},
		{TEXT("Char_Freeze"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.05f},
		{TEXT("Char_IceShatter"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Char_Swap"), 1, 0.9f, 0.04f, ESfxReach::Near, 0.05f},
		{TEXT("Ball_Bounce"), 3, 0.9f, 0.06f, ESfxReach::Near, 0.04f},
		{TEXT("Ball_Hit"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.03f},
		{TEXT("Fire_Throw"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Fire_Loop"), 1, 0.8f, 0.05f, ESfxReach::Near, 0.0f},
		{TEXT("Fire_Explode"), 1, 1.0f, 0.04f, ESfxReach::Far, 0.05f},
		{TEXT("Fire_Sizzle"), 1, 0.8f, 0.06f, ESfxReach::Near, 0.15f},
		{TEXT("Ice_Burst"), 1, 1.0f, 0.04f, ESfxReach::Far, 0.05f},
		{TEXT("Thunder_Loop"), 1, 0.7f, 0.04f, ESfxReach::Near, 0.0f},
		{TEXT("Thunder_Bounce"), 2, 0.9f, 0.05f, ESfxReach::Mid, 0.04f},
		{TEXT("Thunder_Burst"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Thunder_Shock"), 2, 0.9f, 0.05f, ESfxReach::Mid, 0.08f},
		{TEXT("Black_Open"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.05f},
		{TEXT("Black_Close"), 1, 0.9f, 0.02f, ESfxReach::Mid, 0.05f},
		{TEXT("Wind_Tornado"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Wind_Loop"), 1, 0.8f, 0.04f, ESfxReach::Mid, 0.0f},
		{TEXT("Wind_Gust"), 2, 0.9f, 0.05f, ESfxReach::Mid, 0.08f},
		{TEXT("Smoke_Poof"), 1, 1.0f, 0.04f, ESfxReach::Far, 0.05f},
		{TEXT("Beam_Fire"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Beam_Strike"), 1, 1.0f, 0.05f, ESfxReach::Mid, 0.05f},
		{TEXT("Snow_Burst"), 2, 1.0f, 0.05f, ESfxReach::Mid, 0.05f},
		{TEXT("Nova_Charge"), 1, 0.9f, 0.0f, ESfxReach::Mid, 0.0f},
		{TEXT("Nova_Throw"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.05f},
		{TEXT("Nova_Blast"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.1f},
		{TEXT("Simae_Flock"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.1f},
		{TEXT("Simae_Peck"), 2, 0.9f, 0.08f, ESfxReach::Near, 0.05f},
		{TEXT("Drive_Loop"), 1, 0.7f, 0.0f, ESfxReach::Mid, 0.0f},
		{TEXT("Drive_Burst"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Stage_Warp"), 1, 0.9f, 0.03f, ESfxReach::Mid, 0.1f},
		{TEXT("Stage_BallSpawn"), 1, 0.8f, 0.06f, ESfxReach::Near, 0.08f},
		{TEXT("Stage_TargetHit"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.04f},
		{TEXT("Solo_DoorClose"), 1, 1.0f, 0.0f, ESfxReach::Far, 0.3f},
		{TEXT("Solo_DoorOpen"), 1, 1.0f, 0.0f, ESfxReach::Far, 0.3f},
		{TEXT("Solo_Boss"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Solo_Clear"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Mini_Tap"), 2, 0.9f, 0.05f, ESfxReach::Screen, 0.04f},
		{TEXT("Mini_Score"), 1, 0.9f, 0.04f, ESfxReach::Screen, 0.05f},
		{TEXT("Mini_Big"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.15f},
		{TEXT("Mini_Miss"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Swap_Warp"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.05f},
		{TEXT("Barrier_Up"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.05f},
		{TEXT("Barrier_Break"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Barrier_Fade"), 1, 0.9f, 0.03f, ESfxReach::Near, 0.05f},
		{TEXT("Mine_Set"), 1, 1.0f, 0.04f, ESfxReach::Near, 0.05f},
		{TEXT("Mine_Arm"), 1, 0.9f, 0.0f, ESfxReach::Near, 0.05f},
		{TEXT("Mine_Alarm"), 1, 1.0f, 0.0f, ESfxReach::Mid, 0.05f},
		{TEXT("Mine_Blast"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Hook_Fire"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Anchor_Fire"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Hook_Catch"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Hook_Grab"), 2, 1.0f, 0.04f, ESfxReach::Near, 0.04f},
		{TEXT("Hook_Clank"), 1, 1.0f, 0.06f, ESfxReach::Near, 0.05f},
		{TEXT("Anchor_Stick"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Anchor_Zip"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.1f},
		{TEXT("Anchor_Ram"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Tackle_Start"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Tackle_Hit"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.03f},
		{TEXT("Char_Thud"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.03f},
		{TEXT("Char_Whoosh"), 2, 1.0f, 0.04f, ESfxReach::Near, 0.03f},
		{TEXT("Char_Revive"), 1, 1.0f, 0.0f, ESfxReach::Mid, 0.1f},
		{TEXT("Form_Curl"), 1, 1.0f, 0.04f, ESfxReach::Near, 0.05f},
		{TEXT("Form_Uncurl"), 1, 1.0f, 0.04f, ESfxReach::Near, 0.05f},
		{TEXT("Snow_Crush"), 2, 1.0f, 0.05f, ESfxReach::Mid, 0.05f},
		{TEXT("Ice_Thaw"), 1, 1.0f, 0.05f, ESfxReach::Near, 0.05f},
		{TEXT("Crash_Hit"), 2, 1.0f, 0.03f, ESfxReach::Far, 0.04f},
		{TEXT("Crash_Bump"), 1, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Ruby_Pick"), 2, 1.0f, 0.0f, ESfxReach::Near, 0.02f},
		{TEXT("Ruby_Big"), 1, 1.0f, 0.0f, ESfxReach::Near, 0.05f},
		{TEXT("Ruby_Land"), 2, 1.0f, 0.08f, ESfxReach::Near, 0.04f},
		{TEXT("Crown_Take"), 1, 1.0f, 0.0f, ESfxReach::Mid, 0.2f},
		{TEXT("Crown_Drop"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.1f},
		{TEXT("Nova_Part"), 1, 1.0f, 0.02f, ESfxReach::Mid, 0.05f},
		{TEXT("Nova_Land"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.1f},
		{TEXT("Nova_Break"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.1f},
		{TEXT("Ball_Warn"), 1, 1.0f, 0.0f, ESfxReach::Near, 0.1f},
		{TEXT("Stage_Charge"), 1, 1.0f, 0.0f, ESfxReach::Far, 0.3f},
		{TEXT("Stage_Gate"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.05f},
		{TEXT("Stage_Bounce"), 1, 1.0f, 0.05f, ESfxReach::Mid, 0.05f},
		{TEXT("Stage_Erupt"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Stage_Smite"), 1, 1.0f, 0.03f, ESfxReach::Far, 0.05f},
		{TEXT("Dojo_Ring"), 1, 1.0f, 0.0f, ESfxReach::Near, 0.05f},
		{TEXT("Chest_Open"), 1, 1.0f, 0.0f, ESfxReach::Mid, 0.2f},
		{TEXT("Coin_Pick"), 2, 1.0f, 0.02f, ESfxReach::Near, 0.02f},
		{TEXT("Duel_Opening"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Duel_ReelSpin"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Duel_ReelStop"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.05f},
		{TEXT("Duel_ReelDone"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Duel_Round"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Duel_Fight"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Duel_Sudden"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Duel_RoundOver"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Duel_Win"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Fusion_Join"), 1, 1.0f, 0.0f, ESfxReach::Near, 0.2f},
		{TEXT("Fusion_Split"), 1, 1.0f, 0.02f, ESfxReach::Near, 0.1f},
		{TEXT("Scene_Rumble"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Scene_Fall"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Scene_Land"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Scene_Roar"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Scene_Title"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Scene_Whoosh"), 1, 1.0f, 0.03f, ESfxReach::Screen, 0.1f},
		{TEXT("Scene_Flee"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Talk_Blip"), 2, 0.7f, 0.04f, ESfxReach::Screen, 0.0f},
		{TEXT("Talk_Next"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.05f},
		{TEXT("Scene_Glint"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Heal_Spot"), 1, 1.0f, 0.03f, ESfxReach::Mid, 0.1f},
		{TEXT("Heal_Gain"), 1, 1.0f, 0.02f, ESfxReach::Mid, 0.1f},
		{TEXT("Heal_Fade"), 1, 0.9f, 0.03f, ESfxReach::Near, 0.1f},
		{TEXT("Pres_Throw"), 2, 1.0f, 0.05f, ESfxReach::Far, 0.04f},
		{TEXT("Pres_Hatch"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.2f},
		{TEXT("Pres_BeamCharge"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.3f},
		{TEXT("Pres_BeamFire"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.3f},
		{TEXT("Pres_BeamEnd"), 1, 0.9f, 0.02f, ESfxReach::Far, 0.3f},
		{TEXT("Pres_CarTransform"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.3f},
		{TEXT("Pres_CarRev"), 1, 1.0f, 0.03f, ESfxReach::Screen, 0.3f},
		{TEXT("Pres_CarRush"), 1, 1.0f, 0.03f, ESfxReach::Screen, 0.3f},
		{TEXT("Pres_CarHorn"), 1, 0.9f, 0.02f, ESfxReach::Screen, 0.3f},
		{TEXT("Pres_NovaCharge"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.3f},
		{TEXT("Pres_NovaLaunch"), 2, 0.9f, 0.04f, ESfxReach::Far, 0.1f},
		{TEXT("Pres_NovaFall"), 1, 0.9f, 0.04f, ESfxReach::Far, 0.1f},
		{TEXT("Pres_NovaBlast"), 2, 1.0f, 0.04f, ESfxReach::Far, 0.1f},
		{TEXT("Pres_Stun"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.5f},
		{TEXT("Pres_PowerUp"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Hall_Door"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Hall_Step"), 2, 0.8f, 0.04f, ESfxReach::Screen, 0.15f},
		{TEXT("Hall_LightOff"), 1, 1.0f, 0.03f, ESfxReach::Screen, 0.15f},
		{TEXT("Hall_Stomp"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Hall_BallLight"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.1f},
		{TEXT("Hall_Rush"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Hero_SpecialCharge"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Hero_SpecialBlast"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Hall_StarFly"), 1, 0.9f, 0.03f, ESfxReach::Screen, 0.1f},
		{TEXT("Solo_Geyser"), 2, 1.0f, 0.04f, ESfxReach::Far, 0.1f},
		{TEXT("Solo_Beacon"), 1, 1.0f, 0.02f, ESfxReach::Screen, 0.2f},
		{TEXT("Solo_TrainBell"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Solo_TrainPass"), 1, 1.0f, 0.02f, ESfxReach::Screen, 0.3f},
		{TEXT("Pin_Strike"), 2, 1.0f, 0.04f, ESfxReach::Far, 0.05f},
		{TEXT("Pin_Fall"), 3, 0.9f, 0.06f, ESfxReach::Mid, 0.03f},
		{TEXT("Ring_Pass"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.05f},
		{TEXT("Bell_Ring"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Statue_Shatter"), 2, 1.0f, 0.04f, ESfxReach::Far, 0.05f},
		{TEXT("Lava_Freeze"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Lava_Crack"), 2, 0.9f, 0.05f, ESfxReach::Mid, 0.1f},
		{TEXT("Lava_Sink"), 1, 1.0f, 0.03f, ESfxReach::Screen, 0.2f},
		{TEXT("Ball_Reclaim"), 2, 0.9f, 0.04f, ESfxReach::Screen, 0.05f},
		{TEXT("Map_Dash"), 2, 0.8f, 0.04f, ESfxReach::Screen, 0.08f},
		{TEXT("Map_Enter"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("World_Enter"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("World_Clear"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Party_ZombieStart"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Party_ZombieInfect"), 2, 1.0f, 0.03f, ESfxReach::Far, 0.1f},
		{TEXT("Party_ZombieStun"), 2, 1.0f, 0.04f, ESfxReach::Mid, 0.1f},
		{TEXT("Party_LastHuman"), 1, 1.0f, 0.0f, ESfxReach::Screen, 1.0f},
		{TEXT("Party_BombNew"), 1, 1.0f, 0.02f, ESfxReach::Far, 0.2f},
		{TEXT("Party_BombTick"), 2, 0.8f, 0.0f, ESfxReach::Mid, 0.05f},
		{TEXT("Party_BombTickFast"), 2, 0.9f, 0.0f, ESfxReach::Mid, 0.05f},
		{TEXT("Party_BombPass"), 2, 1.0f, 0.03f, ESfxReach::Mid, 0.05f},
		{TEXT("Party_BombBurn"), 2, 0.9f, 0.04f, ESfxReach::Mid, 0.05f},
		{TEXT("Party_BombBlast"), 2, 1.0f, 0.03f, ESfxReach::Far, 0.1f},
		{TEXT("Solo_OneUp"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Solo_GameOver"), 1, 1.0f, 0.0f, ESfxReach::Screen, 2.0f},
		{TEXT("Solo_Combo"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.05f},
		{TEXT("Rec_Achievement"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.25f},
		{TEXT("Rec_MasteryUp"), 1, 0.95f, 0.0f, ESfxReach::Screen, 0.25f},
		{TEXT("Rec_Buy"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.2f},
		{TEXT("Title_Open"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Title_BallFly"), 1, 0.9f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Title_Impact"), 1, 1.0f, 0.0f, ESfxReach::Screen, 0.5f},
		{TEXT("Title_Prompt"), 1, 0.7f, 0.0f, ESfxReach::Screen, 0.3f},
		{TEXT("Tackle_Whiff"), 2, 0.85f, 0.04f, ESfxReach::Mid, 0.1f},
	};
	static_assert(UE_ARRAY_COUNT(Specs) == static_cast<int32>(EChaosImpactSfx::Count), "One entry per sound, in order");

	const FSfxSpec& SpecOf(const EChaosImpactSfx Sound)
	{
		return Specs[FMath::Clamp(static_cast<int32>(Sound), 0, static_cast<int32>(EChaosImpactSfx::Count) - 1)];
	}

	double LastPlayedAt[static_cast<int32>(EChaosImpactSfx::Count)] = {};
	int32 PlayCounts[static_cast<int32>(EChaosImpactSfx::Count)] = {};
	int32 LastVariant[static_cast<int32>(EChaosImpactSfx::Count)] = {};
	TWeakObjectPtr<USoundBase> Loaded[static_cast<int32>(EChaosImpactSfx::Count)][4];

	bool IsTracing()
	{
		static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("CISfxTrace"));
		return bTrace;
	}

	UWorld* ResolveWorld(const UObject* WorldContext)
	{
		UWorld* World = WorldContext && GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
		if (!World && GEngine && GEngine->GameViewport)
		{
			World = GEngine->GameViewport->GetWorld();
		}
		// (リプレイ: none while it races through to a moment it was moved to.)
		if (World && World->GetDemoNetDriver() && World->GetDemoNetDriver()->IsFastForwarding())
		{
			return nullptr;
		}
		return World && World->GetNetMode() != NM_DedicatedServer && !IsRunningCommandlet() ? World : nullptr;
	}

	/** Too soon after the last one (and otherwise counts this one), then a variant (not the same twice running). */
	USoundBase* Take(const EChaosImpactSfx Sound)
	{
		const int32 Index = static_cast<int32>(Sound);
		const FSfxSpec& Spec = SpecOf(Sound);
		const double Now = FPlatformTime::Seconds();
		if (Spec.MinInterval > 0.0f && Now - LastPlayedAt[Index] < Spec.MinInterval)
		{
			return nullptr;
		}
		int32 Variant = 0;
		if (Spec.Variants > 1)
		{
			Variant = FMath::RandRange(0, Spec.Variants - 2);
			Variant += Variant >= LastVariant[Index] ? 1 : 0;
		}
		USoundBase* Asset = Loaded[Index][Variant].Get();
		if (!Asset)
		{
			Asset = LoadObject<USoundBase>(nullptr, *ChaosImpactSfx::GetAssetPath(Sound, Variant));
			Loaded[Index][Variant] = Asset;
		}
		if (!Asset)
		{
			return nullptr;
		}
		LastPlayedAt[Index] = Now;
		LastVariant[Index] = Variant;
		++PlayCounts[Index];
		if (IsTracing())
		{
			UE_LOG(LogChaosImpact, Display, TEXT("SFX %s_%02d"), Spec.Name, Variant + 1);
		}
		return Asset;
	}

	float PitchFor(const EChaosImpactSfx Sound, const float Pitch)
	{
		const float Jitter = SpecOf(Sound).PitchJitter;
		return Pitch * (Jitter > 0.0f ? FMath::FRandRange(1.0f - Jitter, 1.0f + Jitter) : 1.0f);
	}

	/** One shared attenuation per reach: full volume up close, gone by the far edge. */
	USoundAttenuation* AttenuationFor(const ESfxReach Reach)
	{
		static USoundAttenuation* Made[4] = {};
		const int32 Index = static_cast<int32>(Reach);
		if (!Made[Index])
		{
			const float Falloff[] = {0.0f, 2400.0f, 3600.0f, 6500.0f};
			USoundAttenuation* Attenuation = NewObject<USoundAttenuation>(GetTransientPackage());
			Attenuation->AddToRoot();
			Attenuation->Attenuation.bAttenuate = true;
			Attenuation->Attenuation.bSpatialize = true;
			Attenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
			Attenuation->Attenuation.AttenuationShapeExtents = FVector(Falloff[Index] * 0.22f, 0.0f, 0.0f);
			Attenuation->Attenuation.FalloffDistance = Falloff[Index];
			// Never fully hard-panned: the camera sits well back from the action.
			Attenuation->Attenuation.NonSpatializedRadiusStart = 500.0f;
			Attenuation->Attenuation.NonSpatializedRadiusEnd = 150.0f;
			Made[Index] = Attenuation;
		}
		return Made[Index];
	}
}

void ChaosImpactSfx::Play2D(const UObject* WorldContext, const EChaosImpactSfx Sound, const float Volume, const float Pitch)
{
	UWorld* World = ResolveWorld(WorldContext);
	USoundBase* Asset = World ? Take(Sound) : nullptr;
	if (Asset)
	{
		UGameplayStatics::PlaySound2D(World, Asset, Volume * SpecOf(Sound).Volume, PitchFor(Sound, Pitch), 0.0f, nullptr, nullptr, true);
		// スマホコントローラー: every sound on the phones as well (those set to sound).
		UChaosImpactPhonePadSubsystem::ForwardSound(WorldContext, Asset->GetName(), Volume * SpecOf(Sound).Volume);
	}
	// メニュー中の振動: the menus' sounds tick the controller lightly too.
	if (Sound <= EChaosImpactSfx::UiReveal)
	{
		AChaosImpactPlayerController::PlayMenuRumble(WorldContext, Sound);
	}
}

void ChaosImpactSfx::PlayAt(const UObject* WorldContext, const EChaosImpactSfx Sound, const FVector& Location, const float Volume,
	const float Pitch)
{
	UWorld* World = ResolveWorld(WorldContext);
	USoundBase* Asset = World ? Take(Sound) : nullptr;
	if (!Asset)
	{
		return;
	}
	const FSfxSpec& Spec = SpecOf(Sound);
	if (Spec.Reach == ESfxReach::Screen)
	{
		UGameplayStatics::PlaySound2D(World, Asset, Volume * Spec.Volume, PitchFor(Sound, Pitch));
		UChaosImpactPhonePadSubsystem::ForwardSound(World, Asset->GetName(), Volume * Spec.Volume);
		return;
	}
	UGameplayStatics::PlaySoundAtLocation(World, Asset, Location, FRotator::ZeroRotator, Volume * Spec.Volume, PitchFor(Sound, Pitch),
		0.0f, AttenuationFor(Spec.Reach));
	// (On the phones: as loud as it is where that phone's player stands.)
	static const float Falloffs[] = {0.0f, 2400.0f, 3600.0f, 6500.0f};
	UChaosImpactPhonePadSubsystem::ForwardSound(World, Asset->GetName(), Volume * Spec.Volume, &Location, Falloffs[static_cast<int32>(Spec.Reach)]);
}

UAudioComponent* ChaosImpactSfx::PlayAttached(const EChaosImpactSfx Sound, USceneComponent* AttachTo, const float Volume,
	const float Pitch)
{
	if (!AttachTo || !ResolveWorld(AttachTo))
	{
		return nullptr;
	}
	USoundBase* Asset = Take(Sound);
	if (!Asset)
	{
		return nullptr;
	}
	const FSfxSpec& Spec = SpecOf(Sound);
	// (A held sound, as its start, on the phones.)
	{
		static const float Falloffs[] = {0.0f, 2400.0f, 3600.0f, 6500.0f};
		const FVector Where = AttachTo->GetComponentLocation();
		UChaosImpactPhonePadSubsystem::ForwardSound(AttachTo, Asset->GetName(), Volume * Spec.Volume, Spec.Reach == ESfxReach::Screen ? nullptr : &Where,
			Falloffs[static_cast<int32>(Spec.Reach)]);
	}
	return UGameplayStatics::SpawnSoundAttached(Asset, AttachTo, NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset,
		true, Volume * Spec.Volume, PitchFor(Sound, Pitch), 0.0f, Spec.Reach == ESfxReach::Screen ? nullptr : AttenuationFor(Spec.Reach),
		nullptr, true);
}

void ChaosImpactSfx::Stop(UAudioComponent* Playing, const float FadeSeconds)
{
	if (IsValid(Playing) && Playing->IsPlaying())
	{
		Playing->FadeOut(FadeSeconds, 0.0f);
	}
}

const TCHAR* ChaosImpactSfx::GetName(const EChaosImpactSfx Sound)
{
	return SpecOf(Sound).Name;
}

int32 ChaosImpactSfx::GetVariantCount(const EChaosImpactSfx Sound)
{
	return SpecOf(Sound).Variants;
}

FString ChaosImpactSfx::GetAssetPath(const EChaosImpactSfx Sound, const int32 Variant)
{
	const FString Asset = FString::Printf(TEXT("SFX_%s_%02d"), SpecOf(Sound).Name, Variant + 1);
	return FString::Printf(TEXT("/Game/ChaosImpact/Audio/SFX/%s.%s"), *Asset, *Asset);
}

void ChaosImpactSfx::GetAllAssetPaths(TArray<FSoftObjectPath>& OutPaths)
{
	for (int32 Index = 0; Index < static_cast<int32>(EChaosImpactSfx::Count); ++Index)
	{
		for (int32 Variant = 0; Variant < Specs[Index].Variants; ++Variant)
		{
			OutPaths.Add(FSoftObjectPath(GetAssetPath(static_cast<EChaosImpactSfx>(Index), Variant)));
		}
	}
}

int32 ChaosImpactSfx::GetPlayCount(const EChaosImpactSfx Sound)
{
	return PlayCounts[FMath::Clamp(static_cast<int32>(Sound), 0, static_cast<int32>(EChaosImpactSfx::Count) - 1)];
}
