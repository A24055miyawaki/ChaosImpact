// Made by Scripts/Opening/glb_to_obj.py (do not edit): the opening movie's 3D logo pieces and where each sits in
// its logo (cm from the logo's middle; right, up). Meshes: /Game/ChaosImpact/Opening/Logo/SM_Op_<Set>_<Piece>.
#pragma once

#include "CoreMinimal.h"

namespace ChaosImpactOpeningLogo
{
struct FPiece
{
	const TCHAR* Set;
	const TCHAR* Name;
	float Right;
	float Up;
};

inline constexpr float TopWidth = 261.00f;
inline constexpr float TopHeight = 95.34f;
inline constexpr float SubWidth = 300.00f;
inline constexpr float SubHeight = 78.38f;

inline constexpr FPiece Pieces[] = {
	{TEXT("sub"), TEXT("ball"), -19.577f, -2.206f},
	{TEXT("sub"), TEXT("english"), -81.742f, -29.033f},
	{TEXT("sub"), TEXT("hi"), 34.182f, 5.463f},
	{TEXT("sub"), TEXT("kaku"), -119.636f, 2.031f},
	{TEXT("sub"), TEXT("kyu"), 97.607f, 5.183f},
	{TEXT("sub"), TEXT("mei"), -64.581f, 2.101f},
	{TEXT("sub"), TEXT("reading"), 91.058f, -29.279f},
	{TEXT("sub"), TEXT("ring"), -19.577f, -2.206f},
	{TEXT("sub"), TEXT("star00"), -19.612f, 23.535f},
	{TEXT("sub"), TEXT("star01"), -7.775f, 20.628f},
	{TEXT("sub"), TEXT("star02"), 1.366f, 12.538f},
	{TEXT("sub"), TEXT("star03"), 5.744f, 1.121f},
	{TEXT("sub"), TEXT("star04"), 4.308f, -10.997f},
	{TEXT("sub"), TEXT("star05"), -2.697f, -21.013f},
	{TEXT("sub"), TEXT("star06"), -13.519f, -26.757f},
	{TEXT("sub"), TEXT("star07"), -25.881f, -26.757f},
	{TEXT("sub"), TEXT("star08"), -36.528f, -21.013f},
	{TEXT("sub"), TEXT("star09"), -43.322f, -10.997f},
	{TEXT("sub"), TEXT("star10"), -43.638f, 1.121f},
	{TEXT("sub"), TEXT("star11"), -39.925f, 11.522f},
	{TEXT("sub"), TEXT("star12"), -31.450f, 20.628f},
	{TEXT("sub"), TEXT("sweep"), 102.790f, -9.316f},
	{TEXT("top"), TEXT("i"), 3.836f, -6.981f},
	{TEXT("top"), TEXT("ka"), -93.929f, -0.157f},
	{TEXT("top"), TEXT("ku"), 83.677f, -9.937f},
	{TEXT("top"), TEXT("n"), 22.610f, -6.855f},
	{TEXT("top"), TEXT("o"), -62.609f, -4.245f},
	{TEXT("top"), TEXT("pa"), 45.879f, -3.333f},
	{TEXT("top"), TEXT("su"), -29.716f, -3.050f},
	{TEXT("top"), TEXT("to"), 101.821f, 1.950f},
};
}
