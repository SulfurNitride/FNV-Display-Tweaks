#include "DisplayTweaks.hpp"

#include "Diagnostics.hpp"
#include "GameState.hpp"
#include "Geometry.hpp"
#include "INIUtils.hpp"
#include "Resolution.hpp"
#include "SafeWrite.hpp"

#include <Windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace FNVDT::DisplayTweaks {
	namespace {
		using GetProcAddress_t = FARPROC(WINAPI*)(HMODULE, LPCSTR);
		using GetPrivateProfileIntA_t = UINT(WINAPI*)(
			LPCSTR, LPCSTR, INT, LPCSTR);
		using GetPrivateProfileStringA_t = DWORD(WINAPI*)(
			LPCSTR, LPCSTR, LPCSTR, LPSTR, DWORD, LPCSTR);
		using CreateWindowExA_t = HWND(WINAPI*)(
			DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int,
			HWND, HMENU, HINSTANCE, LPVOID);
		using GetClientRect_t = BOOL(WINAPI*)(HWND, LPRECT);
		using Direct3DCreate9_t = IDirect3D9*(WINAPI*)(UINT);
		using Direct3DCreate9Ex_t = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
		using CreateDevice_t = HRESULT(STDMETHODCALLTYPE*)(
			IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD,
			D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
		using CreateDeviceEx_t = HRESULT(STDMETHODCALLTYPE*)(
			IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD,
			D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*, IDirect3DDevice9Ex**);
		using ResetDevice_t = HRESULT(STDMETHODCALLTYPE*)(
			IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
		using StartupSettingsProcessor_t = bool(__cdecl*)();

		constexpr uintptr_t kFullscreenSettingGetter = 0x00446E10;
		constexpr uintptr_t kStartupSettingsCall = 0x0086AC60;
		constexpr uintptr_t kResolutionHeightSetting = 0x011C718C;
		constexpr uintptr_t kResolutionWidthSetting = 0x011C73DC;
		constexpr uintptr_t kFullscreenSetting = 0x011C77B4;
		constexpr uintptr_t kActiveWindowBranch = 0x0086B34F;
		constexpr uintptr_t kGetProcAddressIAT = 0x00FDF0AC;
		constexpr uintptr_t kGetPrivateProfileIntAIAT = 0x00FDF0C4;
		constexpr uintptr_t kGetPrivateProfileStringAIAT = 0x00FDF164;
		constexpr uintptr_t kCreateWindowExAIAT = 0x00FDF2B8;
		constexpr uintptr_t kGetClientRectIAT = 0x00FDF2BC;
		constexpr uint8_t kExpectedFullscreenSignature[] = {
			0x55, 0x8B, 0xEC, 0xB9, 0xB4, 0x77, 0x1C, 0x01,
			0xE8, 0x43, 0x1F, 0xFC
		};
		constexpr uintptr_t kActiveWindowSignatureAddress =
			kActiveWindowBranch - 8;
		constexpr uint8_t kExpectedActiveWindowSignature[] = {
			0xFD, 0x00, 0x3B, 0x85, 0xCC, 0xFE, 0xFF, 0xFF,
			0x74, 0x35, 0x8B, 0x0D, 0x10, 0xEA, 0x1D, 0x01, 0xE8
		};
		constexpr size_t kCreateDeviceVTableIndex = 16;
		constexpr size_t kCreateDeviceExVTableIndex = 20;
		constexpr size_t kResetDeviceVTableIndex = 16;
		constexpr UINT kRefreshOutputMessage = WM_APP + 0x46D;
		constexpr DWORD kCursorRecoveryIntervalMilliseconds = 500;
		constexpr uint32_t kOutputRefreshDisplayChange = 1u << 0;
		constexpr uint32_t kOutputRefreshDpiChange = 1u << 1;
		constexpr uint32_t kOutputRefreshWorkArea = 1u << 2;

		enum class MonitorSelection {
			Automatic,
			Primary,
			Index,
			Device
		};

		struct Configuration {
			bool enabled = true;
			bool borderless = true;
			bool borderlessUpscale = false;
			bool sizeToMonitor = true;
			bool lockCursor = true;
			bool preventMinimize = true;
			bool runInBackground = true;
			bool fastExit = true;
			bool useWorkArea = false;
			bool cursorLockRecovery = true;
			MonitorSelection monitorSelection = MonitorSelection::Automatic;
			uint32_t monitorIndex = 0;
			char monitorDevice[CCHDEVICENAME] = {};
			uint32_t resolutionWidth = 0;
			uint32_t resolutionHeight = 0;
		} config;

		GetProcAddress_t originalGetProcAddress = nullptr;
		GetPrivateProfileIntA_t originalGetPrivateProfileIntA = nullptr;
		GetPrivateProfileStringA_t originalGetPrivateProfileStringA = nullptr;
		CreateWindowExA_t originalCreateWindowExA = nullptr;
		GetClientRect_t originalGetClientRect = nullptr;
		Direct3DCreate9_t originalDirect3DCreate9 = nullptr;
		Direct3DCreate9Ex_t originalDirect3DCreate9Ex = nullptr;
		struct InterfaceHookRecord {
			void** vtable = nullptr;
			CreateDevice_t createDevice = nullptr;
			CreateDeviceEx_t createDeviceEx = nullptr;
		};
		struct DeviceHookRecord {
			void** vtable = nullptr;
			ResetDevice_t resetDevice = nullptr;
		};
		constexpr size_t kMaximumD3DVTables = 16;
		InterfaceHookRecord interfaceHookRecords[kMaximumD3DVTables] = {};
		DeviceHookRecord deviceHookRecords[kMaximumD3DVTables] = {};
		size_t interfaceHookRecordCount = 0;
		size_t deviceHookRecordCount = 0;
		SRWLOCK d3dHookLock = SRWLOCK_INIT;
		HWND mainWindow = nullptr;
		HWND deviceWindow = nullptr;
		WNDPROC originalWindowProc = nullptr;
		uint32_t internalWidth = 0;
		uint32_t internalHeight = 0;
		bool resolutionResolved = false;
		bool windowHookInstalled = false;
		bool backgroundPatchInstalled = false;
		bool resolutionPreferenceWidthLogged = false;
		bool resolutionPreferenceHeightLogged = false;
		bool fullscreenPreferenceLogged = false;
		bool startupSettingsHookInstalled = false;
		bool startupSettingsSynchronized = false;
		StartupSettingsProcessor_t originalStartupSettingsProcessor = nullptr;
		bool rendererModuleLogged = false;
		bool adapterLogged = false;
		bool focusSuppressionLogged = false;
		bool monitorFallbackLogged = false;
		bool cursorRecoveryLogged = false;
		bool outputRefreshPending = false;
		uint32_t outputRefreshReasons = 0;
		DWORD lastCursorRecoveryTick = 0;
		uint32_t lastAspectInternalWidth = 0;
		uint32_t lastAspectInternalHeight = 0;
		uint32_t lastAspectOutputWidth = 0;
		uint32_t lastAspectOutputHeight = 0;
		Resolution::Decision resolutionDecision = Resolution::Decision::Failed;
		bool resolutionDecisionKnown = false;
		uint32_t lastConsistencyWidth = UINT32_MAX;
		uint32_t lastConsistencyHeight = UINT32_MAX;
		int cursorFocusState = -1;

		void FormatBytes(
			char* output, size_t outputSize, uintptr_t address, size_t count) {
			if (!output || !outputSize)
				return;
			output[0] = '\0';
			size_t offset = 0;
			for (size_t index = 0; index < count && offset + 3 < outputSize;
				++index) {
				const int written = sprintf_s(
					output + offset, outputSize - offset, "%02X",
					static_cast<unsigned>(
						*reinterpret_cast<const uint8_t*>(address + index)));
				if (written < 0)
					break;
				offset += static_cast<size_t>(written);
			}
		}

		bool ValidatePatchSite(
			const char* patch, uintptr_t address, const uint8_t* expected,
			size_t count) {
			const bool matches = expected &&
				memcmp(reinterpret_cast<const void*>(address), expected, count) == 0;
			if (matches) {
				char event[192] = {};
				sprintf_s(event,
					"event=patch-signature name=%s status=verified address=%08lX length=%lu",
					patch, static_cast<unsigned long>(address),
					static_cast<unsigned long>(count));
				Diagnostics::WriteEvent(event);
				return true;
			}

			char observed[96] = {};
			FormatBytes(observed, _countof(observed), address, count);
			char event[256] = {};
			sprintf_s(event,
				"event=patch-signature name=%s status=rejected address=%08lX observed=%s",
				patch, static_cast<unsigned long>(address), observed);
			Diagnostics::WriteEvent(event);
			return false;
		}

		bool PatchVTableSlot(void** slot, const void* replacement) {
			if (!slot || !replacement)
				return false;
			if (!Memory::Write32(
					reinterpret_cast<uintptr_t>(slot),
					static_cast<uint32_t>(
						reinterpret_cast<uintptr_t>(replacement)))) {
				return false;
			}
			return *slot == replacement;
		}

		InterfaceHookRecord* FindInterfaceRecordLocked(void** vtable) {
			for (size_t index = 0; index < interfaceHookRecordCount; ++index) {
				if (interfaceHookRecords[index].vtable == vtable)
					return &interfaceHookRecords[index];
			}
			return nullptr;
		}

		DeviceHookRecord* FindDeviceRecordLocked(void** vtable) {
			for (size_t index = 0; index < deviceHookRecordCount; ++index) {
				if (deviceHookRecords[index].vtable == vtable)
					return &deviceHookRecords[index];
			}
			return nullptr;
		}

		CreateDevice_t GetOriginalCreateDevice(IDirect3D9* direct3D) {
			if (!direct3D)
				return nullptr;
			void** vtable = *reinterpret_cast<void***>(direct3D);
			AcquireSRWLockShared(&d3dHookLock);
			InterfaceHookRecord* record = FindInterfaceRecordLocked(vtable);
			CreateDevice_t result = record ? record->createDevice : nullptr;
			ReleaseSRWLockShared(&d3dHookLock);
			return result;
		}

		CreateDeviceEx_t GetOriginalCreateDeviceEx(IDirect3D9Ex* direct3D) {
			if (!direct3D)
				return nullptr;
			void** vtable = *reinterpret_cast<void***>(direct3D);
			AcquireSRWLockShared(&d3dHookLock);
			InterfaceHookRecord* record = FindInterfaceRecordLocked(vtable);
			CreateDeviceEx_t result = record ? record->createDeviceEx : nullptr;
			ReleaseSRWLockShared(&d3dHookLock);
			return result;
		}

		ResetDevice_t GetOriginalResetDevice(IDirect3DDevice9* device) {
			if (!device)
				return nullptr;
			void** vtable = *reinterpret_cast<void***>(device);
			AcquireSRWLockShared(&d3dHookLock);
			DeviceHookRecord* record = FindDeviceRecordLocked(vtable);
			ResetDevice_t result = record ? record->resetDevice : nullptr;
			ReleaseSRWLockShared(&d3dHookLock);
			return result;
		}

		bool GetFunctionOwnerName(const void* function, char* name, size_t size) {
			if (!function || !name || !size)
				return false;
			HMODULE module = nullptr;
			if (!GetModuleHandleExA(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
						GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCSTR>(function), &module)) {
				return false;
			}
			char path[MAX_PATH] = {};
			const DWORD length = GetModuleFileNameA(module, path, _countof(path));
			if (!length || length >= _countof(path))
				return false;
			const char* baseName = strrchr(path, '\\');
			baseName = baseName ? baseName + 1 : path;
			return strcpy_s(name, size, baseName) == 0;
		}

		bool ValidateImportOwner(
			const char* importName, const void* function,
			const char* expectedModule) {
			char owner[MAX_PATH] = {};
			const bool identified = GetFunctionOwnerName(
				function, owner, _countof(owner));
			const bool expected = identified &&
				(_stricmp(owner, expectedModule) == 0 ||
				 (_stricmp(expectedModule, "kernel32.dll") == 0 &&
				  _stricmp(owner, "kernelbase.dll") == 0));
			char event[256] = {};
			sprintf_s(event,
				"event=import-owner import=%s status=%s owner=%s",
				importName, expected ? "verified" : "rejected",
				identified ? owner : "unknown");
			Diagnostics::WriteEvent(event);
			return expected;
		}

		void LogMonitorDetails(HWND window) {
			MONITORINFOEXA monitorInfo = {};
			monitorInfo.cbSize = sizeof(monitorInfo);
			if (!GetMonitorInfoA(
					MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
					&monitorInfo)) {
				Diagnostics::WriteEvent(
					"event=monitor status=unavailable");
				return;
			}

			using GetDpiForWindow_t = UINT(WINAPI*)(HWND);
			UINT dpi = 0;
			HMODULE user32 = GetModuleHandleA("user32.dll");
			if (user32) {
				auto getDpiForWindow = reinterpret_cast<GetDpiForWindow_t>(
					GetProcAddress(user32, "GetDpiForWindow"));
				if (getDpiForWindow)
					dpi = getDpiForWindow(window);
			}

			char event[320] = {};
			sprintf_s(event,
				"event=monitor status=selected device=%s bounds=%ld,%ld,%ld,%ld work=%ld,%ld,%ld,%ld primary=%u dpi=%u",
				monitorInfo.szDevice,
				monitorInfo.rcMonitor.left, monitorInfo.rcMonitor.top,
				monitorInfo.rcMonitor.right, monitorInfo.rcMonitor.bottom,
				monitorInfo.rcWork.left, monitorInfo.rcWork.top,
				monitorInfo.rcWork.right, monitorInfo.rcWork.bottom,
				(monitorInfo.dwFlags & MONITORINFOF_PRIMARY) ? 1u : 0u,
				dpi);
			Diagnostics::WriteEvent(event);
		}

		void LogAdapterDetails(IDirect3D9* direct3D, UINT adapter) {
			if (adapterLogged || !direct3D)
				return;
			adapterLogged = true;
			D3DADAPTER_IDENTIFIER9 identifier = {};
			D3DDISPLAYMODE mode = {};
			const HRESULT identifierResult = direct3D->GetAdapterIdentifier(
				adapter, 0, &identifier);
			const HRESULT modeResult = direct3D->GetAdapterDisplayMode(adapter, &mode);
			char event[384] = {};
			sprintf_s(event,
				"event=d3d9-adapter status=%s ordinal=%u description=%s driver=%s desktop=%ux%u@%u format=%u",
				SUCCEEDED(identifierResult) && SUCCEEDED(modeResult)
					? "identified" : "partial",
				adapter,
				SUCCEEDED(identifierResult) ? identifier.Description : "unknown",
				SUCCEEDED(identifierResult) ? identifier.Driver : "unknown",
				SUCCEEDED(modeResult) ? mode.Width : 0,
				SUCCEEDED(modeResult) ? mode.Height : 0,
				SUCCEEDED(modeResult) ? mode.RefreshRate : 0,
				SUCCEEDED(modeResult) ? static_cast<unsigned>(mode.Format) : 0);
			Diagnostics::WriteEvent(event);
		}

		bool ReadResolution(const char* iniPath) {
			char value[64] = {};
			GetPrivateProfileStringA(
				"Render", "Resolution", "0x0", value, _countof(value), iniPath);
			char* separator = strchr(value, 'x');
			if (!separator)
				separator = strchr(value, 'X');
			if (!separator || separator == value || !separator[1])
				return false;

			*separator = '\0';
			char* widthEnd = nullptr;
			char* heightEnd = nullptr;
			const unsigned long width = strtoul(value, &widthEnd, 10);
			const unsigned long height = strtoul(separator + 1, &heightEnd, 10);
			while (widthEnd && *widthEnd && std::isspace(
				static_cast<unsigned char>(*widthEnd))) {
				++widthEnd;
			}
			while (heightEnd && *heightEnd && std::isspace(
				static_cast<unsigned char>(*heightEnd))) {
				++heightEnd;
			}
			if (!widthEnd || !heightEnd || widthEnd == value ||
				heightEnd == separator + 1 || *widthEnd || *heightEnd)
				return false;
			if (width == 0 && height == 0)
				return true;
			if (width < 320 || width > 8192 || height < 200 || height > 8192)
				return false;

			config.resolutionWidth = static_cast<uint32_t>(width);
			config.resolutionHeight = static_cast<uint32_t>(height);
			return true;
		}

		bool ReadMonitorSelection(const char* iniPath) {
			char value[32] = {};
			GetPrivateProfileStringA(
				"Window", "Monitor", "Auto", value, _countof(value), iniPath);
			char* begin = value;
			while (*begin && std::isspace(static_cast<unsigned char>(*begin)))
				++begin;
			char* end = begin + strlen(begin);
			while (end > begin &&
				std::isspace(static_cast<unsigned char>(end[-1]))) {
				--end;
			}
			*end = '\0';
			config.monitorIndex = 0;
			config.monitorDevice[0] = '\0';

			if (_stricmp(begin, "Auto") == 0) {
				config.monitorSelection = MonitorSelection::Automatic;
				return true;
			}
			if (_stricmp(begin, "Primary") == 0) {
				config.monitorSelection = MonitorSelection::Primary;
				return true;
			}

			char* numericEnd = nullptr;
			const unsigned long index = strtoul(begin, &numericEnd, 10);
			if (numericEnd && numericEnd != begin && !*numericEnd &&
				index >= 1 && index <= 32) {
				config.monitorSelection = MonitorSelection::Index;
				config.monitorIndex = static_cast<uint32_t>(index - 1);
				return true;
			}

			constexpr const char* kDevicePrefix = "\\\\.\\DISPLAY";
			constexpr const char* kShortDevicePrefix = "DISPLAY";
			const char* deviceNumber = nullptr;
			if (_strnicmp(begin, kDevicePrefix, strlen(kDevicePrefix)) == 0) {
				deviceNumber = begin + strlen(kDevicePrefix);
			}
			else if (_strnicmp(
					begin, kShortDevicePrefix, strlen(kShortDevicePrefix)) == 0) {
				deviceNumber = begin + strlen(kShortDevicePrefix);
			}
			if (deviceNumber && *deviceNumber) {
				bool numeric = true;
				for (const char* character = deviceNumber; *character; ++character) {
					if (!std::isdigit(static_cast<unsigned char>(*character))) {
						numeric = false;
						break;
					}
				}
				const bool fits = strlen(kDevicePrefix) + strlen(deviceNumber) <
					_countof(config.monitorDevice);
				if (numeric && fits && sprintf_s(
						config.monitorDevice, "\\\\.\\DISPLAY%s", deviceNumber) > 0) {
					config.monitorSelection = MonitorSelection::Device;
					return true;
				}
			}
			config.monitorSelection = MonitorSelection::Automatic;
			config.monitorIndex = 0;
			config.monitorDevice[0] = '\0';
			return false;
		}

		void ResolveInternalResolution(uint32_t baseWidth, uint32_t baseHeight) {
			if (resolutionResolved)
				return;

			if (config.resolutionWidth && config.resolutionHeight) {
				baseWidth = config.resolutionWidth;
				baseHeight = config.resolutionHeight;
			}

			if (!baseWidth || !baseHeight) {
				baseWidth = static_cast<uint32_t>(GetSystemMetrics(SM_CXSCREEN));
				baseHeight = static_cast<uint32_t>(GetSystemMetrics(SM_CYSCREEN));
			}

			internalWidth = std::clamp<uint32_t>(baseWidth, 320, 8192);
			internalHeight = std::clamp<uint32_t>(baseHeight, 200, 8192);
			internalWidth &= ~1u;
			internalHeight &= ~1u;
			resolutionResolved = true;

			char event[192] = {};
			sprintf_s(event,
				"event=render-resolution status=resolved base=%lux%lu internal=%lux%lu",
				static_cast<unsigned long>(baseWidth),
				static_cast<unsigned long>(baseHeight),
				static_cast<unsigned long>(internalWidth),
				static_cast<unsigned long>(internalHeight));
			Diagnostics::WriteEvent(event);
		}

		bool HasResolutionOverride() {
			return config.resolutionWidth && config.resolutionHeight;
		}

		bool NeedsD3DOverride() {
			return config.borderless || HasResolutionOverride();
		}

		bool IsDisplayResolutionKey(
			LPCSTR section, LPCSTR key, bool& isWidth) {
			if (!section || !key || _stricmp(section, "Display") != 0)
				return false;
			if (_stricmp(key, "iSize W") == 0) {
				isWidth = true;
				return true;
			}
			if (_stricmp(key, "iSize H") == 0) {
				isWidth = false;
				return true;
			}
			return false;
		}

		bool IsDisplayFullscreenKey(LPCSTR section, LPCSTR key) {
			return section && key &&
				_stricmp(section, "Display") == 0 &&
				_stricmp(key, "bFull Screen") == 0;
		}

		void LogFullscreenPreferenceOverride(
			uint32_t originalValue, const char* source) {
			if (fullscreenPreferenceLogged)
				return;
			fullscreenPreferenceLogged = true;

			char event[192] = {};
			sprintf_s(event,
				"event=fullscreen-preference source=%s original=%lu override=0 reason=borderless",
				source, static_cast<unsigned long>(originalValue));
			Diagnostics::WriteEvent(event);
		}

		struct EngineSetting {
			void** vtable;
			union {
				uint32_t unsignedValue;
				int32_t integerValue;
				float floatValue;
				char* stringValue;
			} data;
			const char* name;
		};

		static_assert(sizeof(EngineSetting) == 0x0C,
			"Unexpected engine setting layout");

		bool ValidateEngineSetting(
			EngineSetting* setting, const char* expectedName) {
			return setting && setting->name && expectedName &&
				_stricmp(setting->name, expectedName) == 0;
		}

		void SynchronizeStartupDisplaySettings() {
			auto* width = reinterpret_cast<EngineSetting*>(
				kResolutionWidthSetting);
			auto* height = reinterpret_cast<EngineSetting*>(
				kResolutionHeightSetting);
			auto* fullscreen = reinterpret_cast<EngineSetting*>(
				kFullscreenSetting);
			const bool resolutionSettingsValid =
				ValidateEngineSetting(width, "iSize W:Display") &&
				ValidateEngineSetting(height, "iSize H:Display");
			const bool fullscreenSettingValid =
				ValidateEngineSetting(fullscreen, "bFull Screen:Display");

			if ((HasResolutionOverride() && !resolutionSettingsValid) ||
				(config.borderless && !fullscreenSettingValid)) {
				Diagnostics::WriteEvent(
					"event=startup-display-settings status=rejected reason=setting-signature");
				return;
			}

			const uint32_t previousWidth = resolutionSettingsValid
				? width->data.unsignedValue : 0;
			const uint32_t previousHeight = resolutionSettingsValid
				? height->data.unsignedValue : 0;
			const uint32_t previousFullscreen = fullscreenSettingValid
				? fullscreen->data.unsignedValue : 0;
			if (HasResolutionOverride()) {
				width->data.unsignedValue = config.resolutionWidth;
				height->data.unsignedValue = config.resolutionHeight;
			}
			if (config.borderless)
				fullscreen->data.unsignedValue = 0;

			if (!startupSettingsSynchronized) {
				startupSettingsSynchronized = true;
				char event[320] = {};
				sprintf_s(event,
					"event=startup-display-settings status=synchronized previous=%lux%lu fullscreen=%lu internal=%lux%lu windowed=%u",
					static_cast<unsigned long>(previousWidth),
					static_cast<unsigned long>(previousHeight),
					static_cast<unsigned long>(previousFullscreen),
					static_cast<unsigned long>(config.resolutionWidth),
					static_cast<unsigned long>(config.resolutionHeight),
					config.borderless ? 1u : 0u);
				Diagnostics::WriteEvent(event);
			}
		}

		bool __cdecl StartupSettingsProcessorHook() {
			const bool result = originalStartupSettingsProcessor
				? originalStartupSettingsProcessor()
				: false;
			SynchronizeStartupDisplaySettings();
			return result;
		}
		void ResolvePreferenceResolution(LPCSTR fileName) {
			if (resolutionResolved)
				return;
			if (config.resolutionWidth && config.resolutionHeight) {
				ResolveInternalResolution(
					config.resolutionWidth, config.resolutionHeight);
				return;
			}

			const uint32_t baseWidth = originalGetPrivateProfileIntA(
				"Display", "iSize W", 0, fileName);
			const uint32_t baseHeight = originalGetPrivateProfileIntA(
				"Display", "iSize H", 0, fileName);
			ResolveInternalResolution(baseWidth, baseHeight);
		}

		void LogPreferenceOverride(
			bool isWidth, uint32_t originalValue, const char* source) {
			bool& logged = isWidth
				? resolutionPreferenceWidthLogged
				: resolutionPreferenceHeightLogged;
			if (logged)
				return;
			logged = true;

			char event[192] = {};
			sprintf_s(event,
				"event=resolution-preference source=%s key=%s original=%lu override=%lu",
				source,
				isWidth ? "width" : "height",
				static_cast<unsigned long>(originalValue),
				static_cast<unsigned long>(
					isWidth ? internalWidth : internalHeight));
			Diagnostics::WriteEvent(event);
		}

		UINT WINAPI GetPrivateProfileIntAHook(
			LPCSTR section, LPCSTR key, INT defaultValue, LPCSTR fileName) {
			const UINT originalValue = originalGetPrivateProfileIntA(
				section, key, defaultValue, fileName);
			if (!INIUtils::IsFalloutPrefsPath(fileName))
				return originalValue;
			if (config.borderless && IsDisplayFullscreenKey(section, key)) {
				LogFullscreenPreferenceOverride(
					originalValue, "GetPrivateProfileIntA");
				return 0;
			}
			bool isWidth = false;
			if (!HasResolutionOverride() ||
				!IsDisplayResolutionKey(section, key, isWidth))
				return originalValue;

			ResolvePreferenceResolution(fileName);
			LogPreferenceOverride(isWidth, originalValue,
				"GetPrivateProfileIntA");
			return isWidth ? internalWidth : internalHeight;
		}

		DWORD WINAPI GetPrivateProfileStringAHook(
			LPCSTR section, LPCSTR key, LPCSTR defaultValue, LPSTR returnedString,
			DWORD size, LPCSTR fileName) {
			if (!INIUtils::IsFalloutPrefsPath(fileName)) {
				return originalGetPrivateProfileStringA(
					section, key, defaultValue, returnedString, size, fileName);
			}
			if (config.borderless && IsDisplayFullscreenKey(section, key)) {
				const UINT originalValue = originalGetPrivateProfileIntA(
					section, key, 0, fileName);
				if (!returnedString || !size)
					return 0;
				const int written = _snprintf_s(
					returnedString, size, _TRUNCATE, "0");
				LogFullscreenPreferenceOverride(
					originalValue, "GetPrivateProfileStringA");
				return written < 0
					? static_cast<DWORD>(strlen(returnedString))
					: static_cast<DWORD>(written);
			}
			bool isWidth = false;
			if (!HasResolutionOverride() ||
				!IsDisplayResolutionKey(section, key, isWidth)) {
				return originalGetPrivateProfileStringA(
					section, key, defaultValue, returnedString, size, fileName);
			}

			const UINT originalValue = originalGetPrivateProfileIntA(
				section, key, 0, fileName);
			ResolvePreferenceResolution(fileName);
			if (!returnedString || !size)
				return 0;

			const int written = _snprintf_s(
				returnedString, size, _TRUNCATE, "%lu",
				static_cast<unsigned long>(
					isWidth ? internalWidth : internalHeight));
			LogPreferenceOverride(isWidth, originalValue,
				"GetPrivateProfileStringA");
			return written < 0
				? static_cast<DWORD>(strlen(returnedString))
				: static_cast<DWORD>(written);
		}

		struct MonitorSearchContext {
			MonitorSelection selection = MonitorSelection::Automatic;
			uint32_t requestedIndex = 0;
			uint32_t currentIndex = 0;
			const char* requestedDevice = nullptr;
			HMONITOR result = nullptr;
		};

		BOOL CALLBACK FindConfiguredMonitor(
			HMONITOR monitor, HDC, LPRECT, LPARAM parameter) {
			auto* context = reinterpret_cast<MonitorSearchContext*>(parameter);
			if (!context)
				return FALSE;

			bool matches = context->selection == MonitorSelection::Index &&
				context->currentIndex == context->requestedIndex;
			if (context->selection == MonitorSelection::Primary ||
				context->selection == MonitorSelection::Device) {
				MONITORINFOEXA monitorInfo = {};
				monitorInfo.cbSize = sizeof(monitorInfo);
				if (GetMonitorInfoA(monitor, &monitorInfo)) {
					matches = context->selection == MonitorSelection::Primary
						? (monitorInfo.dwFlags & MONITORINFOF_PRIMARY) != 0
						: context->requestedDevice &&
							_stricmp(
								monitorInfo.szDevice,
								context->requestedDevice) == 0;
				}
			}
			if (matches) {
				context->result = monitor;
				return FALSE;
			}
			++context->currentIndex;
			return TRUE;
		}

		HMONITOR GetTargetMonitor(int x, int y, int width, int height) {
			if (config.monitorSelection != MonitorSelection::Automatic) {
				MonitorSearchContext context = {};
				context.selection = config.monitorSelection;
				context.requestedIndex = config.monitorIndex;
				context.requestedDevice = config.monitorDevice;
				EnumDisplayMonitors(
					nullptr, nullptr, FindConfiguredMonitor,
					reinterpret_cast<LPARAM>(&context));
				if (context.result)
					return context.result;
				if (!monitorFallbackLogged) {
					monitorFallbackLogged = true;
					char requested[64] = {};
					if (config.monitorSelection == MonitorSelection::Index) {
						sprintf_s(requested, "index-%lu",
							static_cast<unsigned long>(config.monitorIndex + 1));
					}
					else if (config.monitorSelection == MonitorSelection::Device) {
						sprintf_s(requested, "device-%s", config.monitorDevice);
					}
					else {
						strcpy_s(requested, "primary");
					}
					char event[192] = {};
					sprintf_s(event,
						"event=monitor-selection status=fallback requested=%s reason=not-found",
						requested);
					Diagnostics::WriteEvent(event);
				}
			}
			if (x == CW_USEDEFAULT || y == CW_USEDEFAULT)
				return MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);

			const RECT desired = {
				x,
				y,
				x + (width > 0 ? width : 1),
				y + (height > 0 ? height : 1)
			};
			return MonitorFromRect(&desired, MONITOR_DEFAULTTOPRIMARY);
		}

		bool GetOutputBounds(
			int x, int y, int width, int height, RECT& output) {
			MONITORINFO monitorInfo = {};
			monitorInfo.cbSize = sizeof(monitorInfo);
			if (!GetMonitorInfoA(
					GetTargetMonitor(x, y, width, height), &monitorInfo)) {
				return false;
			}
			output = config.useWorkArea
				? monitorInfo.rcWork
				: monitorInfo.rcMonitor;
			return true;
		}

		struct MonitorInventoryContext {
			const char* reason = nullptr;
			uint32_t count = 0;
		};

		BOOL CALLBACK LogEnumeratedMonitor(
			HMONITOR monitor, HDC, LPRECT, LPARAM parameter) {
			auto* context = reinterpret_cast<MonitorInventoryContext*>(parameter);
			if (!context)
				return FALSE;

			MONITORINFOEXA monitorInfo = {};
			monitorInfo.cbSize = sizeof(monitorInfo);
			if (GetMonitorInfoA(monitor, &monitorInfo)) {
				char event[384] = {};
				sprintf_s(event,
					"event=monitor-inventory reason=%s index=%lu device=%s bounds=%ld,%ld,%ld,%ld work=%ld,%ld,%ld,%ld primary=%u",
					context->reason ? context->reason : "unknown",
					static_cast<unsigned long>(context->count + 1),
					monitorInfo.szDevice,
					monitorInfo.rcMonitor.left, monitorInfo.rcMonitor.top,
					monitorInfo.rcMonitor.right, monitorInfo.rcMonitor.bottom,
					monitorInfo.rcWork.left, monitorInfo.rcWork.top,
					monitorInfo.rcWork.right, monitorInfo.rcWork.bottom,
					(monitorInfo.dwFlags & MONITORINFOF_PRIMARY) ? 1u : 0u);
				Diagnostics::WriteEvent(event);
			}
			++context->count;
			return TRUE;
		}

		void LogMonitorInventory(const char* reason) {
			MonitorInventoryContext context = {};
			context.reason = reason;
			const BOOL enumerated = EnumDisplayMonitors(
				nullptr, nullptr, LogEnumeratedMonitor,
				reinterpret_cast<LPARAM>(&context));
			char event[160] = {};
			sprintf_s(event,
				"event=monitor-inventory-summary reason=%s status=%s count=%lu",
				reason ? reason : "unknown",
				enumerated ? "complete" : "failed",
				static_cast<unsigned long>(context.count));
			Diagnostics::WriteEvent(event);
		}

		void LogAspectRatio(uint32_t outputWidth, uint32_t outputHeight) {
			if (!config.borderlessUpscale || !internalWidth || !internalHeight ||
				!outputWidth || !outputHeight)
				return;
			if (lastAspectInternalWidth == internalWidth &&
				lastAspectInternalHeight == internalHeight &&
				lastAspectOutputWidth == outputWidth &&
				lastAspectOutputHeight == outputHeight)
				return;

			lastAspectInternalWidth = internalWidth;
			lastAspectInternalHeight = internalHeight;
			lastAspectOutputWidth = outputWidth;
			lastAspectOutputHeight = outputHeight;
			const bool matched = Geometry::AspectRatiosMatch(
				internalWidth, internalHeight, outputWidth, outputHeight);
			char event[224] = {};
			sprintf_s(event,
				"event=aspect-ratio status=%s internal=%lux%lu output=%lux%lu action=%s",
				matched ? "matched" : "warning",
				static_cast<unsigned long>(internalWidth),
				static_cast<unsigned long>(internalHeight),
				static_cast<unsigned long>(outputWidth),
				static_cast<unsigned long>(outputHeight),
				matched ? "none" : "stretch-expected");
			Diagnostics::WriteEvent(event);
		}

		void MakeBorderlessStyle(DWORD& style, DWORD& exStyle) {
			style &= WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
			style |= WS_POPUP;
			exStyle &= ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE |
				WS_EX_CLIENTEDGE | WS_EX_STATICEDGE);
			exStyle |= WS_EX_APPWINDOW;
		}

		bool SetWindowValue(
			HWND window, int index, LONG_PTR value, DWORD& error) {
			SetLastError(ERROR_SUCCESS);
			const LONG_PTR previous = SetWindowLongPtrA(window, index, value);
			error = GetLastError();
			return previous != 0 || error == ERROR_SUCCESS;
		}

		bool ApplyBorderlessWindow(HWND window, const char* reason) {
			if (!window)
				return false;

			const DWORD previousStyle = static_cast<DWORD>(
				GetWindowLongPtrA(window, GWL_STYLE));
			const DWORD previousExStyle = static_cast<DWORD>(
				GetWindowLongPtrA(window, GWL_EXSTYLE));
			DWORD desiredStyle = previousStyle;
			DWORD desiredExStyle = previousExStyle;
			MakeBorderlessStyle(desiredStyle, desiredExStyle);

			DWORD styleError = ERROR_SUCCESS;
			DWORD exStyleError = ERROR_SUCCESS;
			if (previousStyle != desiredStyle) {
				(void)SetWindowValue(window, GWL_STYLE,
					static_cast<LONG_PTR>(desiredStyle), styleError);
			}
			if (previousExStyle != desiredExStyle) {
				(void)SetWindowValue(window, GWL_EXSTYLE,
					static_cast<LONG_PTR>(desiredExStyle), exStyleError);
			}

			RECT before = {};
			if (!GetWindowRect(window, &before)) {
				Diagnostics::WriteEvent(
					"event=window-borderless-apply status=failed reason=get-window-rect");
				return false;
			}
			RECT target = before;
			const int currentWidth = before.right - before.left;
			const int currentHeight = before.bottom - before.top;
			if (config.borderlessUpscale || config.sizeToMonitor) {
				(void)GetOutputBounds(
					before.left, before.top, currentWidth, currentHeight, target);
			}
			else if (internalWidth && internalHeight) {
				target.right = target.left + static_cast<LONG>(internalWidth);
				target.bottom = target.top + static_cast<LONG>(internalHeight);
			}

			SetLastError(ERROR_SUCCESS);
			const bool positionApplied = SetWindowPos(
				window, nullptr, target.left, target.top,
				target.right - target.left, target.bottom - target.top,
				SWP_FRAMECHANGED | SWP_NOSENDCHANGING | SWP_NOACTIVATE |
					SWP_NOOWNERZORDER | SWP_NOZORDER) != FALSE;
			const DWORD positionError = positionApplied
				? ERROR_SUCCESS : GetLastError();

			RECT after = {};
			const bool haveAfter = GetWindowRect(window, &after) != FALSE;
			const DWORD finalStyle = static_cast<DWORD>(
				GetWindowLongPtrA(window, GWL_STYLE));
			const DWORD finalExStyle = static_cast<DWORD>(
				GetWindowLongPtrA(window, GWL_EXSTYLE));
			const bool finalMatches = haveAfter && EqualRect(&after, &target) &&
				finalStyle == desiredStyle && finalExStyle == desiredExStyle;
			// SetWindowLongPtr can dispatch nested window messages which overwrite
			// last-error even when a zero-valued previous style was returned on
			// success. The queried final styles are authoritative here.
			const bool callsSucceeded = positionApplied && haveAfter;

			char event[512] = {};
			sprintf_s(event,
				"event=window-borderless-apply status=%s reason=%s style=%08lX->%08lX exstyle=%08lX->%08lX before=%ld,%ld,%ld,%ld target=%ld,%ld,%ld,%ld after=%ld,%ld,%ld,%ld errors=%lu,%lu,%lu",
				!callsSucceeded ? "failed" : finalMatches ? "applied" : "mismatch",
				reason ? reason : "unknown",
				static_cast<unsigned long>(previousStyle),
				static_cast<unsigned long>(finalStyle),
				static_cast<unsigned long>(previousExStyle),
				static_cast<unsigned long>(finalExStyle),
				before.left, before.top, before.right, before.bottom,
				target.left, target.top, target.right, target.bottom,
				after.left, after.top, after.right, after.bottom,
				static_cast<unsigned long>(styleError),
				static_cast<unsigned long>(exStyleError),
				static_cast<unsigned long>(positionError));
			Diagnostics::WriteEvent(event);
			return callsSucceeded && finalMatches;
		}

		bool __cdecl ForceWindowedHook() {
			return false;
		}

		void ApplyPresentationParameters(D3DPRESENT_PARAMETERS* parameters) {
			if (!parameters)
				return;

			ResolveInternalResolution(
				parameters->BackBufferWidth, parameters->BackBufferHeight);
			if (HasResolutionOverride()) {
				const bool preferenceObserved =
					resolutionPreferenceWidthLogged &&
					resolutionPreferenceHeightLogged;
				const Resolution::Decision nextDecision = Resolution::Decide(
					preferenceObserved,
					parameters->BackBufferWidth, parameters->BackBufferHeight,
					internalWidth, internalHeight);
				const bool changed = !resolutionDecisionKnown ||
					nextDecision != resolutionDecision ||
					parameters->BackBufferWidth != lastConsistencyWidth ||
					parameters->BackBufferHeight != lastConsistencyHeight;
				resolutionDecision = nextDecision;
				resolutionDecisionKnown = true;
				lastConsistencyWidth = parameters->BackBufferWidth;
				lastConsistencyHeight = parameters->BackBufferHeight;
				if (changed) {
					char event[224] = {};
					sprintf_s(event,
						"event=resolution-consistency status=%s preferences=%u requested=%ux%u internal=%lux%lu",
						nextDecision == Resolution::Decision::Consistent
							? "consistent"
							: nextDecision == Resolution::Decision::Corrected
								? "corrected"
								: "failed-closed",
						preferenceObserved ? 1u : 0u,
						parameters->BackBufferWidth,
						parameters->BackBufferHeight,
						static_cast<unsigned long>(internalWidth),
						static_cast<unsigned long>(internalHeight));
					Diagnostics::WriteEvent(event);
				}
			}
			if (config.borderless) {
				parameters->Windowed = TRUE;
				parameters->FullScreen_RefreshRateInHz = 0;
			}
			if (HasResolutionOverride() &&
				Resolution::CanApply(resolutionDecision)) {
				parameters->BackBufferWidth = internalWidth;
				parameters->BackBufferHeight = internalHeight;
			}
		}

		bool GetClientScreenBounds(HWND window, RECT& bounds) {
			if (!window || !originalGetClientRect ||
				!originalGetClientRect(window, &bounds))
				return false;
			POINT topLeft = { bounds.left, bounds.top };
			if (!ClientToScreen(window, &topLeft))
				return false;
			OffsetRect(
				&bounds, topLeft.x - bounds.left, topLeft.y - bounds.top);
			return true;
		}

		bool RectanglesNearlyEqual(
			const RECT& left, const RECT& right, LONG tolerance) {
			return Geometry::RectanglesNearlyEqual(
				{ left.left, left.top, left.right, left.bottom },
				{ right.left, right.top, right.right, right.bottom },
				tolerance);
		}

		void UpdateCursorClip(HWND window, bool active, bool force = false) {
			if (!config.lockCursor || !originalGetClientRect)
				return;

			if (!active) {
				if (cursorFocusState == 0)
					return;
				ClipCursor(nullptr);
				if (GetCapture() == window)
					ReleaseCapture();
				cursorFocusState = 0;
				cursorRecoveryLogged = false;
				Diagnostics::WriteEvent(
					"event=window-focus status=inactive cursor=released");
				return;
			}

			if (GetForegroundWindow() != window ||
				(cursorFocusState == 1 && !force))
				return;

			RECT client = {};
			if (!GetClientScreenBounds(window, client))
				return;

			if (ClipCursor(&client) && cursorFocusState != 1) {
				cursorFocusState = 1;
				Diagnostics::WriteEvent(
					"event=window-focus status=active cursor=confined");
			}
		}

		void AuditCursorClip() {
			if (!config.lockCursor || !config.cursorLockRecovery || !mainWindow ||
				GetForegroundWindow() != mainWindow)
				return;

			const DWORD now = GetTickCount();
			if (now - lastCursorRecoveryTick <
				kCursorRecoveryIntervalMilliseconds)
				return;
			lastCursorRecoveryTick = now;

			RECT expected = {};
			if (!GetClientScreenBounds(mainWindow, expected))
				return;
			RECT observed = {};
			if (GetClipCursor(&observed) &&
				RectanglesNearlyEqual(expected, observed, 1)) {
				cursorFocusState = 1;
				return;
			}

			if (ClipCursor(&expected)) {
				cursorFocusState = 1;
				if (!cursorRecoveryLogged) {
					cursorRecoveryLogged = true;
					char event[256] = {};
					sprintf_s(event,
						"event=cursor-lock status=recovered reason=clip-mismatch expected=%ld,%ld,%ld,%ld observed=%ld,%ld,%ld,%ld",
						expected.left, expected.top, expected.right, expected.bottom,
						observed.left, observed.top, observed.right, observed.bottom);
					Diagnostics::WriteEvent(event);
				}
			}
		}

		void FormatOutputRefreshReasons(
			uint32_t reasons, char* output, size_t outputSize) {
			if (!output || !outputSize)
				return;
			output[0] = '\0';
			if (reasons & kOutputRefreshDisplayChange)
				strcat_s(output, outputSize, "display-change+");
			if (reasons & kOutputRefreshDpiChange)
				strcat_s(output, outputSize, "dpi-change+");
			if (reasons & kOutputRefreshWorkArea)
				strcat_s(output, outputSize, "work-area+");
			const size_t length = strlen(output);
			if (length)
				output[length - 1] = '\0';
			else
				strcpy_s(output, outputSize, "unknown");
		}

		void RefreshWindowOutput(uint32_t reasons) {
			if (!mainWindow ||
				!(config.borderlessUpscale || config.sizeToMonitor))
				return;

			char reason[64] = {};
			FormatOutputRefreshReasons(reasons, reason, _countof(reason));
			RECT current = {};
			if (!GetWindowRect(mainWindow, &current)) {
				Diagnostics::WriteEvent(
					"event=window-output-refresh status=failed reason=get-window-rect");
				return;
			}
			RECT output = {};
			const int currentWidth = current.right - current.left;
			const int currentHeight = current.bottom - current.top;
			if (!GetOutputBounds(
					current.left, current.top, currentWidth, currentHeight, output)) {
				Diagnostics::WriteEvent(
					"event=window-output-refresh status=failed reason=get-monitor-bounds");
				return;
			}

			const bool changed = !EqualRect(&current, &output);
			bool applied = true;
			if (changed) {
				applied = SetWindowPos(
					mainWindow, nullptr, output.left, output.top,
					output.right - output.left, output.bottom - output.top,
					SWP_FRAMECHANGED | SWP_NOSENDCHANGING | SWP_NOACTIVATE |
						SWP_NOOWNERZORDER | SWP_NOZORDER) != FALSE;
			}

			char event[320] = {};
			sprintf_s(event,
				"event=window-output-refresh status=%s reason=%s previous=%ld,%ld,%ld,%ld output=%ld,%ld,%ld,%ld d3d-reset=not-requested",
				applied ? (changed ? "applied" : "unchanged") : "failed",
				reason,
				current.left, current.top, current.right, current.bottom,
				output.left, output.top, output.right, output.bottom);
			Diagnostics::WriteEvent(event);
			if (!applied)
				return;

			LogMonitorDetails(mainWindow);
			LogAspectRatio(
				static_cast<uint32_t>(output.right - output.left),
				static_cast<uint32_t>(output.bottom - output.top));
			UpdateCursorClip(mainWindow, true, true);
		}

		void ScheduleOutputRefresh(HWND window, uint32_t reason) {
			outputRefreshReasons |= reason;
			if (outputRefreshPending)
				return;
			if (PostMessageA(window, kRefreshOutputMessage, 0, 0))
				outputRefreshPending = true;
		}

		LRESULT CALLBACK MainWindowProc(
			HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
			if (message == kRefreshOutputMessage) {
				const uint32_t reasons = outputRefreshReasons;
				outputRefreshReasons = 0;
				outputRefreshPending = false;
				monitorFallbackLogged = false;
				LogMonitorInventory("topology-change");
				RefreshWindowOutput(reasons);
				return 0;
			}

			const bool altF4Pressed = message == WM_SYSKEYDOWN &&
				wParam == VK_F4 && (lParam & (1L << 29));
			const bool closeRequested = message == WM_SYSCOMMAND &&
				(wParam & 0xFFF0) == SC_CLOSE;
			if (config.fastExit && (altF4Pressed || closeRequested)) {
				Diagnostics::WriteEvent(
					"event=window-close action=fast-exit source=alt-f4-or-system-close");
				ClipCursor(nullptr);
				if (GetCapture() == window)
					ReleaseCapture();
				ExitProcess(0);
			}

			if (config.preventMinimize && message == WM_SYSCOMMAND &&
				(wParam & 0xFFF0) == SC_MINIMIZE) {
				Diagnostics::WriteEvent(
					"event=window-minimize status=blocked source=system-command");
				return 0;
			}
			if (config.preventMinimize && message == WM_SIZE &&
				wParam == SIZE_MINIMIZED) {
				ShowWindowAsync(window, SW_RESTORE);
				return 0;
			}

			const bool losingFocus = config.runInBackground &&
				((message == WM_ACTIVATEAPP && !wParam) ||
				 (message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) ||
				 message == WM_KILLFOCUS);
			if (losingFocus) {
				UpdateCursorClip(window, false);
				if (GameState* main = GameState::GetSingleton())
					main->bGameActive = true;
				if (!focusSuppressionLogged) {
					focusSuppressionLogged = true;
					Diagnostics::WriteEvent(
						"event=window-focus status=inactive game-notified=0 reason=run-in-background");
				}
				return DefWindowProcA(window, message, wParam, lParam);
			}

			if (message == WM_KILLFOCUS || message == WM_DESTROY ||
				(message == WM_ACTIVATEAPP && !wParam) ||
				(message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE)) {
				UpdateCursorClip(window, false);
			}

			const LRESULT result = originalWindowProc
				? CallWindowProcA(originalWindowProc, window, message, wParam, lParam)
				: DefWindowProcA(window, message, wParam, lParam);

			if (message == WM_SETFOCUS ||
				(message == WM_ACTIVATEAPP && wParam) ||
				(message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE &&
					!HIWORD(wParam))) {
				UpdateCursorClip(window, true);
			}
			else if (message == WM_MOVE || message == WM_SIZE ||
				message == WM_WINDOWPOSCHANGED) {
				UpdateCursorClip(window, true, true);
			}

			if (message == WM_DISPLAYCHANGE) {
				ScheduleOutputRefresh(window, kOutputRefreshDisplayChange);
			}
			else if (message == WM_DPICHANGED) {
				ScheduleOutputRefresh(window, kOutputRefreshDpiChange);
			}
			else if (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA) {
				ScheduleOutputRefresh(window, kOutputRefreshWorkArea);
			}

			if (config.runInBackground &&
				(message == WM_ACTIVATEAPP || message == WM_ACTIVATE ||
				 message == WM_KILLFOCUS)) {
				if (GameState* main = GameState::GetSingleton())
					main->bGameActive = true;
			}
			return result;
		}

		bool FinalizeMainWindow(HWND window) {
			if (!window || mainWindow)
				return mainWindow == window;

			SetLastError(ERROR_SUCCESS);
			WNDPROC previousWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrA(
				window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(MainWindowProc)));
			if (!previousWindowProc) {
				const DWORD error = GetLastError();
				char failure[160] = {};
				sprintf_s(failure,
					"event=window-subclass status=failed error=%lu",
					static_cast<unsigned long>(error));
				Diagnostics::WriteEvent(failure);
				windowHookInstalled = false;
				return false;
			}
			originalWindowProc = previousWindowProc;
			mainWindow = window;
			UpdateCursorClip(window, true);
			RECT rect = {};
			GetWindowRect(window, &rect);
			char event[224] = {};
			sprintf_s(event,
				"event=window-created status=ready mode=borderless physical=%ldx%ld position=%ld,%ld internal=%lux%lu",
				rect.right - rect.left, rect.bottom - rect.top,
				rect.left, rect.top,
				static_cast<unsigned long>(internalWidth),
				static_cast<unsigned long>(internalHeight));
			Diagnostics::WriteEvent(event);
			LogMonitorDetails(window);
			LogAspectRatio(
				static_cast<uint32_t>(rect.right - rect.left),
				static_cast<uint32_t>(rect.bottom - rect.top));
			return true;
		}

		HWND GetTopLevelWindow(HWND window) {
			if (!window)
				return nullptr;

			HWND root = GetAncestor(window, GA_ROOT);
			return root && IsWindow(root) ? root : window;
		}

		bool ResizeRenderChildToOutput(
			HWND renderWindow, HWND outputWindow, const char* reason) {
			if (!config.borderlessUpscale || !renderWindow || !outputWindow ||
				renderWindow == outputWindow)
				return true;

			RECT outputClient = {};
			if (!GetClientRect(outputWindow, &outputClient)) {
				Diagnostics::WriteEvent(
					"event=render-child-resize status=failed reason=get-output-client");
				return false;
			}
			const int width = outputClient.right - outputClient.left;
			const int height = outputClient.bottom - outputClient.top;
			if (width <= 0 || height <= 0) {
				Diagnostics::WriteEvent(
					"event=render-child-resize status=failed reason=empty-output-client");
				return false;
			}

			const bool applied = SetWindowPos(
				renderWindow, nullptr, 0, 0, width, height,
				SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOZORDER) != FALSE;
			const DWORD positionError = applied ? ERROR_SUCCESS : GetLastError();
			RECT renderClient = {};
			const bool measured = GetClientRect(renderWindow, &renderClient) != FALSE;
			const bool finalMatches = applied && measured &&
				renderClient.right - renderClient.left == width &&
				renderClient.bottom - renderClient.top == height;
			char event[320] = {};
			sprintf_s(event,
				"event=render-child-resize status=%s reason=%s target=%dx%d actual=%ldx%ld error=%lu",
				finalMatches ? "applied" : "failed",
				reason ? reason : "unknown", width, height,
				renderClient.right - renderClient.left,
				renderClient.bottom - renderClient.top,
				static_cast<unsigned long>(positionError));
			Diagnostics::WriteEvent(event);
			return finalMatches;
		}

		void ConvertExistingWindow(HWND window) {
			if (!window)
				return;

			deviceWindow = window;
			if (mainWindow)
				return;

			HWND outputWindow = GetTopLevelWindow(window);
			const DWORD renderStyle = static_cast<DWORD>(
				GetWindowLongPtrA(window, GWL_STYLE));
			const DWORD outputStyle = static_cast<DWORD>(
				GetWindowLongPtrA(outputWindow, GWL_STYLE));
			char event[256] = {};
			sprintf_s(event,
				"event=window-target render=%p output=%p relation=%s render-style=%08lX output-style=%08lX",
				reinterpret_cast<void*>(window),
				reinterpret_cast<void*>(outputWindow),
				window == outputWindow ? "same" : "root-ancestor",
				static_cast<unsigned long>(renderStyle),
				static_cast<unsigned long>(outputStyle));
			Diagnostics::WriteEvent(event);

			(void)ApplyBorderlessWindow(outputWindow, "d3d-discovery");
			(void)ResizeRenderChildToOutput(
				window, outputWindow, "d3d-discovery");
			FinalizeMainWindow(outputWindow);
		}

		HWND WINAPI CreateWindowExAHook(
			DWORD exStyle, LPCSTR className, LPCSTR windowName, DWORD style,
			int x, int y, int width, int height, HWND parent, HMENU menu,
			HINSTANCE instance, LPVOID parameter) {
			const bool isMainWindow = !mainWindow && !parent &&
				!(style & WS_CHILD) && (style & WS_CAPTION);
			if (isMainWindow) {
				ResolveInternalResolution(
					width > 0 ? static_cast<uint32_t>(width) : 0,
					height > 0 ? static_cast<uint32_t>(height) : 0);
				MakeBorderlessStyle(style, exStyle);

				if (config.borderlessUpscale || config.sizeToMonitor) {
					RECT output = {};
					if (GetOutputBounds(x, y, width, height, output)) {
						x = output.left;
						y = output.top;
						width = output.right - output.left;
						height = output.bottom - output.top;
					}
				}
				else {
					width = static_cast<int>(internalWidth);
					height = static_cast<int>(internalHeight);
				}
			}

			HWND window = originalCreateWindowExA(
				exStyle, className, windowName, style, x, y, width, height,
				parent, menu, instance, parameter);
			if (isMainWindow && window)
				FinalizeMainWindow(window);
			return window;
		}

		BOOL WINAPI GetClientRectHook(HWND window, LPRECT rect) {
			if (config.borderlessUpscale &&
				(!HasResolutionOverride() ||
					Resolution::CanApply(resolutionDecision)) &&
				(window == mainWindow || window == deviceWindow) && rect &&
				internalWidth && internalHeight) {
				rect->left = 0;
				rect->top = 0;
				rect->right = static_cast<LONG>(internalWidth);
				rect->bottom = static_cast<LONG>(internalHeight);
				return TRUE;
			}
			return originalGetClientRect(window, rect);
		}

		HRESULT STDMETHODCALLTYPE ResetDeviceHook(
			IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
			ResetDevice_t original = GetOriginalResetDevice(device);
			if (!original) {
				Diagnostics::WriteEvent(
					"event=d3d9-reset status=failed-closed reason=missing-vtable-record");
				return D3DERR_INVALIDCALL;
			}
			ApplyPresentationParameters(parameters);
			const HRESULT result = original(device, parameters);
			if (SUCCEEDED(result) && config.borderless && mainWindow) {
				(void)ApplyBorderlessWindow(mainWindow, "post-d3d-reset");
				(void)ResizeRenderChildToOutput(
					deviceWindow, mainWindow, "post-d3d-reset");
			}
			char event[160] = {};
			sprintf_s(event,
				"event=d3d9-reset result=%08lX backbuffer=%ux%u windowed=%u interval=%u",
				static_cast<unsigned long>(result),
				parameters ? parameters->BackBufferWidth : 0,
				parameters ? parameters->BackBufferHeight : 0,
				parameters ? parameters->Windowed : 0,
				parameters ? parameters->PresentationInterval : 0);
			Diagnostics::WriteEvent(event);
			return result;
		}

		void PatchDeviceVTable(IDirect3DDevice9* device) {
			if (!device)
				return;
			void** vtable = *reinterpret_cast<void***>(device);
			if (!vtable)
				return;

			if (!NeedsD3DOverride())
				return;

			AcquireSRWLockExclusive(&d3dHookLock);
			DeviceHookRecord* record = FindDeviceRecordLocked(vtable);
			if (!record) {
				if (deviceHookRecordCount >= kMaximumD3DVTables) {
					ReleaseSRWLockExclusive(&d3dHookLock);
					Diagnostics::WriteEvent(
						"event=d3d9-device-hook status=failed reason=vtable-capacity");
					return;
				}
				record = &deviceHookRecords[deviceHookRecordCount++];
				record->vtable = vtable;
			}
			if (vtable[kResetDeviceVTableIndex] != ResetDeviceHook) {
				record->resetDevice = reinterpret_cast<ResetDevice_t>(
					vtable[kResetDeviceVTableIndex]);
				const bool patched = PatchVTableSlot(
					&vtable[kResetDeviceVTableIndex],
					reinterpret_cast<const void*>(ResetDeviceHook));
				ReleaseSRWLockExclusive(&d3dHookLock);
				Diagnostics::WriteEvent(patched
					? "event=d3d9-device-hook status=installed method=per-vtable"
					: "event=d3d9-device-hook status=failed reason=write-rejected");
				return;
			}
			ReleaseSRWLockExclusive(&d3dHookLock);
		}

		HRESULT STDMETHODCALLTYPE CreateDeviceHook(
			IDirect3D9* direct3D, UINT adapter, D3DDEVTYPE deviceType,
			HWND focusWindow, DWORD behaviorFlags,
			D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** device) {
			CreateDevice_t original = GetOriginalCreateDevice(direct3D);
			if (!original) {
				Diagnostics::WriteEvent(
					"event=d3d9-create-device status=failed-closed reason=missing-vtable-record");
				return D3DERR_INVALIDCALL;
			}
			const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
			LogAdapterDetails(direct3D, adapter);
			const uint32_t requestedWidth = parameters
				? parameters->BackBufferWidth : 0;
			const uint32_t requestedHeight = parameters
				? parameters->BackBufferHeight : 0;
			ResolveInternalResolution(requestedWidth, requestedHeight);
			ApplyPresentationParameters(parameters);
			HWND renderWindow = parameters && parameters->hDeviceWindow
				? parameters->hDeviceWindow
				: focusWindow;
			if (config.borderless && IsWindow(renderWindow)) {
				Diagnostics::WriteEvent(
					"event=window-discovery source=d3d9-create-device");
				ConvertExistingWindow(renderWindow);
			}
			const HRESULT result = original(
				direct3D, adapter, deviceType, focusWindow, behaviorFlags,
				parameters, device);
			if (SUCCEEDED(result) && config.borderless && mainWindow) {
				(void)ApplyBorderlessWindow(mainWindow, "post-d3d-create");
				(void)ResizeRenderChildToOutput(
					deviceWindow, mainWindow, "post-d3d-create");
			}
			if (SUCCEEDED(result) && device)
				PatchDeviceVTable(*device);

			char event[224] = {};
			sprintf_s(event,
				"event=d3d9-create-device result=%08lX backbuffer=%ux%u windowed=%u interval=%u caller=%08lX",
				static_cast<unsigned long>(result),
				parameters ? parameters->BackBufferWidth : 0,
				parameters ? parameters->BackBufferHeight : 0,
				parameters ? parameters->Windowed : 0,
				parameters ? parameters->PresentationInterval : 0,
				static_cast<unsigned long>(caller));
			Diagnostics::WriteEvent(event);
			return result;
		}

		HRESULT STDMETHODCALLTYPE CreateDeviceExHook(
			IDirect3D9Ex* direct3D, UINT adapter, D3DDEVTYPE deviceType,
			HWND focusWindow, DWORD behaviorFlags,
			D3DPRESENT_PARAMETERS* parameters,
			D3DDISPLAYMODEEX* fullscreenDisplayMode,
			IDirect3DDevice9Ex** device) {
			CreateDeviceEx_t original = GetOriginalCreateDeviceEx(direct3D);
			if (!original) {
				Diagnostics::WriteEvent(
					"event=d3d9-create-device-ex status=failed-closed reason=missing-vtable-record");
				return D3DERR_INVALIDCALL;
			}
			const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
			LogAdapterDetails(direct3D, adapter);
			const uint32_t requestedWidth = parameters
				? parameters->BackBufferWidth : 0;
			const uint32_t requestedHeight = parameters
				? parameters->BackBufferHeight : 0;
			ResolveInternalResolution(requestedWidth, requestedHeight);
			ApplyPresentationParameters(parameters);
			HWND renderWindow = parameters && parameters->hDeviceWindow
				? parameters->hDeviceWindow
				: focusWindow;
			if (config.borderless && IsWindow(renderWindow)) {
				Diagnostics::WriteEvent(
					"event=window-discovery source=d3d9-create-device-ex");
				ConvertExistingWindow(renderWindow);
			}
			const HRESULT result = original(
				direct3D, adapter, deviceType, focusWindow, behaviorFlags,
				parameters,
				parameters && parameters->Windowed ? nullptr : fullscreenDisplayMode,
				device);
			if (SUCCEEDED(result) && config.borderless && mainWindow) {
				(void)ApplyBorderlessWindow(mainWindow, "post-d3d-create-ex");
				(void)ResizeRenderChildToOutput(
					deviceWindow, mainWindow, "post-d3d-create-ex");
			}
			if (SUCCEEDED(result) && device)
				PatchDeviceVTable(*device);
			char event[128] = {};
			sprintf_s(event,
				"event=d3d9-create-device-ex status=called caller=%08lX",
				static_cast<unsigned long>(caller));
			Diagnostics::WriteEvent(event);
			return result;
		}

		void PatchDirect3D9VTable(IDirect3D9* direct3D, bool extended) {
			if (!direct3D)
				return;
			void** vtable = *reinterpret_cast<void***>(direct3D);
			if (!vtable)
				return;

			AcquireSRWLockExclusive(&d3dHookLock);
			InterfaceHookRecord* record = FindInterfaceRecordLocked(vtable);
			if (!record) {
				if (interfaceHookRecordCount >= kMaximumD3DVTables) {
					ReleaseSRWLockExclusive(&d3dHookLock);
					Diagnostics::WriteEvent(
						"event=d3d9-interface status=failed reason=vtable-capacity");
					return;
				}
				record = &interfaceHookRecords[interfaceHookRecordCount++];
				record->vtable = vtable;
			}

			bool patched = true;
			if (vtable[kCreateDeviceVTableIndex] != CreateDeviceHook) {
				record->createDevice = reinterpret_cast<CreateDevice_t>(
					vtable[kCreateDeviceVTableIndex]);
				patched = PatchVTableSlot(
					&vtable[kCreateDeviceVTableIndex],
					reinterpret_cast<const void*>(CreateDeviceHook));
			}
			if (patched && extended &&
				vtable[kCreateDeviceExVTableIndex] != CreateDeviceExHook) {
				record->createDeviceEx = reinterpret_cast<CreateDeviceEx_t>(
					vtable[kCreateDeviceExVTableIndex]);
				patched = PatchVTableSlot(
					&vtable[kCreateDeviceExVTableIndex],
					reinterpret_cast<const void*>(CreateDeviceExHook));
			}
			ReleaseSRWLockExclusive(&d3dHookLock);
			Diagnostics::WriteEvent(patched
				? "event=d3d9-interface status=hooked method=per-vtable"
				: "event=d3d9-interface status=failed reason=write-rejected");
		}

		IDirect3D9* WINAPI Direct3DCreate9Hook(UINT sdkVersion) {
			IDirect3D9* direct3D = originalDirect3DCreate9(sdkVersion);
			PatchDirect3D9VTable(direct3D, false);
			return direct3D;
		}

		HRESULT WINAPI Direct3DCreate9ExHook(
			UINT sdkVersion, IDirect3D9Ex** direct3D) {
			const HRESULT result = originalDirect3DCreate9Ex(sdkVersion, direct3D);
			if (SUCCEEDED(result) && direct3D)
				PatchDirect3D9VTable(*direct3D, true);
			return result;
		}

		FARPROC WINAPI GetProcAddressHook(HMODULE module, LPCSTR name) {
			FARPROC result = originalGetProcAddress(module, name);
			if (!name || reinterpret_cast<uintptr_t>(name) <= 0xFFFF)
				return result;
			char modulePath[MAX_PATH] = {};
			const DWORD modulePathLength = GetModuleFileNameA(
				module, modulePath, _countof(modulePath));
			if (!modulePathLength || modulePathLength >= _countof(modulePath))
				return result;
			const char* moduleName = strrchr(modulePath, '\\');
			moduleName = moduleName ? moduleName + 1 : modulePath;
			if (_stricmp(moduleName, "d3d9.dll") != 0)
				return result;
			if (!rendererModuleLogged) {
				rendererModuleLogged = true;
				char event[384] = {};
				sprintf_s(event,
					"event=renderer-module status=identified path=%s",
					modulePath);
				Diagnostics::WriteEvent(event);
			}

			if (strcmp(name, "Direct3DCreate9") == 0 && result) {
				originalDirect3DCreate9 = reinterpret_cast<Direct3DCreate9_t>(result);
				Diagnostics::WriteEvent(
					"event=d3d9-resolver export=Direct3DCreate9 status=intercepted");
				return reinterpret_cast<FARPROC>(Direct3DCreate9Hook);
			}
			if (strcmp(name, "Direct3DCreate9Ex") == 0 && result) {
				originalDirect3DCreate9Ex = reinterpret_cast<Direct3DCreate9Ex_t>(result);
				Diagnostics::WriteEvent(
					"event=d3d9-resolver export=Direct3DCreate9Ex status=intercepted");
				return reinterpret_cast<FARPROC>(Direct3DCreate9ExHook);
			}
			return result;
		}

		bool InstallWindowHooks() {
			if (!originalCreateWindowExA || !originalGetClientRect) {
				Diagnostics::WriteEvent(
					"event=window-hook status=failed reason=unexpected-executable");
				return false;
			}

			bool installed = Memory::WriteRelativeJump(
				kFullscreenSettingGetter, ForceWindowedHook);
			installed &= Memory::Write32(kCreateWindowExAIAT,
				static_cast<uint32_t>(
					reinterpret_cast<uintptr_t>(CreateWindowExAHook)));
			if (config.borderlessUpscale) {
				installed &= Memory::Write32(kGetClientRectIAT,
					static_cast<uint32_t>(
						reinterpret_cast<uintptr_t>(GetClientRectHook)));
			}
			if (!installed) {
				(void)Memory::WriteBuffer(
					kFullscreenSettingGetter, kExpectedFullscreenSignature, 5);
				(void)Memory::Write32(kCreateWindowExAIAT,
					static_cast<uint32_t>(
						reinterpret_cast<uintptr_t>(originalCreateWindowExA)));
				if (config.borderlessUpscale) {
					(void)Memory::Write32(kGetClientRectIAT,
						static_cast<uint32_t>(
							reinterpret_cast<uintptr_t>(originalGetClientRect)));
				}
				Diagnostics::WriteEvent(
					"event=window-hook status=failed reason=write-rejected rollback=attempted");
				return false;
			}
			windowHookInstalled = true;
			Diagnostics::WriteEvent(
				"event=window-hook status=installed mode=borderless");
			return true;
		}

	}

	bool ReadINI(const char* iniPath) {
		if (!iniPath || GetFileAttributesA(iniPath) == INVALID_FILE_ATTRIBUTES)
			return false;

		config.enabled = GetPrivateProfileIntA(
			"Main", "Enabled", 1, iniPath) != 0;
		config.borderless = GetPrivateProfileIntA(
			"Render", "Borderless", 1, iniPath) != 0;
		config.borderlessUpscale = GetPrivateProfileIntA(
			"Render", "BorderlessUpscale", 0, iniPath) != 0;
		config.sizeToMonitor = GetPrivateProfileIntA(
			"Render", "SizeToMonitor", 1, iniPath) != 0;
		config.lockCursor = GetPrivateProfileIntA(
			"Window", "LockCursor", 1, iniPath) != 0;
		config.preventMinimize = GetPrivateProfileIntA(
			"Window", "PreventMinimize", 1, iniPath) != 0;
		config.runInBackground = GetPrivateProfileIntA(
			"Window", "RunInBackground", 1, iniPath) != 0;
		config.fastExit = GetPrivateProfileIntA(
			"Window", "FastExit", 1, iniPath) != 0;
		config.useWorkArea = GetPrivateProfileIntA(
			"Window", "UseWorkArea", 0, iniPath) != 0;
		config.cursorLockRecovery = GetPrivateProfileIntA(
			"Window", "CursorLockRecovery", 1, iniPath) != 0;
		const bool monitorValid = ReadMonitorSelection(iniPath);
		if (!monitorValid) {
			Diagnostics::WriteEvent(
				"event=configuration-warning key=Monitor action=use-Auto");
		}
		const bool resolutionValid = ReadResolution(iniPath);
		if (!resolutionValid) {
			Diagnostics::WriteEvent(
				"event=configuration-warning key=Resolution action=use-FalloutPrefs");
		}

		if (config.borderlessUpscale)
			config.borderless = true;
		return config.enabled;
	}

	bool InstallPreloadHooks() {
		if (!config.enabled)
			return false;
		LogMonitorInventory("startup");

		const bool needsD3D = NeedsD3DOverride();
		const bool needsPreferenceOverrides =
			config.borderless || HasResolutionOverride();
		if (needsD3D) {
			originalGetProcAddress = reinterpret_cast<GetProcAddress_t>(
				*reinterpret_cast<uintptr_t*>(kGetProcAddressIAT));
		}
		if (needsPreferenceOverrides) {
			originalGetPrivateProfileIntA =
				reinterpret_cast<GetPrivateProfileIntA_t>(
					*reinterpret_cast<uintptr_t*>(kGetPrivateProfileIntAIAT));
			originalGetPrivateProfileStringA =
				reinterpret_cast<GetPrivateProfileStringA_t>(
					*reinterpret_cast<uintptr_t*>(kGetPrivateProfileStringAIAT));
		}
		if (config.borderless) {
			originalCreateWindowExA = reinterpret_cast<CreateWindowExA_t>(
				*reinterpret_cast<uintptr_t*>(kCreateWindowExAIAT));
			originalGetClientRect = reinterpret_cast<GetClientRect_t>(
				*reinterpret_cast<uintptr_t*>(kGetClientRectIAT));
		}
		if ((needsD3D && !originalGetProcAddress) ||
			(needsPreferenceOverrides && (!originalGetPrivateProfileIntA ||
				!originalGetPrivateProfileStringA)) ||
			(config.borderless && (!originalCreateWindowExA ||
				!originalGetClientRect))) {
			Diagnostics::WriteEvent(
				"event=preload-hook status=failed reason=missing-import");
			return false;
		}

		bool importsSafe = true;
		if (needsD3D) {
			importsSafe &= ValidateImportOwner(
				"GetProcAddress", reinterpret_cast<const void*>(originalGetProcAddress),
				"kernel32.dll");
		}
		if (needsPreferenceOverrides) {
			importsSafe &= ValidateImportOwner(
				"GetPrivateProfileIntA",
				reinterpret_cast<const void*>(originalGetPrivateProfileIntA),
				"kernel32.dll");
			importsSafe &= ValidateImportOwner(
				"GetPrivateProfileStringA",
				reinterpret_cast<const void*>(originalGetPrivateProfileStringA),
				"kernel32.dll");
		}
		if (config.borderless) {
			importsSafe &= ValidateImportOwner(
				"CreateWindowExA",
				reinterpret_cast<const void*>(originalCreateWindowExA),
				"user32.dll");
			importsSafe &= ValidateImportOwner(
				"GetClientRect",
				reinterpret_cast<const void*>(originalGetClientRect),
				"user32.dll");
		}
		if (!importsSafe) {
			Diagnostics::WriteEvent(
				"event=preload-hook status=failed reason=existing-import-owner");
			return false;
		}

		if (config.borderless && !ValidatePatchSite(
				"fullscreen-setting-getter", kFullscreenSettingGetter,
				kExpectedFullscreenSignature,
				_countof(kExpectedFullscreenSignature))) {
			Diagnostics::WriteEvent(
				"event=preload-hook status=failed reason=unexpected-executable");
			return false;
		}

		bool importHooksInstalled = true;
		if (needsD3D) {
			importHooksInstalled &= Memory::Write32(kGetProcAddressIAT,
				static_cast<uint32_t>(
					reinterpret_cast<uintptr_t>(GetProcAddressHook)));
		}
		if (needsPreferenceOverrides) {
			importHooksInstalled &= Memory::Write32(kGetPrivateProfileIntAIAT,
				static_cast<uint32_t>(
					reinterpret_cast<uintptr_t>(GetPrivateProfileIntAHook)));
			importHooksInstalled &= Memory::Write32(kGetPrivateProfileStringAIAT,
				static_cast<uint32_t>(
					reinterpret_cast<uintptr_t>(GetPrivateProfileStringAHook)));
		}
		if (!importHooksInstalled) {
			if (needsD3D) {
				(void)Memory::Write32(kGetProcAddressIAT,
					static_cast<uint32_t>(
						reinterpret_cast<uintptr_t>(originalGetProcAddress)));
			}
			if (needsPreferenceOverrides) {
				(void)Memory::Write32(kGetPrivateProfileIntAIAT,
					static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
						originalGetPrivateProfileIntA)));
				(void)Memory::Write32(kGetPrivateProfileStringAIAT,
					static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
						originalGetPrivateProfileStringA)));
			}
			Diagnostics::WriteEvent(
				"event=preload-hook status=failed reason=write-rejected rollback=attempted");
			return false;
		}
		if (needsPreferenceOverrides) {
			Diagnostics::WriteEvent(config.borderless
				? "event=display-preference-hook status=installed keys=bFull-Screen,iSize-W,iSize-H"
				: "event=display-preference-hook status=installed keys=iSize-W,iSize-H");
		}
		if (config.borderless && !InstallWindowHooks()) {
			if (needsD3D) {
				(void)Memory::Write32(kGetProcAddressIAT,
					static_cast<uint32_t>(
						reinterpret_cast<uintptr_t>(originalGetProcAddress)));
			}
			if (needsPreferenceOverrides) {
				(void)Memory::Write32(kGetPrivateProfileIntAIAT,
					static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
						originalGetPrivateProfileIntA)));
				(void)Memory::Write32(kGetPrivateProfileStringAIAT,
					static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
						originalGetPrivateProfileStringA)));
			}
			return false;
		}
		if (config.runInBackground) {
			if (ValidatePatchSite(
					"active-window-branch", kActiveWindowSignatureAddress,
					kExpectedActiveWindowSignature,
					_countof(kExpectedActiveWindowSignature))) {
				backgroundPatchInstalled = Memory::Write8(
					kActiveWindowBranch, 0xEB);
				Diagnostics::WriteEvent(backgroundPatchInstalled
					? "event=background-run-hook status=installed"
					: "event=background-run-hook status=failed reason=write-rejected");
			}
			else {
				Diagnostics::WriteEvent(
					"event=background-run-hook status=failed reason=unexpected-executable");
			}
		}

		char monitorSetting[64] = {};
		switch (config.monitorSelection) {
		case MonitorSelection::Primary:
			strcpy_s(monitorSetting, "primary");
			break;
		case MonitorSelection::Index:
			sprintf_s(monitorSetting, "index-%lu",
				static_cast<unsigned long>(config.monitorIndex + 1));
			break;
		case MonitorSelection::Device:
			sprintf_s(monitorSetting, "device-%s", config.monitorDevice);
			break;
		default:
			strcpy_s(monitorSetting, "auto");
			break;
		}
		char event[384] = {};
		sprintf_s(event,
			"event=configuration borderless=%u upscale=%u resolution=%lux%lu monitor=%s work-area=%u cursor-recovery=%u background=%u fast-exit=%u",
			config.borderless ? 1u : 0u,
			config.borderlessUpscale ? 1u : 0u,
			static_cast<unsigned long>(config.resolutionWidth),
			static_cast<unsigned long>(config.resolutionHeight),
			monitorSetting,
			config.useWorkArea ? 1u : 0u,
			config.cursorLockRecovery ? 1u : 0u,
			config.runInBackground ? 1u : 0u,
			config.fastExit ? 1u : 0u);
		Diagnostics::WriteEvent(event);
		return true;
	}

	void InstallPostLoadHooks() {
		if (!HasResolutionOverride() && !config.borderless)
			return;
		if (*reinterpret_cast<const uint8_t*>(kStartupSettingsCall) != 0xE8) {
			Diagnostics::WriteEvent(
				"event=startup-display-hook status=failed reason=unexpected-call-site");
			return;
		}

		const int32_t existingDisplacement =
			*reinterpret_cast<const int32_t*>(kStartupSettingsCall + 1);
		const uintptr_t existingTarget = kStartupSettingsCall + 5 +
			static_cast<intptr_t>(existingDisplacement);
		if (existingTarget == reinterpret_cast<uintptr_t>(
				StartupSettingsProcessorHook)) {
			startupSettingsHookInstalled = true;
			return;
		}
		if (startupSettingsHookInstalled) {
			Diagnostics::WriteEvent(
				"event=startup-display-hook status=interposed action=rechain");
			startupSettingsHookInstalled = false;
		}

		const intptr_t replacementDisplacement =
			reinterpret_cast<uintptr_t>(StartupSettingsProcessorHook) -
			(kStartupSettingsCall + 5);
		if (replacementDisplacement <
				(std::numeric_limits<int32_t>::min)() ||
			replacementDisplacement >
				(std::numeric_limits<int32_t>::max)()) {
			Diagnostics::WriteEvent(
				"event=startup-display-hook status=failed reason=target-out-of-range");
			return;
		}

		originalStartupSettingsProcessor =
			reinterpret_cast<StartupSettingsProcessor_t>(existingTarget);
		uint8_t patch[5] = {0xE8, 0, 0, 0, 0};
		const int32_t relative =
			static_cast<int32_t>(replacementDisplacement);
		memcpy(patch + 1, &relative, sizeof(relative));
		startupSettingsHookInstalled = Memory::WriteBuffer(
			kStartupSettingsCall, patch, sizeof(patch));
		if (!startupSettingsHookInstalled) {
			originalStartupSettingsProcessor = nullptr;
			Diagnostics::WriteEvent(
				"event=startup-display-hook status=failed reason=write-rejected");
			return;
		}

		char owner[MAX_PATH] = {};
		const bool ownerKnown = GetFunctionOwnerName(
			reinterpret_cast<const void*>(existingTarget), owner,
			_countof(owner));
		char event[256] = {};
		sprintf_s(event,
			"event=startup-display-hook status=installed chained-target=%08lX owner=%s",
			static_cast<unsigned long>(existingTarget),
			ownerKnown ? owner : "unknown");
		Diagnostics::WriteEvent(event);
	}

	void CheckHookHealth(const char* stage) {
		struct HealthCounts {
			uint32_t verified = 0;
			uint32_t pending = 0;
			uint32_t interposed = 0;
			uint32_t changed = 0;
		} counts;
		const char* stageName = stage ? stage : "unknown";

		const auto logChanged = [&](const char* hook, uintptr_t current,
			uintptr_t expected, const char* owner) {
			++counts.changed;
			char detail[320] = {};
			sprintf_s(detail,
				"event=hook-health-detail stage=%s hook=%s status=changed current=%08lX expected=%08lX owner=%s action=informational-no-repair",
				stageName, hook,
				static_cast<unsigned long>(current),
				static_cast<unsigned long>(expected),
				owner ? owner : "unknown");
			Diagnostics::WriteEvent(detail);
		};
		const auto checkPointer = [&](const char* hook, uintptr_t current,
			uintptr_t expected) {
			if (current == expected) {
				++counts.verified;
				return;
			}
			char owner[MAX_PATH] = {};
			const bool identified = GetFunctionOwnerName(
				reinterpret_cast<const void*>(current), owner, _countof(owner));
			logChanged(hook, current, expected, identified ? owner : "unknown");
		};
		const auto checkCondition = [&](const char* hook, bool condition) {
			if (condition) {
				++counts.verified;
				return;
			}
			logChanged(hook, 0, 1, "n/a");
		};
		const auto logInterposed = [&](const char* hook, uintptr_t current,
			uintptr_t expected) {
			++counts.interposed;
			char owner[MAX_PATH] = {};
			const bool identified = GetFunctionOwnerName(
				reinterpret_cast<const void*>(current), owner, _countof(owner));
			char detail[320] = {};
			sprintf_s(detail,
				"event=hook-health-detail stage=%s hook=%s status=interposed current=%08lX expected=%08lX owner=%s action=informational-no-repair",
				stageName, hook,
				static_cast<unsigned long>(current),
				static_cast<unsigned long>(expected),
				identified ? owner : "unknown");
			Diagnostics::WriteEvent(detail);
		};

		const bool needsD3D = NeedsD3DOverride();
		const bool needsPreferenceOverrides =
			config.borderless || HasResolutionOverride();
		if (needsD3D) {
			checkPointer("iat-GetProcAddress",
				*reinterpret_cast<uintptr_t*>(kGetProcAddressIAT),
				reinterpret_cast<uintptr_t>(GetProcAddressHook));
		}
		if (needsPreferenceOverrides) {
			checkPointer("iat-GetPrivateProfileIntA",
				*reinterpret_cast<uintptr_t*>(kGetPrivateProfileIntAIAT),
				reinterpret_cast<uintptr_t>(GetPrivateProfileIntAHook));
			checkPointer("iat-GetPrivateProfileStringA",
				*reinterpret_cast<uintptr_t*>(kGetPrivateProfileStringAIAT),
				reinterpret_cast<uintptr_t>(GetPrivateProfileStringAHook));
		}
		if (config.borderless) {
			checkPointer("iat-CreateWindowExA",
				*reinterpret_cast<uintptr_t*>(kCreateWindowExAIAT),
				reinterpret_cast<uintptr_t>(CreateWindowExAHook));
			const auto* jump = reinterpret_cast<const uint8_t*>(
				kFullscreenSettingGetter);
			const int32_t displacement = jump[0] == 0xE9
				? *reinterpret_cast<const int32_t*>(
					kFullscreenSettingGetter + 1)
				: 0;
			const uintptr_t destination = jump[0] == 0xE9
				? kFullscreenSettingGetter + 5 + displacement
				: 0;
			checkCondition("patch-fullscreen-setting-getter",
				destination == reinterpret_cast<uintptr_t>(ForceWindowedHook));
		}
		if (config.borderlessUpscale) {
			checkPointer("iat-GetClientRect",
				*reinterpret_cast<uintptr_t*>(kGetClientRectIAT),
				reinterpret_cast<uintptr_t>(GetClientRectHook));
		}
		if (config.runInBackground) {
			checkCondition("patch-active-window-branch",
				backgroundPatchInstalled &&
				*reinterpret_cast<const uint8_t*>(kActiveWindowBranch) == 0xEB);
		}

		if (config.borderless) {
			if (!mainWindow) {
				++counts.pending;
			}
			else {
				const uintptr_t currentWindowProc = static_cast<uintptr_t>(
					GetWindowLongPtrA(mainWindow, GWLP_WNDPROC));
				const uintptr_t expectedWindowProc =
					reinterpret_cast<uintptr_t>(MainWindowProc);
				if (currentWindowProc == expectedWindowProc)
					++counts.verified;
				else
					logInterposed("window-procedure", currentWindowProc,
						expectedWindowProc);
			}
		}

		if (needsD3D) {
			AcquireSRWLockShared(&d3dHookLock);
			if (!interfaceHookRecordCount) {
				++counts.pending;
			}
			for (size_t index = 0; index < interfaceHookRecordCount; ++index) {
				const InterfaceHookRecord& record = interfaceHookRecords[index];
				if (record.vtable && record.createDevice) {
					checkPointer("d3d9-CreateDevice-vtable",
						reinterpret_cast<uintptr_t>(
							record.vtable[kCreateDeviceVTableIndex]),
						reinterpret_cast<uintptr_t>(CreateDeviceHook));
				}
				if (record.vtable && record.createDeviceEx) {
					checkPointer("d3d9-CreateDeviceEx-vtable",
						reinterpret_cast<uintptr_t>(
							record.vtable[kCreateDeviceExVTableIndex]),
						reinterpret_cast<uintptr_t>(CreateDeviceExHook));
				}
			}
			if (!deviceHookRecordCount) {
				++counts.pending;
			}
			for (size_t index = 0; index < deviceHookRecordCount; ++index) {
				const DeviceHookRecord& record = deviceHookRecords[index];
				if (record.vtable && record.resetDevice) {
					checkPointer("d3d9-Reset-vtable",
						reinterpret_cast<uintptr_t>(
							record.vtable[kResetDeviceVTableIndex]),
						reinterpret_cast<uintptr_t>(ResetDeviceHook));
				}
			}
			ReleaseSRWLockShared(&d3dHookLock);
		}

		char event[256] = {};
		sprintf_s(event,
			"event=hook-health stage=%s status=%s verified=%lu pending=%lu interposed=%lu changed=%lu action=report-only",
			stageName,
			counts.changed ? "degraded" :
				(counts.pending ? "healthy-pending" :
					(counts.interposed ? "healthy-interposed" : "healthy")),
			static_cast<unsigned long>(counts.verified),
			static_cast<unsigned long>(counts.pending),
			static_cast<unsigned long>(counts.interposed),
			static_cast<unsigned long>(counts.changed));
		Diagnostics::WriteEvent(event);
	}

	void Refresh() {
		if (config.runInBackground && backgroundPatchInstalled) {
			if (GameState* main = GameState::GetSingleton())
				main->bGameActive = true;
		}
		AuditCursorClip();

		if (windowHookInstalled && !mainWindow) {
			if (GameState* main = GameState::GetSingleton();
				main && IsWindow(main->hWnd)) {
				ConvertExistingWindow(main->hWnd);
			}
		}
	}
}
