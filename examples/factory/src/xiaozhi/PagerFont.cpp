#include "../../factory_features.h"
#if FACTORY_HAS_XIAOZHI
#include <lvgl.h>
extern "C" const uint8_t pager_noto16[];
namespace {
struct Range { uint16_t first, last, start; };
constexpr Range ranges[] = {{32,591,0}, {8192,8303,560}, {12288,12543,672},
                            {19968,40959,928}, {65280,65519,21920}};
bool glyph(const lv_font_t *, lv_font_glyph_dsc_t *dsc, uint32_t code, uint32_t)
{
    for (const auto &r : ranges) {
        if (code < r.first || code > r.last) continue;
        unsigned index = r.start + code - r.first;
        dsc->gid.index = index;
        dsc->adv_w = pager_noto16[index];
        dsc->box_w = dsc->box_h = 16;
        dsc->ofs_x = dsc->ofs_y = 0;
        dsc->stride = 4;
        dsc->format = LV_FONT_GLYPH_FORMAT_A2;
        return true;
    }
    return false;
}
const void *bitmap(lv_font_glyph_dsc_t *dsc, lv_draw_buf_t *buf)
{
    const uint8_t *src = pager_noto16 + 22160 + 64 * dsc->gid.index;
    if (dsc->req_raw_bitmap) return src;
    if (!buf) return nullptr;
    for (int y = 0; y < 16; ++y) {
        uint8_t *row = buf->data + y * buf->header.stride;
        for (int x = 0; x < 16; ++x)
            row[x] = ((src[y*4+x/4] >> (6-2*(x%4))) & 3) * 85;
    }
    return buf;
}
}
extern const lv_font_t pager_voice_font = {
    .fallback = &lv_font_montserrat_14,
    .get_glyph_dsc = glyph, .get_glyph_bitmap = bitmap, .line_height = 18, .base_line = 1,
    .static_bitmap = 1
};
#endif
