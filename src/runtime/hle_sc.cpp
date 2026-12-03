// System config (SC) answers without /shared2/sys/SYSCONF or setting.txt in the fake NAND.
// Region comes from the title ID's last character (WGDE -> 'E' = USA); language from gradius.ini.
#include "hle.h"
#include "config.h"
#include "title.h"

namespace {
struct Region { int8_t area, game; };   // SC_PRODUCT_AREA_*, SC_PRODUCT_GAME_REG_*
Region title_region() {
    switch ((char)(g_title.title_id & 0xFF)) {
    case 'J': return {0, 0};                                    // JPN / JP
    case 'K': case 'Q': case 'T': return {7, 4};                // KOR / KR
    case 'P': case 'D': case 'F': case 'H': case 'I': case 'S':
    case 'X': case 'Y': case 'Z': return {2, 2};                // EUR / EU
    case 'U': return {3, 2};                                    // AUS / EU
    default: return {1, 1};                                     // 'E', 'N': USA / US
    }
}
}

// s8 SCGetProductArea(void)
void hle_SCGetProductArea(Ctx* c) { c->r[3] = (uint32_t)(int32_t)title_region().area; }
// s8 SCGetProductGameRegion(void)
void hle_SCGetProductGameRegion(Ctx* c) { c->r[3] = (uint32_t)(int32_t)title_region().game; }
// u8 SCGetLanguage(void): with no IPL.LNG item the SDK returns Japanese on JPN consoles, else English
void hle_SCGetLanguage(Ctx* c) {
    int l = g_cfg.language;
    if (l < 0 || l > 9) l = title_region().area == 0 ? 0 : 1;
    c->r[3] = (uint32_t)l;
}
