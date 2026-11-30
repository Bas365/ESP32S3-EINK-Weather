// Seeed_GFX board/panel selection for the 13.3" build (env:ee02_13in).
// The same values are passed as -D flags in platformio.ini; this file is here
// for any Seeed_GFX source that looks for a driver.h instead.
#ifndef BOARD_SCREEN_COMBO
#define BOARD_SCREEN_COMBO 510  // 13.3 inch six-colour ePaper (T133A01)
#endif
#ifndef USE_XIAO_EPAPER_DISPLAY_BOARD_EE02
#define USE_XIAO_EPAPER_DISPLAY_BOARD_EE02
#endif
