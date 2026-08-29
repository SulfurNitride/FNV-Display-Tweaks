#include "Diagnostics.hpp"

#include "nvse/PluginAPI.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace FNVDT::Diagnostics {
	namespace {
		bool mainLoopLogged = false;
		HANDLE logHandle = INVALID_HANDLE_VALUE;
		SRWLOCK logLock = SRWLOCK_INIT;

		void WriteLine(const char* message) {
			if (logHandle == INVALID_HANDLE_VALUE || !message)
				return;

			AcquireSRWLockExclusive(&logLock);
			DWORD written = 0;
			WriteFile(logHandle, message, static_cast<DWORD>(strlen(message)),
				&written, nullptr);
			WriteFile(logHandle, "\r\n", 2, &written, nullptr);
			ReleaseSRWLockExclusive(&logLock);
		}

		const char* MessageName(uint32_t type) {
			switch (type) {
			case NVSEMessagingInterface::kMessage_PostLoad:
				return "post-load";
			case NVSEMessagingInterface::kMessage_PostPostLoad:
				return "post-post-load";
			case NVSEMessagingInterface::kMessage_DeferredInit:
				return "deferred-init";
			case NVSEMessagingInterface::kMessage_MainGameLoop:
				return "main-game-loop";
			default:
				return nullptr;
			}
		}
	}

	void Initialize(const char* iniPath) {
		if (!iniPath)
			return;
		const bool enabled = GetPrivateProfileIntA(
			"Diagnostics", "EnableLogging", 1, iniPath) != 0;

		if (!enabled)
			return;

		char path[MAX_PATH] = {};
		strcpy_s(path, iniPath);
		char* slash = strrchr(path, '\\');
		if (!slash)
			return;
		strcpy_s(slash + 1,
			MAX_PATH - static_cast<size_t>(slash + 1 - path),
			"FNVDisplayTweaks.log");

		logHandle = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		WriteLine("event=preload status=ready plugin=FNVDisplayTweaks");
	}

	void WriteEvent(const char* message) {
		WriteLine(message);
	}

	void HandleNVSEMessage(uint32_t messageType) {
		if (const char* name = MessageName(messageType);
			name && (messageType != NVSEMessagingInterface::kMessage_MainGameLoop ||
				!mainLoopLogged)) {
			char line[96] = {};
			sprintf_s(line, "event=nvse-message type=%s", name);
			WriteLine(line);
			if (messageType == NVSEMessagingInterface::kMessage_MainGameLoop)
				mainLoopLogged = true;
		}
	}
}
