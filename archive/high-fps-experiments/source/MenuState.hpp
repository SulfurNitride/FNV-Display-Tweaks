#pragma once

namespace FNVDT::MenuState {
	constexpr uint32_t kMenuTypeMin = 0x3E9;
	constexpr uint32_t kMenuTypeMessage = 0x3E9;
	constexpr uint32_t kMenuTypeHUDMain = 0x3EC;
	constexpr uint32_t kMenuTypeLoading = 0x3EF;
	constexpr uint32_t kMenuTypeDialog = 0x3F1;
	constexpr uint32_t kMenuTypeStart = 0x3F5;
	constexpr uint32_t kMenuTypeMax = 0x43C;
	constexpr size_t kMenuWordCount = 3;

	struct Snapshot {
		uint32_t visible[kMenuWordCount] = {};
		uint32_t primary = 0;
		uint32_t count = 0;

		bool operator==(const Snapshot& other) const {
			return memcmp(visible, other.visible, sizeof(visible)) == 0;
		}

		bool operator!=(const Snapshot& other) const {
			return !(*this == other);
		}
	};

	inline bool IsVisible(uint32_t menuType) {
		if (menuType < kMenuTypeMin || menuType > kMenuTypeMax)
			return false;
		return reinterpret_cast<const volatile uint8_t*>(0x011F308F)[menuType] != 0;
	}

	inline Snapshot Capture() {
		Snapshot snapshot = {};
		for (uint32_t type = kMenuTypeMin; type <= kMenuTypeMax; ++type) {
			if (!IsVisible(type))
				continue;
			const uint32_t index = type - kMenuTypeMin;
			snapshot.visible[index / 32] |= 1u << (index % 32);
			++snapshot.count;
			if (!snapshot.primary && type != kMenuTypeHUDMain)
				snapshot.primary = type;
		}

		// FNV can leave LoadingMenu visible behind StartMenu and modal popups.
		// Prefer the front-most modal/menu state over that persistent backdrop.
		if (IsVisible(kMenuTypeMessage))
			snapshot.primary = kMenuTypeMessage;
		else if (IsVisible(kMenuTypeDialog))
			snapshot.primary = kMenuTypeDialog;
		else if (IsVisible(kMenuTypeStart))
			snapshot.primary = kMenuTypeStart;
		else if (IsVisible(kMenuTypeLoading))
			snapshot.primary = kMenuTypeLoading;
		else if (!snapshot.primary && IsVisible(kMenuTypeHUDMain))
			snapshot.primary = kMenuTypeHUDMain;
		return snapshot;
	}

	inline const char* Name(uint32_t menuType) {
		switch (menuType) {
		case 0:
			return "none";
		case 0x3E9:
			return "message";
		case 0x3EA:
			return "inventory";
		case 0x3EB:
			return "stats";
		case 0x3EC:
			return "hud";
		case 0x3EF:
			return "loading";
		case 0x3F0:
			return "container";
		case 0x3F1:
			return "dialog";
		case 0x3F4:
			return "sleep-wait";
		case 0x3F5:
			return "start";
		case 0x3F6:
			return "lockpick";
		case 0x3F8:
			return "quantity";
		case 0x3FF:
			return "map";
		case 0x402:
			return "book";
		case 0x403:
			return "level-up";
		case 0x40B:
			return "repair";
		case 0x40C:
			return "race-sex";
		case 0x417:
			return "credits";
		case 0x418:
			return "character-generation";
		case 0x41B:
			return "text-edit";
		case 0x41D:
			return "barter";
		case 0x41E:
			return "surgery";
		case 0x41F:
			return "hacking";
		case 0x420:
			return "vats";
		case 0x421:
			return "computers";
		case 0x422:
			return "repair-services";
		case 0x423:
			return "tutorial";
		case 0x424:
			return "special-book";
		case 0x425:
			return "item-mod";
		case 0x432:
			return "love-tester";
		case 0x433:
			return "companion-wheel";
		case 0x434:
			return "trait-select";
		case 0x435:
			return "recipe";
		case 0x438:
			return "slot-machine";
		case 0x439:
			return "blackjack";
		case 0x43A:
			return "roulette";
		case 0x43B:
			return "caravan";
		case 0x43C:
			return "trait";
		default:
			return "unknown";
		}
	}
}
