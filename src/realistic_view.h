/* Offline match picture only. World coordinates stay in the original pitch's pixels. */
#ifndef SWOS_REALISTIC_VIEW_H
#define SWOS_REALISTIC_VIEW_H

#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_v2.h"
#include "mod_draw8.h"

enum { VIEW_PITCH_W = 672, VIEW_PITCH_H = 880 };
typedef struct {
    int scale;                 /* projected width of the whole stadium, 0 outside a local match */
    int32_t x16, y16;          /* projected camera, including the presenter's fractional scroll */
    int32_t leadX16, leadY16;
} RealView;
extern RealView realView;

static inline int RealView_Zoomed(void) { return realView.scale && realView.scale < VIEW_PITCH_W; }
static inline int RealView_Scale(int n)
{
    return (n * realView.scale + (n < 0 ? -1 : 1) * (VIEW_PITCH_W / 2)) / VIEW_PITCH_W;
}
static inline int RealView_X(int wx) { return RealView_Scale(wx) - (realView.x16 >> 16); }
static inline int RealView_Y(int wy) { return RealView_Scale(wy) - (realView.y16 >> 16); }
static inline int32_t RealView_World16(int32_t pixels16)
{
    return (int32_t)((int64_t)pixels16 * VIEW_PITCH_W / realView.scale);
}

void RealView_Begin(int allowed);
void RealView_Track(int zoom, int w, int h, int32_t x16, int32_t y16, const Sprite *motion);
void RealView_Tile(const D8 *d, int wx, int wy, const uint8_t *tile);
void RealView_Sprite(SpriteGraphics *out, const SpriteGraphics *in, int16_t *x, int16_t *y, int number);
void RealView_Radar(const D8 *d, int x, int y);
void RealView_Indicators(const D8 *d, TeamGeneralInfo *team);
void RealView_Overlay(void);
#else
#define RealView_Zoomed() 0
#endif
#endif
