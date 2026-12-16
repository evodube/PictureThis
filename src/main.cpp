#include "Canvas.h"
#include "Forms.h"
#include "Gallery.h"
#include "Lang.h"
#include "MenuWatch.h"
#include "Renderer.h"
#include "Settings.h"
#include "Sizes.h"
#include "Ui.h"

namespace
{
	constexpr auto kName = "PictureThis";

	void OnMessage(F4SE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}
		switch (a_msg->type) {
		case F4SE::MessagingInterface::kGameDataReady:
			pt::Settings::Get().Load();
			pt::lang::Load();
			pt::menus::Watch();
			pt::forms::AddBuildMenu();
			pt::Renderer::Install();
			pt::Ui::Register();
			pt::Ui::Listen();
			break;
		case F4SE::MessagingInterface::kPreSaveGame:
			pt::sizes::Finish();
			break;
		case F4SE::MessagingInterface::kPreLoadGame:
			pt::Gallery::Get().Forget();
			pt::sizes::Forget();
			break;
		case F4SE::MessagingInterface::kPostLoadGame:
		case F4SE::MessagingInterface::kNewGame:
			pt::menus::Watch();
			pt::Renderer::Install();  // (nothing if it's in already)
			pt::Ui::Register();
			pt::canvas::LoadSlots();
			break;
		default:
			break;
		}
	}
}

extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
	a_info->infoVersion = F4SE::PluginInfo::kVersion;
	a_info->name = kName;
	a_info->version = 1;
	return !a_f4se->IsEditor() && a_f4se->RuntimeVersion() >= F4SE::RUNTIME_1_10_163;
}

extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Load(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se, { .log = true, .logName = kName, .trampoline = false });
	pt::log::info("Picture This loading on runtime {} ({})", a_f4se->RuntimeVersion().string(),
		REX::FModule::IsRuntimeOG() ? "OG" : REX::FModule::IsRuntimeNG() ? "NG" : "AE");

	auto* messaging = F4SE::GetMessagingInterface();
	if (!messaging || !messaging->RegisterListener(OnMessage)) {
		pt::log::error("could not register F4SE message listener");
		return false;
	}
	if (auto* save = F4SE::GetSerializationInterface()) {
		save->SetUniqueID('PTHS');
		save->SetSaveCallback([](const F4SE::SerializationInterface* a_intfc) { pt::Gallery::Get().Save(a_intfc); });
		save->SetLoadCallback([](const F4SE::SerializationInterface* a_intfc) { pt::Gallery::Get().Load(a_intfc); });
		save->SetRevertCallback([](const F4SE::SerializationInterface*) { pt::Gallery::Get().Revert(); });
	}
	return true;
}
