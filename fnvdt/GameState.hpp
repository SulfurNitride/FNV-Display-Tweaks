#pragma once

#include <Windows.h>

#include <cstdint>

namespace FNVDT {
	class GameState {
	public:
		bool bOneMore;
		bool bQuitGame;
		bool bResetGame;
		bool bGameActive;
		bool bOnIdle;
		bool unk05;
		bool bIsFlyCam;
		bool bFreezeTime;
		HWND hWnd;
		HINSTANCE hInstance;
		uint32_t uiMainThreadID;
		HANDLE hMainThread;

		static GameState* GetSingleton() {
			return *reinterpret_cast<GameState**>(0x011DEA0C);
		}
	};

	static_assert(sizeof(GameState) == 0x18, "Unexpected GameState size");
}
