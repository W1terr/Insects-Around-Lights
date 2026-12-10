#pragma once

// Data/SKSE/Plugins/InsectsAroundLights_User.json: the menu's settings. The mod doesn't ship this file (defaults are in
// the code), so under Mod Organizer 2 it lands in overwrite.
namespace Settings
{
	// what a light belongs to
	enum Source : std::size_t
	{
		kYours,     // the torch or lantern you carry
		kCarried,   // torches and lanterns NPCs carry
		kTorch,     // standing and wall torches (campfires, braziers and other open fires get none)
		kLamp,      // street lamps, hanging lanterns, lamp posts, candles
		kOther,     // any other light outdoors (windows, glowing things)
		kSources
	};

	inline constexpr std::array<const char*, kSources> kSourceNames{ "Your torch or lantern", "NPC torches and lanterns", "Standing and wall torches",
		"Street lamps and lanterns", "Other lights" };

	struct SourceSettings
	{
		bool  enabled{ true };
		float amount{ 1.0f };  // times the insects per light

		bool operator==(const SourceSettings&) const = default;
	};

	struct Values
	{
		bool enabled{ true };

		std::array<SourceSettings, kSources> sources{ { { true, 0.6f }, { true, 0.5f }, { true, 0.9f }, { true, 0.65f }, { false, 0.6f } } };

		int   moths{ 3 };      // per light (times the light's amount, shared by lights close together)
		int   fireflies{ 4 };
		float size{ 1.75f };       // insect size
		float swarmSize{ 0.8f };   // how wide they circle
		float speed{ 0.7f };       // how fast they fly

		int   maxLights{ 8 };         // nearest lights that get insects
		float distance{ 3000.0f };     // farthest light (from the camera)

		int  nightStart{ 21 };  // hours, game time
		int  nightEnd{ 5 };
		bool noRainSnow{ true };
		bool noCold{ true };    // none in the snowy north (Windhelm, Winterhold, Dawnstar)
		bool noWinter{ true };  // none outdoors in winter (Seasons of Skyrim's, else Evening Star to Sun's Dawn)
		bool indoors{ false };

		bool  sounds{ true };       // quiet wings and drones up close
		float soundVolume{ 0.5f };

		std::string language{ "auto" };  // Lang ids, "auto" = the game's

		bool debugLog{ false };

		bool operator==(const Values&) const = default;
	};

	void        Load();
	void        Save();  // only writes when something changed
	Values&     Get();   // lock first
	std::mutex& Lock();
	Values      Copy();
	std::uint32_t Revision();  // changes with every save
	std::filesystem::path Path();
}
