/* The two-dimensional match view. Project in pitch space so that a one-pixel
 * pan never changes which pixels make up a line, a player or the ball. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_view.h"
#include "display.h"
#include "mods.h"
#include "platform_sdl.h"
#include <stdlib.h>

extern volatile uintptr_t _frontbufferBasePtr;
extern volatile uint16_t _playGame, _playHighlightFlag, _goIntoHighlightsLoop;
extern uint16_t _replayState, _normalReplayRunning, _inSubstitutesMenu, _playingPenalties;
extern uint16_t _leavingSubsMenu, _waitForPlayerToGoInTimer, _gameState;
extern uint16_t _showingUserStats;
extern TeamGeneralInfo _topTeamData, _bottomTeamData;
extern Sprite _ballSprite;

RealView realView;

static int bounded(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

/* Aim about a quarter of a second ahead at 50 Hz. The owner has a steady
 * velocity even when the ball is skipping back and forth between touches.
 * Ease reversals and let the offset die away while play is stopped. */
static int32_t follow(int32_t previous, int32_t velocity)
{
    int32_t target = 12 * bounded(velocity, -2 * 65536, 2 * 65536);
    int32_t step = bounded((target - previous) / 12, -2 * 65536, 2 * 65536);
    return step ? previous + step : target;
}

static int32_t origin(int32_t base, int32_t lead, int world, int screen)
{
    int travel = world - screen;
    int projected = RealView_Scale(world) - screen;
    if (travel <= 0 || projected <= 0) return 0;
    return (int32_t)((int64_t)bounded(base + lead, 0, travel << 16) * projected / travel);
}

void RealView_Track(int zoom, int w, int h, int32_t x16, int32_t y16, const Sprite *motion)
{
    /* A tile is normally 16, 14 or 12 pixels. On ultrawide displays reduce
     * both steps proportionally to keep the stadium filling the frame. */
    int room = bounded(VIEW_PITCH_W - w, 0, VIEW_PITCH_W / 4);
    realView.scale = VIEW_PITCH_W - (zoom == 2 ? room : zoom == 1 ? room / 2 : 0);
    realView.leadX16 = follow(realView.leadX16, motion ? motion->deltaX.raw : 0);
    realView.leadY16 = follow(realView.leadY16, motion ? motion->deltaY.raw : 0);
    realView.x16 = origin(x16, realView.leadX16, VIEW_PITCH_W, w);
    realView.y16 = origin(y16, realView.leadY16, VIEW_PITCH_H, h);
}

void RealView_Begin(int allowed)
{
    /* Realistic_Enabled stays true through throw-ins and other restarts.
     * Replays and the bench can borrow the match loop while it is true. */
    if (!allowed || !Realistic_Enabled() || !_playGame || _replayState || _normalReplayRunning ||
        _playHighlightFlag || _goIntoHighlightsLoop || _inSubstitutesMenu || _leavingSubsMenu ||
        _waitForPlayerToGoInTimer || _playingPenalties ||
        (_gameState >= ST_STARTING_GAME && _gameState <= ST_PENALTIES)) {
        realView = (RealView){0};
        return;
    }
    const Sprite *motion = NULL;
    if (realOptions.lead && Realistic_Live()) {
        motion = Realistic_Owner();
        if (!motion) motion = &_ballSprite;
    }
    int zoom = realOptions.zoom;
    if (zoom && Mods_IsOn("view3d")) zoom = 0;   /* has its own perspective projection */
    RealView_Track(zoom, _screen_width, _screen_height, Render_GameCameraX16(), Render_GameCameraY16(), motion);
}

/* Sample the same tile at the same size on every frame. Project both edges
 * independently so adjacent tiles also meet at non-integral zoom levels. */
void RealView_Tile(const D8 *d, int wx, int wy, const uint8_t *tile)
{
    int x = RealView_X(wx), y = RealView_Y(wy);
    int w = RealView_X(wx + 16) - x, h = RealView_Y(wy + 16) - y;
    if (x >= d->w || x + w <= 0 || y >= d->h || y + h <= 0) return;
    if (!tile) {
        D8_Fill(d, x, y, w, h, 0);
        return;
    }
    /* Nearest neighbour can drop an entire touchline (x=81, the second
     * column of a tile). Keep the white and pitch-line inks where two
     * source pixels land on the same patch of grass. */
    int col[16];
    for (int i = 0; i < 16; i++) col[i] = (2 * i + 1) * w / 32;
    int field = wx >= 80 && wx <= 590 && wy >= 128 && wy <= 769;
    for (int j = 0; j < 16; j++) {
        int row = (2 * j + 1) * h / 32;
        for (int i = 0; i < 16; i++) {
            int px = x + col[i], py = y + row;
            if (px < 0 || px >= d->w || py < 0 || py >= d->h) continue;
            uint8_t *dst = d->fb + py * d->stride + px;
            if (field && ((i && col[i] == col[i - 1]) || (j && row == (2 * j - 1) * h / 32)) &&
                (*dst == 2 || *dst == 78 || *dst == 107)) continue;
            *dst = tile[j * 16 + i];
        }
    }
}

