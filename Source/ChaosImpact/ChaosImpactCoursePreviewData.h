#pragma once

// Made by _editor/solo/course_previews.py (from ChaosImpact.Solo.CoursePreviewCapture): do not edit.
// Where each stage stands in its world's whole picture (T_CI_Course_W<n>), 0-1 across and down.

#include "CoreMinimal.h"

namespace ChaosImpactCoursePreview
{
	struct FPin { int32 World; int32 Stage; float U; float V; };
	inline const FPin Pins[] = {
		{1, 1, 0.1661f, 0.6308f},
		{1, 2, 0.2988f, 0.4634f},
		{1, 3, 0.4227f, 0.3697f},
		{1, 4, 0.5267f, 0.5606f},
		{1, 5, 0.6531f, 0.4161f},
		{2, 6, 0.2923f, 0.4771f},
		{2, 7, 0.3934f, 0.6188f},
		{2, 8, 0.5050f, 0.5180f},
		{2, 9, 0.5971f, 0.3815f},
		{2, 10, 0.7090f, 0.5098f},
		{3, 11, 0.2952f, 0.5141f},
		{3, 12, 0.4089f, 0.3758f},
		{3, 13, 0.5176f, 0.4727f},
		{3, 14, 0.6161f, 0.6250f},
		{3, 15, 0.7300f, 0.5141f},
		{4, 16, 0.2697f, 0.4974f},
		{4, 17, 0.3845f, 0.3981f},
		{4, 18, 0.4897f, 0.5228f},
		{4, 19, 0.5855f, 0.4063f},
		{4, 20, 0.7012f, 0.5399f},
		{5, 21, 0.2941f, 0.3938f},
		{5, 22, 0.3933f, 0.5220f},
		{5, 23, 0.5025f, 0.6055f},
		{5, 24, 0.5957f, 0.4651f},
		{5, 25, 0.7122f, 0.5551f},
		{6, 26, 0.3192f, 0.5751f},
		{6, 27, 0.4431f, 0.4392f},
		{6, 28, 0.5693f, 0.5566f},
		{6, 29, 0.6810f, 0.4216f},
		{6, 30, 0.8421f, 0.5751f},
	};
}
