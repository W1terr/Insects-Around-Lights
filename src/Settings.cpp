#include "Settings.h"

#include <nlohmann/json.hpp>

namespace Settings
{
	namespace
	{
		using json = nlohmann::json;

		constexpr int kVersion = 1;
		constexpr std::array<const char*, kSources> kSourceKeys{ "yours", "carried", "torches", "lamps", "other" };

		Values                     values;
		Values                     saved;
		std::mutex                 lock;
		std::atomic<std::uint32_t> revision{ 1 };

		template <class T>
		void Read(const json& a_obj, const char* a_key, T& a_value)
		{
			if (const auto it = a_obj.find(a_key); it != a_obj.end()) {
				try {
					a_value = it->get<T>();
				} catch (const std::exception& e) {
					logs::warn("settings: '{}' ignored ({})", a_key, e.what());
				}
			}
		}

		template <class F>
		void Fields(Values& a_v, F&& a_fn)
		{
			a_fn("enabled", a_v.enabled);
			a_fn("moths", a_v.moths);
			a_fn("fireflies", a_v.fireflies);
			a_fn("size", a_v.size);
			a_fn("swarmSize", a_v.swarmSize);
			a_fn("speed", a_v.speed);
			a_fn("maxLights", a_v.maxLights);
			a_fn("distance", a_v.distance);
			a_fn("nightStart", a_v.nightStart);
			a_fn("nightEnd", a_v.nightEnd);
			a_fn("noRainSnow", a_v.noRainSnow);
			a_fn("noCold", a_v.noCold);
			a_fn("noWinter", a_v.noWinter);
			a_fn("indoors", a_v.indoors);
			a_fn("sounds", a_v.sounds);
			a_fn("soundVolume", a_v.soundVolume);
			a_fn("language", a_v.language);
			a_fn("debugLog", a_v.debugLog);
		}

		float Step(float a_value, float a_step, float a_min, float a_max)
		{
			return std::clamp(std::round(a_value / a_step) * a_step, a_min, a_max);
		}

		void Clamp(Values& a_v)
		{
			for (auto& s : a_v.sources) {
				s.amount = Step(s.amount, 0.05f, 0.0f, 3.0f);
			}
			a_v.moths = std::clamp(a_v.moths, 0, 20);
			a_v.fireflies = std::clamp(a_v.fireflies, 0, 20);
			a_v.size = Step(a_v.size, 0.05f, 0.4f, 2.5f);
			a_v.swarmSize = Step(a_v.swarmSize, 0.05f, 0.4f, 2.5f);
			a_v.speed = Step(a_v.speed, 0.05f, 0.4f, 2.0f);
			a_v.maxLights = std::clamp(a_v.maxLights, 1, 30);
			a_v.distance = Step(a_v.distance, 100.0f, 800.0f, 6000.0f);
			a_v.nightStart = std::clamp(a_v.nightStart, 0, 23);
			a_v.nightEnd = std::clamp(a_v.nightEnd, 0, 23);
			a_v.soundVolume = Step(a_v.soundVolume, 0.05f, 0.0f, 1.0f);
		}

		// floats written as the menu shows them (0.65, not 0.6500000357627869)
		double Rounded(float a_value)
		{
			return std::round(static_cast<double>(a_value) * 1000.0) / 1000.0;
		}

		void ApplyLogLevel()
		{
			spdlog::set_level(values.debugLog ? spdlog::level::debug : spdlog::level::info);
			spdlog::flush_on(values.debugLog ? spdlog::level::debug : spdlog::level::info);
		}
	}

	// Data\SKSE\Plugins as the game sees it: from the game's own folder, not our DLL's path (under Mod Organizer the
	// DLL's path is its real mod folder, and a file written there would bypass the virtual Data folder and overwrite).
	std::filesystem::path Path()
	{
		static const std::filesystem::path path = [] {
			wchar_t    buffer[MAX_PATH]{};
			const auto game = GetModuleFileNameW(nullptr, buffer, MAX_PATH) > 0 ? std::filesystem::path(buffer).parent_path() :
			                                                                       std::filesystem::current_path();
			return game / "Data" / "SKSE" / "Plugins" / "InsectsAroundLights_User.json";
		}();
		return path;
	}

	void Load()
	{
		std::scoped_lock guard(lock);
		const auto       path = Path();
		std::ifstream    file(path);
		if (!file) {
			logs::info("no settings file at {}, using defaults", path.string());
		} else {
			try {
				const auto root = json::parse(file);
				Fields(values, [&](const char* a_key, auto& a_value) { Read(root, a_key, a_value); });
				if (const auto sources = root.find("sources"); sources != root.end() && sources->is_object()) {
					for (std::size_t i = 0; i < kSources; ++i) {
						if (const auto it = sources->find(kSourceKeys[i]); it != sources->end() && it->is_object()) {
							Read(*it, "enabled", values.sources[i].enabled);
							Read(*it, "amount", values.sources[i].amount);
						}
					}
				}
				Clamp(values);
				logs::info("settings loaded from {}", path.string());
			} catch (const std::exception& e) {
				logs::error("settings file {} is broken ({}), using defaults", path.string(), e.what());
				values = {};
			}
		}
		saved = values;
		ApplyLogLevel();
		++revision;
	}

	void Save()
	{
		Clamp(values);
		ApplyLogLevel();
		if (values == saved) {
			return;
		}
		++revision;
		json root{ { "version", kVersion } };
		Fields(values, [&](const char* a_key, auto& a_value) {
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(a_value)>, float>) {
				root[a_key] = Rounded(a_value);
			} else {
				root[a_key] = a_value;
			}
		});
		auto sources = json::object();
		for (std::size_t i = 0; i < kSources; ++i) {
			sources[kSourceKeys[i]] = { { "enabled", values.sources[i].enabled }, { "amount", Rounded(values.sources[i].amount) } };
		}
		root["sources"] = std::move(sources);
		const auto      path = Path();
		std::error_code error;
		std::filesystem::create_directories(path.parent_path(), error);
		std::ofstream file(path, std::ios::trunc);
		if (!file) {
			logs::error("can't write {}", path.string());
			return;
		}
		file << root.dump(2);
		saved = values;
		logs::info("settings saved");
	}

	Values&       Get() { return values; }
	std::mutex&   Lock() { return lock; }
	std::uint32_t Revision() { return revision.load(); }

	Values Copy()
	{
		std::scoped_lock guard(lock);
		return values;
	}
}