/* One temporary frame is enough, consumed immediately by the SDL blit.
 * Keep dimensions bounded as in blitChunkySprite. Number glyphs retain
 * their original strokes and follow the projected player hot spot. */
void RealView_Sprite(SpriteGraphics *out, const SpriteGraphics *in, int16_t *x, int16_t *y, int number)
{
    static uint8_t pixels[512 * 512];
    *out = *in;
    if (!number && in->sprData && in->pixWidth > 0 && in->pixWidth <= 512 &&
        in->nlines > 0 && in->nlines <= 512 && in->wquads * 16 >= in->pixWidth) {
        out->centerX = RealView_Scale(in->centerX);
        out->centerY = RealView_Scale(in->centerY);
        out->pixWidth = RealView_Scale(in->pixWidth);
        out->nlines = RealView_Scale(in->nlines);
        out->wquads = (out->pixWidth + 15) / 16;
        out->sprData = pixels;
        for (int j = 0; j < out->nlines; j++) {
            int row = (2 * j + 1) * in->nlines / (2 * out->nlines);
            for (int i = 0; i < out->pixWidth; i++) {
                int col = (2 * i + 1) * in->pixWidth / (2 * out->pixWidth);
                pixels[j * out->wquads * 16 + i] = in->sprData[row * in->wquads * 16 + col];
            }
        }
    }
    *x = RealView_X(*x + Render_CameraX() + in->centerX) - out->centerX;
    *y = RealView_Y(*y + Render_CameraY() + in->centerY) - out->centerY;
}

/* Palette entries shared by the match kits and the pitch. Zero is transparent
 * on the HUD layer. The dither leaves the grass and runs behind the map visible. */
enum { WHITE = 2, BLACK = 3, SHADE = 8, RED = 10, GREEN = 14, GOLD = 15, LINE = 1 };
enum { MAP_W = 42, MAP_H = 52 };

static int mapX(int world) { return (bounded(world, 81, 590) - 81) * MAP_W / 509; }
static int mapY(int world) { return (bounded(world, 129, 769) - 129) * MAP_H / 640; }

void RealView_Radar(const D8 *d, int x, int y)
{
    for (int j = -2; j <= MAP_H + 2; j++)
        for (int i = -2; i <= MAP_W + 2; i++)
            if ((i + j) & 1) D8_Put(d, x + i, y + j, SHADE);

    D8_Fill(d, x, y, 1, MAP_H, LINE);
    D8_Fill(d, x + MAP_W, y, 1, MAP_H, LINE);
    D8_Fill(d, x, y + MAP_H / 2, MAP_W + 1, 1, LINE);
    for (int side = 0; side < 2; side++) {
        int end = y + side * MAP_H;
        int dir = side ? -1 : 1;
        D8_Fill(d, x, end, MAP_W + 1, 1, LINE);
        D8_Fill(d, x + MAP_W / 2 - 3, end - dir, 7, 1, LINE);
        D8_Fill(d, x + 9, end + dir * 7, MAP_W - 17, 1, LINE);
        for (int i = 1; i < 7; i++) {
            D8_Put(d, x + 9, end + dir * i, LINE);
            D8_Put(d, x + MAP_W - 9, end + dir * i, LINE);
        }
    }
    int32_t shirt[2] = {WHITE, RED}, shorts = 0;
    ModApi_MatchKit(0, NULL, &shirt[0], NULL, NULL);
    ModApi_MatchKit(1, NULL, &shirt[1], NULL, &shorts);
    if (shirt[1] == shirt[0]) shirt[1] = shorts;
    if (!shirt[0]) shirt[0] = WHITE;
    if (!shirt[1] || shirt[0] == shirt[1]) shirt[1] = shirt[0] == RED ? WHITE : RED;
    for (int end = 0; end < 2; end++) {
        const TeamGeneralInfo *team = end ? &_bottomTeamData : &_topTeamData;
        int side = team->teamNumber == 2;   /* the teams exchange ends at half time */
        if (!team->spritesTable) continue;
        for (int i = 0; i < 11; i++) {
            const Sprite *p = team->spritesTable[i];
            if (!p || p->sentAway) continue;
            int px = x + mapX(p->x.s.i), py = y + mapY(p->y.s.i);
            int border = shirt[side] == BLACK || shirt[side] == SHADE ? WHITE : BLACK;
            D8_Fill(d, px - 1, py - 1, 3, 3, border);
            D8_Fill(d, px - 1, py - 1, 2, 2, shirt[side]);
            if (team->playerNumber && p == team->controlledPlayer)
                D8_Fill(d, px - 1, py + 1, 2, 1, GOLD);
        }
    }
    int bx = x + mapX(_ballSprite.x.s.i), by = y + mapY(_ballSprite.y.s.i);
    D8_Fill(d, bx - 1, by - 1, 3, 3, BLACK);
    D8_Fill(d, bx - 1, by, 3, 1, GOLD);
    D8_Fill(d, bx, by - 1, 1, 3, GOLD);
    D8_Put(d, bx, by, WHITE);
}

