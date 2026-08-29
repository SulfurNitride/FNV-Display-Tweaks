#include "INIUtils.hpp"

#include <Windows.h>

#include <cstring>

namespace FNVDT::INIUtils {
	const char* GetPluginDirectory() {
		static char path[MAX_PATH] = {};
		if (path[0])
			return path;

		const DWORD length = GetModuleFileNameA(nullptr, path, _countof(path));
		if (!length || length >= _countof(path))
			return nullptr;

		char* slash = strrchr(path, '\\');
		if (!slash)
			return nullptr;

		*slash = '\0';
		if (strcat_s(path, "\\Data\\NVSE\\Plugins") != 0) {
			path[0] = '\0';
			return nullptr;
		}
		return path;
	}

	const char* GetINIPath() {
		static char path[MAX_PATH] = {};
		if (path[0])
			return path;

		const char* pluginDirectory = GetPluginDirectory();
		if (!pluginDirectory || strcpy_s(path, pluginDirectory) != 0 ||
			strcat_s(path, "\\FNVDisplayTweaks.ini") != 0) {
			path[0] = '\0';
			return nullptr;
		}
		return path;
	}

	bool IsFalloutPrefsPath(const char* path) {
		if (!path || !path[0])
			return false;
		const char* fileName = strrchr(path, '\\');
		const char* forwardSlash = strrchr(path, '/');
		if (!fileName || (forwardSlash && forwardSlash > fileName))
			fileName = forwardSlash;
		fileName = fileName ? fileName + 1 : path;
		return _stricmp(fileName, "FalloutPrefs.ini") == 0;
	}
}
