#pragma once

namespace FNVDT::INIUtils {
	const char* GetPluginDirectory();
	const char* GetINIPath();
	bool IsFalloutPrefsPath(const char* path);
}
