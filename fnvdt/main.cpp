#include <nvse_version.h>
#include <PluginAPI.h>

#include "Compatibility.hpp"
#include "Diagnostics.hpp"
#include "DisplayTweaks.hpp"
#include "INIUtils.hpp"
#include "Version.hpp"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace {
	constexpr uint32_t kMinimumNVSEVersion = PACKED_NVSE_VERSION;
	bool initialized = false;

	void NVSEMessageHandler(NVSEMessagingInterface::Message* message) {
		if (message) {
			FNVDT::Diagnostics::HandleNVSEMessage(message->type);
			if (message->type == NVSEMessagingInterface::kMessage_PostLoad) {
				FNVDT::DisplayTweaks::InstallPostLoadHooks();
				FNVDT::DisplayTweaks::CheckHookHealth("post-load");
			}
			else if (message->type ==
				NVSEMessagingInterface::kMessage_PostPostLoad) {
				FNVDT::DisplayTweaks::InstallPostLoadHooks();
				FNVDT::DisplayTweaks::CheckHookHealth("post-post-load");
			}
			else if (message->type ==
				NVSEMessagingInterface::kMessage_DeferredInit) {
				FNVDT::DisplayTweaks::CheckHookHealth("deferred-init");
			}
		}
		FNVDT::DisplayTweaks::Refresh();
	}
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Query(
	const NVSEInterface* nvse, PluginInfo* info) {
	if (!nvse || !info)
		return false;

	info->name = FNVDT::Version::kName;
	info->version = FNVDT::Version::kPluginVersion;
	info->infoVersion = PluginInfo::kInfoVersion;

	if (nvse->nvseVersion < kMinimumNVSEVersion) {
		MessageBoxA(nullptr, "xNVSE is too old.", FNVDT::Version::kName,
			MB_OK | MB_ICONERROR);
		return false;
	}
	if (nvse->isEditor)
		return false;
	if (nvse->runtimeVersion != RUNTIME_VERSION_1_4_0_525) {
		MessageBoxA(nullptr,
			"Unsupported Fallout executable. FNV Display Tweaks requires "
			"Fallout New Vegas 1.4.0.525.",
			FNVDT::Version::kName, MB_OK | MB_ICONERROR);
		return false;
	}
	return true;
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Preload() {
	const char* iniPath = FNVDT::INIUtils::GetINIPath();
	if (!iniPath || GetFileAttributesA(iniPath) == INVALID_FILE_ATTRIBUTES) {
		MessageBoxA(nullptr,
			"FNVDisplayTweaks.ini was not found in Data\\NVSE\\Plugins.",
			FNVDT::Version::kName, MB_OK | MB_ICONERROR);
		return false;
	}

	FNVDT::Diagnostics::Initialize(iniPath);
	const char* iniName = strrchr(iniPath, '\\');
	iniName = iniName ? iniName + 1 : iniPath;
	char buildIdentity[384] = {};
	sprintf_s(buildIdentity,
		"event=build-identity plugin=%s version=%s revision=%s architecture=%s configuration=%s runtime=%s ini=%s",
		FNVDT::Version::kName,
		FNVDT::Version::kVersion,
		FNVDT::Version::kRevision,
		FNVDT::Version::kArchitecture,
		FNVDT::Version::kBuildConfiguration,
		FNVDT::Version::kRuntime,
		iniName);
	FNVDT::Diagnostics::WriteEvent(buildIdentity);
	if (!FNVDT::Compatibility::CheckEnvironment()) {
		initialized = false;
		FNVDT::Diagnostics::WriteEvent(
			"event=plugin-preload status=disabled reason=OneTweak-conflict hooks=none");
		return true;
	}
	initialized = FNVDT::DisplayTweaks::ReadINI(iniPath) &&
		FNVDT::DisplayTweaks::InstallPreloadHooks();
	FNVDT::Diagnostics::WriteEvent(initialized
		? "event=plugin-preload status=complete"
		: "event=plugin-preload status=disabled-or-failed");
	return true;
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Load(
	const NVSEInterface* nvse) {
	if (!nvse)
		return false;
	if (nvse->isEditor)
		return true;
	if (!initialized)
		return true;

	auto* messaging = static_cast<NVSEMessagingInterface*>(
		nvse->QueryInterface(NVSEInterface::kInterface_Messaging));
	if (!messaging || !messaging->RegisterListener)
		return false;
	return messaging->RegisterListener(
		nvse->GetPluginHandle(), "NVSE", NVSEMessageHandler);
}

BOOL WINAPI DllMain(HANDLE, DWORD, LPVOID) {
	return TRUE;
}
