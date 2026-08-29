#pragma once

#define NVSE_VERSION_INTEGER 6
#define NVSE_VERSION_INTEGER_MINOR 3
#define NVSE_VERSION_INTEGER_BETA 7

#define MAKE_NEW_VEGAS_VERSION_EX(major, minor, build, sub) \
	(((major & 0xFF) << 24) | ((minor & 0xFF) << 16) | \
	 ((build & 0xFFF) << 4) | (sub & 0xF))
#define MAKE_NEW_VEGAS_VERSION(major, minor, build) \
	MAKE_NEW_VEGAS_VERSION_EX(major, minor, build, 0)

#define RUNTIME_VERSION_1_4_0_525 MAKE_NEW_VEGAS_VERSION(4, 0, 525)
#define PACKED_NVSE_VERSION MAKE_NEW_VEGAS_VERSION( \
	NVSE_VERSION_INTEGER, NVSE_VERSION_INTEGER_MINOR, NVSE_VERSION_INTEGER_BETA)
