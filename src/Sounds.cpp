#include "Sounds.h"

namespace Sounds
{
	namespace
	{
		constexpr RE::FormID  kTemplate = 0x3F3A1;  // PHYGenericGrassLightLSD: physics sound category, small 3D falloff
		constexpr std::size_t kKinds = static_cast<std::size_t>(Sound::kTotal);

		struct Info
		{
			const char* files;      // Sound\fx\InsectsAroundLights\<files>01.wav ...
			int         count;
			float       perSecond;  // all of this kind together, at most
			float       burst;      // how many may play close together
		};
		constexpr std::array<Info, kKinds> kInfo{ {
			{ "Flutter", 3, 0.9f, 2.0f },
			{ "Buzz", 2, 0.35f, 1.0f },
		} };

		std::array<RE::BSISoundDescriptor*, kKinds> descriptors{};
		std::array<float, kKinds>                   tokens{};
		bool                                        on{ false };
		float                                       volume{ 0.0f };

		bool Same(const RE::BSResource::ID& a_a, const RE::BSResource::ID& a_b)
		{
			return a_a.file == a_b.file && a_a.dir == a_b.dir && std::memcmp(a_a.ext, a_b.ext, sizeof(a_a.ext)) == 0;
		}

		// How the game names a sound file in a resource id: the template's files were loaded from "fx\phy\...", so
		// try the prefixes the loader may have put before them and keep the one that gives the same id.
		std::string Prefix(const RE::BGSStandardSoundDef* a_template)
		{
			static constexpr std::array<const char*, 2> kFiles{ "fx\\phy\\generic\\grass\\light\\l\\PHY_Grass_Light_L_02.wav",
				"fx\\phy\\generic\\grass\\light\\l\\PHY_Grass_Light_L_01.wav" };
			static constexpr std::array<const char*, 4> kPrefixes{ "Sound\\", "Data\\Sound\\", "", "Data\\" };
			for (const auto& known : a_template->soundFiles) {
				for (const auto prefix : kPrefixes) {
					for (const auto file : kFiles) {
						RE::BSResource::ID id;
						id.GenerateFromPath(std::format("{}{}", prefix, file).c_str());
						if (Same(id, known)) {
							logs::info("sounds: the game names its sound files '{}...'", prefix);
							return prefix;
						}
					}
				}
			}
			logs::warn("sounds: couldn't tell how the game names sound files (trying 'Sound\\...')");
			return "Sound\\";
		}

		// a copy of the template's descriptor playing our files
		RE::BGSStandardSoundDef* MakeDefinition(const RE::BGSStandardSoundDef* a_template, const Info& a_info, const std::string& a_prefix)
		{
			const auto definition = static_cast<RE::BGSStandardSoundDef*>(RE::malloc(sizeof(RE::BGSStandardSoundDef)));
			if (!definition) {
				return nullptr;
			}
			std::memcpy(static_cast<void*>(definition), a_template, sizeof(RE::BGSStandardSoundDef));
			std::construct_at(&definition->soundFiles);  // its own list (the template keeps its files)
			definition->conditions = nullptr;
			definition->alternateSoundFormID = 0;
			definition->soundCharacteristics.frequencyVariance = std::max<std::uint8_t>(definition->soundCharacteristics.frequencyVariance, 8);
			for (int i = 1; i <= a_info.count; ++i) {
				RE::BSResource::ID id;
				id.GenerateFromPath(std::format("{}fx\\InsectsAroundLights\\{}{:02}.wav", a_prefix, a_info.files, i).c_str());
				definition->soundFiles.push_back(id);
			}
			return definition;
		}
	}

	void Init()
	{
		const auto source = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(kTemplate);
		const auto templ = source ? skyrim_cast<RE::BGSStandardSoundDef*>(source->soundDescriptor) : nullptr;
		if (!templ) {
			logs::error("sounds: the vanilla sound to copy ({:08X}) isn't there: no sounds", kTemplate);
			return;
		}
		const auto prefix = Prefix(templ);
		const auto factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSSoundDescriptorForm>();
		for (std::size_t k = 0; k < kKinds; ++k) {
			const auto definition = MakeDefinition(templ, kInfo[k], prefix);
			if (!definition) {
				continue;
			}
			// a form of its own around it, like the game's own sounds (else the descriptor alone)
			const auto form = factory ? factory->Create() : nullptr;
			if (form) {
				form->soundDescriptor = definition;
				descriptors[k] = form;
			} else {
				descriptors[k] = definition;
			}
		}
		logs::info("sounds ready");
	}

	void Update(float a_delta, bool a_on, float a_volume)
	{
		on = a_on && a_volume > 0.0f;
		volume = a_volume;
		for (std::size_t k = 0; k < kKinds; ++k) {
			tokens[k] = std::min(tokens[k] + kInfo[k].perSecond * a_delta, kInfo[k].burst);
		}
	}

	bool Play(Sound a_sound, const RE::NiPoint3& a_position, float a_loud)
	{
		const auto k = static_cast<std::size_t>(a_sound);
		if (!on || k >= kKinds || !descriptors[k] || tokens[k] < 1.0f) {
			return false;
		}
		const auto audio = RE::BSAudioManager::GetSingleton();
		if (!audio) {
			return false;
		}
		tokens[k] -= 1.0f;
		RE::BSSoundHandle handle;
		if (!audio->GetSoundHandle(handle, descriptors[k]) || !handle.IsValid()) {
			return false;
		}
		handle.SetPosition(a_position);
		handle.SetVolume(std::clamp(volume * a_loud, 0.0f, 1.0f));
		handle.Play();
		return true;
	}
}
