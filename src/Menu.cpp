// SKSE Menu Framework 3 API (https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API, LGPL-2.1).
// It pulls in windows.h, so only this file includes it.
#define _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
#pragma warning(push, 0)
#include "SKSEMenuFramework.h"
#pragma warning(pop)
#undef GetObject
#undef PlaySound

#include "Menu.h"

#include "Insects.h"
#include "Lang.h"
#include "Settings.h"

namespace Menu
{
	namespace
	{
		using namespace ImGuiMCP;
		using Lang::F;
		using Lang::T;

		constexpr auto  kSection = "Insects Around Lights";
		constexpr auto  kPage = "Settings";
		constexpr float kWidth = 220.0f;

		std::string pageShown;  // the page's name in the sidebar now (it follows the language)

		// translated label with a fixed ImGui id (it must not change with the language)
		std::string Id(const char* a_english)
		{
			return std::format("{}###{}", T(a_english), a_english);
		}

		void Hint(const char* a_english)
		{
			SameLine();
			TextDisabled("(?)");
			if (IsItemHovered()) {
				SetTooltip("%s", T(a_english));
			}
		}

		void Heading(const char* a_english)
		{
			SeparatorText(T(a_english));
		}

		constexpr std::array<const char*, Settings::kSources> kSourceHints{
			"The torch (or any light you hold) in your hand, and lanterns you wear (mods like Wearable Lanterns).",
			"Torches and lanterns other people carry at night: guards, travellers.",
			"Standing torches and torches on walls. Campfires, braziers and other open fires never get insects.",
			"Street lamps, hanging lanterns, lamp posts and candles outdoors.",
			"Any other light outdoors with nothing around that tells what it is (lit windows, glowing plants, magic lights in the world). Off by default.",
		};

		std::string StatusText()
		{
			const auto s = Insects::GetStatus();
			if (!s.modelLoaded) {
				return T("The insect meshes didn't load: is the whole mod installed (meshes and textures)?");
			}
			std::string text = s.why.empty() ? F("Insects are out ({}% of the night's amount).", static_cast<int>(std::round(s.activity * 100.0f))) :
			                                   F("No new insects now: {}.", T(s.why.c_str()));
			text += '\n';
			text += F("Flying: {} moths, {} fireflies.", s.moths, s.fireflies);
			for (std::size_t i = 0; i < Settings::kSources; ++i) {
				if (s.lights[i] > 0) {
					text += '\n';
					text += std::format("{} x {}", s.lights[i], T(Settings::kSourceNames[i]));
				}
			}
			return text;
		}

		// ---- the language

		using RenameSectionFunction = bool (*)(const char* a_path, const char* a_newName);

		// SKSE Menu Framework 3.8 renames sidebar entries (not in the API header)
		RenameSectionFunction RenameSection()
		{
			static const auto func = SKSEMenuFramework::Model::Internal::GetFunction<RenameSectionFunction>("RenameSection");
			return func;
		}

		void RenamePage()
		{
			const std::string wanted = T(kPage);
			if (!pageShown.empty() && wanted != pageShown && RenameSection() &&
				RenameSection()(std::format("{}/{}", kSection, pageShown).c_str(), wanted.c_str())) {
				pageShown = wanted;
			}
		}

		void LanguagePicker(Settings::Values& a_s)
		{
			const auto* current = a_s.language == "auto" ? T("Same as the game") : Lang::Current().name;
			SetNextItemWidth(kWidth);
			if (BeginCombo(Id("Language").c_str(), current)) {
				bool changed = false;
				if (Selectable(Id("Same as the game").c_str(), a_s.language == "auto")) {
					a_s.language = "auto";
					changed = true;
				}
				for (const auto& language : Lang::All()) {
					if (Selectable(language.name, a_s.language == language.id)) {
						a_s.language = language.id;
						changed = true;
					}
				}
				EndCombo();
				if (changed) {
					Lang::Set(a_s.language);
					RenamePage();
				}
			}
			// without the right glyphs the framework draws "?" for every letter, so this is also shown in English
			if (const auto glyphs = Lang::Current().glyphs) {
				constexpr auto kGlyphHint = "If you see ? instead of letters: in SKSE Menu Framework open Options > Open Settings and set Character Glyphs to {}.";
				TextWrapped("%s", F(kGlyphHint, glyphs).c_str());
				TextDisabled("%s", std::vformat(kGlyphHint, std::make_format_args(glyphs)).c_str());
			}
		}

		// ---- the page

