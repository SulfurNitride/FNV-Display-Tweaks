#include "Compatibility.hpp"

#include "Diagnostics.hpp"
#include "INIUtils.hpp"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace FNVDT::Compatibility {
	namespace {
		bool FileExists(const char* path) {
			if (!path || !path[0])
				return false;
			const DWORD attributes = GetFileAttributesA(path);
			return attributes != INVALID_FILE_ATTRIBUTES &&
				!(attributes & FILE_ATTRIBUTE_DIRECTORY);
		}

		bool JoinPath(
			const char* directory, const char* fileName, char* path, size_t size) {
			return directory && fileName && path && size &&
				strcpy_s(path, size, directory) == 0 &&
				strcat_s(path, size, "\\") == 0 &&
				strcat_s(path, size, fileName) == 0;
		}

		bool IsActivePluginPresent(const char* fileName) {
			char path[MAX_PATH] = {};
			return JoinPath(
				INIUtils::GetPluginDirectory(), fileName, path, _countof(path)) &&
				FileExists(path);
		}

		bool IsGameRootIndicatorPresent(const char* fileName) {
			char directory[MAX_PATH] = {};
			const DWORD length = GetModuleFileNameA(
				nullptr, directory, _countof(directory));
			if (!length || length >= _countof(directory))
				return false;
			char* slash = strrchr(directory, '\\');
			if (!slash)
				return false;
			*slash = '\0';
			char path[MAX_PATH] = {};
			return JoinPath(directory, fileName, path, _countof(path)) &&
				FileExists(path);
		}

		bool IsOneTweakLoaded() {
			return GetModuleHandleA("OneTweak.dll") != nullptr;
		}

		bool IsOneTweakPresent() {
			return IsActivePluginPresent("OneTweak.dll");
		}
	}

	bool CheckEnvironment() {
		const bool nvtf = IsActivePluginPresent("NVTF.dll");
		const bool nvr = IsActivePluginPresent("NewVegasReloaded.dll") ||
			IsActivePluginPresent("NVR.dll");
		const bool oneTweakLoaded = IsOneTweakLoaded();
		const bool oneTweakPresent = IsOneTweakPresent();
		const bool oneTweak = oneTweakLoaded || oneTweakPresent;
		const bool reshade = GetModuleHandleA("ReShade32.dll") != nullptr ||
			IsGameRootIndicatorPresent("ReShade.ini");
		const bool enb = GetModuleHandleA("enbseries.dll") != nullptr ||
			IsGameRootIndicatorPresent("enbseries.dll") ||
			IsGameRootIndicatorPresent("enbseries.ini");
		const bool rendererLoaded = GetModuleHandleA("d3d9.dll") != nullptr;
		char event[256] = {};
		sprintf_s(event,
			"event=compatibility-summary nvtf=%s nvr=%s onetweak=%s reshade-indicator=%s enb-indicator=%s d3d9=%s",
			nvtf ? "active" : "absent",
			nvr ? "active" : "absent",
			oneTweak ? "active" : "absent",
			reshade ? "present" : "absent",
			enb ? "present" : "absent",
			rendererLoaded ? "loaded" : "pending");
		Diagnostics::WriteEvent(event);

		if (oneTweakLoaded) {
			Diagnostics::WriteEvent(
				"event=compatibility status=disabled conflict=OneTweak source=loaded-module action=no-hooks");
			return false;
		}
		if (oneTweakPresent) {
			Diagnostics::WriteEvent(
				"event=compatibility status=disabled conflict=OneTweak source=active-plugin-directory action=no-hooks");
			return false;
		}
		Diagnostics::WriteEvent(
			"event=compatibility status=clear conflict=none");
		return true;
	}
}
