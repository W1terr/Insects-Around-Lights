#include "Hooks.h"
#include "Insects.h"
#include "Menu.h"
#include "Settings.h"
#include "Sounds.h"

namespace
{
	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			Insects::Init();
			Sounds::Init();
			Menu::Register();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			Insects::Clear();
			break;
		default:
			break;
		}
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	logs::info("Insects Around Lights {} loading, game {}", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string(),
		REL::Module::get().version().string());
	Settings::Load();
	Hooks::Install();
	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	return true;
}
