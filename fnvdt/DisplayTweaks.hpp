#pragma once

namespace FNVDT::DisplayTweaks {
	bool ReadINI(const char* iniPath);
	bool InstallPreloadHooks();
	void CheckHookHealth(const char* stage);
	void Refresh();
}