		void __stdcall RenderSettings()
		{
			std::scoped_lock guard(Settings::Lock());
			auto&            s = Settings::Get();

			LanguagePicker(s);
			Spacing();
			Checkbox(Id("Enabled").c_str(), &s.enabled);
			Hint("Moths and fireflies come to the lights around you at night. Off: none at all.");
			TextDisabled("%s", StatusText().c_str());
			BeginDisabled(!s.enabled);

			Heading("Lights");
			TextDisabled("%s", T("Which lights get insects, and how many (times the numbers below). Lights close together share them."));
			for (std::size_t i = 0; i < Settings::kSources; ++i) {
				auto& source = s.sources[i];
				PushID(static_cast<int>(i));
				Checkbox(Id(Settings::kSourceNames[i]).c_str(), &source.enabled);
				Hint(kSourceHints[i]);
				SameLine(300.0f);
				BeginDisabled(!source.enabled);
				SetNextItemWidth(kWidth);
				SliderFloat(Id("Amount").c_str(), &source.amount, 0.0f, 3.0f, "%.2fx");
				EndDisabled();
				PopID();
			}

			Heading("Insects");
			SetNextItemWidth(kWidth);
			SliderInt(Id("Moths per light").c_str(), &s.moths, 0, 20);
			Hint("How many moths circle one light (times the light's amount above).");
			SetNextItemWidth(kWidth);
			SliderInt(Id("Fireflies per light").c_str(), &s.fireflies, 0, 20);
			Hint("How many fireflies drift around one light (times the light's amount above).");
			SetNextItemWidth(kWidth);
			SliderFloat(Id("Insect size").c_str(), &s.size, 0.4f, 2.5f, "%.2fx");
			SetNextItemWidth(kWidth);
			SliderFloat(Id("Swarm width").c_str(), &s.swarmSize, 0.4f, 2.5f, "%.2fx");
			Hint("How far from the flame they circle.");
			SetNextItemWidth(kWidth);
			SliderFloat(Id("Flight speed").c_str(), &s.speed, 0.4f, 2.0f, "%.2fx");

			Heading("When");
			SetNextItemWidth(kWidth);
			SliderInt(Id("Night starts").c_str(), &s.nightStart, 0, 23, "%d:00");
			SetNextItemWidth(kWidth);
			SliderInt(Id("Night ends").c_str(), &s.nightEnd, 0, 23, "%d:00");
			Hint("Game time. They come out slowly after dusk and go before dawn. The same hour twice means all day.");
			Checkbox(Id("Not in rain or snow").c_str(), &s.noRainSnow);
			Checkbox(Id("Not in cold places").c_str(), &s.noCold);
			Hint("None in the snowy north: Windhelm, Winterhold, Dawnstar and the Pale (Skyrim's snow weather region).");
			Checkbox(Id("Not in winter").c_str(), &s.noWinter);
			Hint("None outdoors in winter: the winter of Seasons of Skyrim if it's installed, else the game's three winter months.");
			Checkbox(Id("Indoors too").c_str(), &s.indoors);
			Hint("Off: only outdoors (interiors have no night, so the hours above are used).");

			Heading("Sounds");
			Checkbox(Id("Insect sounds").c_str(), &s.sounds);
			Hint("Quiet sounds heard only up close: moth wings fluttering past and the faint drone of a firefly.");
			BeginDisabled(!s.sounds);
			SetNextItemWidth(kWidth);
			SliderFloat(Id("Sound volume").c_str(), &s.soundVolume, 0.0f, 1.0f, "%.2f");
			Hint("Also follows the game's Effects volume.");
			EndDisabled();

			Heading("Performance");
			SetNextItemWidth(kWidth);
			SliderInt(Id("Lights with insects").c_str(), &s.maxLights, 1, 30);
			Hint("Only this many of the nearest lights get insects (your own torch always counts first).");
			SetNextItemWidth(kWidth);
			SliderFloat(Id("Farthest light").c_str(), &s.distance, 800.0f, 6000.0f, "%.0f");
			Hint("Lights farther than this from the camera (in game units) get none.");

			EndDisabled();

			Heading("Troubleshooting");
			Checkbox(Id("Detailed log").c_str(), &s.debugLog);
			Hint("Every light found and what it was taken for, in Documents\\My Games\\Skyrim Special Edition\\SKSE\\InsectsAroundLights.log.");
			if (Button(Id("Reset to defaults").c_str())) {
				const auto language = s.language;
				s = Settings::Values{};
				s.language = language;  // the language stays
			}
		}

		void __stdcall OnFrameworkEvent(SKSEMenuFramework::Model::EventType a_type)
		{
			if (a_type == SKSEMenuFramework::Model::EventType::kCloseMenu) {
				std::scoped_lock guard(Settings::Lock());
				Settings::Save();
			}
		}
	}

	void Register()
	{
		Lang::Set(Settings::Copy().language);
		if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
			logs::info("SKSE Menu Framework is not installed: no menu (defaults are used, {} still works)", Settings::Path().filename().string());
			return;
		}
		SKSEMenuFramework::SetSection(kSection);
		pageShown = T(kPage);
		SKSEMenuFramework::AddSectionItem(pageShown.c_str(), RenderSettings);
		SKSEMenuFramework::AddEvent(OnFrameworkEvent, 0.0f);
		logs::info("SKSE Menu Framework {} found, page added", SKSEMenuFramework::GetMenuFrameworkVersion());
	}
}