void RealView_Indicators(const D8 *d, TeamGeneralInfo *team)
{
    if (team->playerNumber < 1 || team->playerNumber > 2) return;
    const Sprite *p = team->controlledPlayer;
    const Sprite *next = Real_NextDefender(team);
    if (next && next != p && !next->sentAway) {
        int x = RealView_X(next->x.s.i), y = RealView_Y(next->y.s.i - next->z.s.i - 20);
        for (int i = -2; i <= 2; i++) {
            int row = y - abs(i);
            D8_Put(d, x + i, row + 1, BLACK);
            D8_Put(d, x + i, row, WHITE);
        }
    }
    if (!p || p->sentAway || p->teamNumber != team->teamNumber ||
        p->playerOrdinal < 1 || p->playerOrdinal > 11) return;
    int x = RealView_X(p->x.s.i), feet = RealView_Y(p->y.s.i);
    if (x < 0 || x >= d->w || feet < 0 || feet >= d->h) return;
    int shot = 0;
    double charge = Real_Charge(team, &shot);
    double energy = Real_Energy(p);
    /* Keep the ball clear when dribbling towards the bottom of the screen. */
    int y = feet + 3, height = charge > 0 ? 8 : 3;
    int bx = RealView_X(_ballSprite.x.s.i), by = RealView_Y(_ballSprite.y.s.i - _ballSprite.z.s.i);
    if (abs(x - bx) < 14 && by >= y - 3 && by < y + height + 3) y = by + 4;
    if (y + height >= d->h) y = feet - RealView_Scale(20) - 8 - height;
    D8_Fill(d, x - 6, y, 12, 3, BLACK);
    D8_Fill(d, x - 5, y + 1, bounded((int)(energy * 10 + 0.5), 0, 10), 1,
            energy < 0.25 ? RED : energy < 0.5 ? GOLD : GREEN);
    if (charge > 0) {
        D8_Fill(d, x - 10, y + 4, 20, 4, BLACK);
        D8_Fill(d, x - 9, y + 5, bounded((int)(charge * 18 + 0.5), 1, 18), 2, shot ? GOLD : WHITE);
        D8_Put(d, x, y + 6, BLACK);
    }
}

void RealView_Overlay(void)
{
    D8 frame = {(uint8_t *)_frontbufferBasePtr, FRONTBUFFER_ROW_STRIDE_BYTES, _screen_width, _screen_height};
    if (!frame.fb || !Realistic_Live() || _inSubstitutesMenu || _showingUserStats) return;
    if (realOptions.indicators && !ModApi_PitchTilted()) {
        RealView_Indicators(&frame, &_topTeamData);
        RealView_Indicators(&frame, &_bottomTeamData);
    }
    if (realOptions.radar) {
        extern void Platform_HudLayerMark(int, int, int, int);
        int x = frame.w - MAP_W - 10, y = frame.h - MAP_H - 28;
        /* Leave the lower name strip clear and move aside for a run down the wing. */
        if (RealView_X(_ballSprite.x.s.i) > x - 14 && RealView_Y(_ballSprite.y.s.i) > y - 14)
            x = 10;
        uint8_t *hud = Platform_HudLayerBuffer();
        if (hud) {
            frame.fb = hud;
            Platform_HudLayerMark(x - 2, y - 2, MAP_W + 5, MAP_H + 5);
        }
        RealView_Radar(&frame, x, y);
    }
}
#endif
