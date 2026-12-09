#pragma once

// Quiet insect sounds: a moth's wings fluttering past your ear, a firefly's faint drone. No plugin: the descriptors
// are made at runtime, copies of a vanilla physics sound (its category, so the game's effects volume applies, and its
// short 3D falloff) playing the mod's own files (Sound\fx\InsectsAroundLights). Each kind has a budget per second, so
// a swarm never gets noisy.
namespace Sounds
{
	enum class Sound
	{
		kFlutter,
		kBuzz,
		kTotal
	};

	void Init();  // after the data loaded
	void Update(float a_delta, bool a_on, float a_volume);                   // main thread, every frame
	bool Play(Sound a_sound, const RE::NiPoint3& a_position, float a_loud);  // false: over the budget, not played
}
