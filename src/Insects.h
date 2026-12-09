#pragma once

#include "Settings.h"

// Moths and fireflies circling the lights around you at night.
namespace Insects
{
	void Init();               // game data loaded: the insect meshes, the animation event sink
	void Update(float a_dt);   // once per frame on the main thread, while the game runs
	void Clear();              // a save being loaded: everything goes

	struct Status
	{
		float                                       activity{ 0.0f };  // 0 day .. 1 night
		std::string                                 why;               // why there are none (empty when there can be)
		std::array<int, Settings::kSources>         lights{};          // lights with insects, by kind
		int                                         moths{ 0 };
		int                                         fireflies{ 0 };
		bool                                        modelLoaded{ false };
	};
	Status GetStatus();
}
