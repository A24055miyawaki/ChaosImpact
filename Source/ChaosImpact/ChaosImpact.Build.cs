// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ChaosImpact : ModuleRules
{
	public ChaosImpact(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// (2026-11-30) Every .cpp compiled on its own, never glued together with others ("unity" files): many files keep
		// same-named helpers in their own anonymous namespaces (EaseOut, Clamp01, Folder...), which clash when the build
		// happens to glue those files together, and which files get glued differs from machine to machine (files changed in
		// git are left out of the glue). Off, every machine builds the same way.
		bUseUnity = false;

		if (Target.Platform == UnrealTargetPlatform.Android)
		{
			// スマホ版: the Wi-Fi kept quick while the game is in front (ChaosImpact_UPL.xml).
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", System.IO.Path.Combine(ModuleDirectory, "ChaosImpact_UPL.xml"));
		}

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// ペイントのスタンプ: the computer's own file window.
			PublicSystemLibraries.Add("comdlg32.lib");
		}

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"ApplicationCore",
			"EngineSettings",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate",
			"SlateCore",
			"Niagara"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"RHI",
			"RenderCore",
			"NetCore",
			"ProceduralMeshComponent",
			"OnlineSubsystem",
			"OnlineSubsystemUtils",
			// Internet rooms through the relay (ChaosImpactRelay).
			"Sockets",
			"WebSockets",
			"Json",
			"JsonUtilities",
			"MoviePlayer",
			"MediaAssets",
			// ペイント: the pictures kept as PNG.
			"ImageCore",
			// The exploration map's terrain builder (OpenWorld/).
			"MeshDescription",
			"StaticMeshDescription",
			"AssetRegistry"
		});

		// The editor only (2026-11-26): the balls written out as FBX with their materials baked (ChaosImpact.Export.Balls).
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		// The PlayStation / Switch pads (JoyShockLibrary4Unreal) are Windows only; elsewhere (スマホ版) the game builds without
		// them (ChaosImpactJoyShock.h).
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PrivateDependencyModuleNames.Add("JoyShockLibrary4Unreal");
			PublicDefinitions.Add("WITH_JOYSHOCK=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_JOYSHOCK=0");
		}

		// Keep the supplied logo available through the platform file layer in packaged builds.
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/TitleLogoTransparent.png", StagedFileType.UFS);
		// The title's arrival (2026-11-26): the logo's white shape and its glow.
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/TitleLogoWhite.png", StagedFileType.UFS);
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/TitleLogoGlow.png", StagedFileType.UFS);
		// Solo mode's subtitle logo (Scripts/UI/make_solo_subtitle_logo.py), read from file the same way.
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/SoloSubtitleLogo.png", StagedFileType.UFS);
		// The character maker's part pictures (filmed on a PC with -CISaveMyCharaThumbs; a phone cannot film them).
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/MyCharaParts/*.png", StagedFileType.UFS);
		// The stage select's pictures, read as loose files too.
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/StageSelect/*.png", StagedFileType.UFS);
		// Recorded tutorials are loose movies so Windows Media Foundation can open them.
		RuntimeDependencies.Add("$(ProjectDir)/Content/Movies/Controls/*.mp4", StagedFileType.NonUFS);

		PublicIncludePaths.AddRange(new string[] {
			"ChaosImpact",
			"ChaosImpact/Variant_Platforming",
			"ChaosImpact/Variant_Platforming/Animation",
			"ChaosImpact/Variant_Combat",
			"ChaosImpact/Variant_Combat/AI",
			"ChaosImpact/Variant_Combat/Animation",
			"ChaosImpact/Variant_Combat/Gameplay",
			"ChaosImpact/Variant_Combat/Interfaces",
			"ChaosImpact/Variant_Combat/UI",
			"ChaosImpact/Variant_SideScrolling",
			"ChaosImpact/Variant_SideScrolling/AI",
			"ChaosImpact/Variant_SideScrolling/Gameplay",
			"ChaosImpact/Variant_SideScrolling/Interfaces",
			"ChaosImpact/Variant_SideScrolling/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
