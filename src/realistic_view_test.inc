/* Included by the standalone REALISTIC self-test. No window or game assets. */
#include "realistic_view.h"

static int viewTests(void)
{
    int failures = 0;
    RealView saved = realView;
    startEleven(0);
    realView = (RealView){0};
    RealView_Track(0, 336, 272, 168 << 16, 304 << 16, NULL);
    CHECK(!RealView_Zoomed() && RealView_X(336) == 168 && RealView_Y(440) == 136);
    CHECK(RealView_X(536) >= 336);
    RealView_Track(1, 336, 272, 168 << 16, 304 << 16, NULL);
    CHECK(RealView_Zoomed() && RealView_Scale(16) == 14 && RealView_X(536) >= 336);
    RealView_Track(2, 336, 272, 168 << 16, 304 << 16, NULL);
    CHECK(RealView_Scale(16) == 12 && RealView_X(536) < 336 && RealView_Y(440) == 136);

    /* The last pixel of a pan must belong to the stadium at every aspect. */
    static const int widths[] = {320, 336, 484, 565, 650, 672};
    for (int zoom = 0; zoom <= 2; zoom++) {
        for (unsigned i = 0; i < sizeof widths / sizeof widths[0]; i++) {
            int w = widths[i], h = w == 320 ? 200 : 272;
            RealView_Track(zoom, w, h, (672 - w) << 16, (880 - h) << 16, NULL);
            CHECK(RealView_X(672) == w && RealView_Y(880) == h);
            CHECK(realView.x16 >= 0 && realView.y16 >= 0);
        }
    }
    Sprite moving = {0};
    moving.deltaX.raw = 5 << 16;
    moving.deltaY.raw = -65536;
    RealView_Track(0, 336, 272, 168 << 16, 304 << 16, &moving);
    CHECK(RealView_X(336) == 166 && RealView_Y(440) == 137);
    moving.deltaX.raw = -moving.deltaX.raw;
    RealView_Track(0, 336, 272, 168 << 16, 304 << 16, &moving);
    CHECK(RealView_X(336) == 168);
    for (int i = 0; i < 180; i++)
        RealView_Track(0, 336, 272, 0, 0, NULL);
    CHECK(!realView.leadX16 && !realView.leadY16);

    uint8_t pixels[64 * 64] = {0}, tile[16 * 16];
    D8 d = {pixels, 64, 64, 64};
    RealView_Track(2, 336, 272, 0, 0, NULL);
    memset(tile, 7, sizeof tile);
    RealView_Tile(&d, 0, 0, tile);
    memset(tile, 9, sizeof tile);
    RealView_Tile(&d, 16, 0, tile);
    CHECK(pixels[11] == 7 && pixels[12] == 9 && pixels[23] == 9 && !pixels[24]);
    RealView_Track(2, 336, 272, 120 << 16, 160 << 16, NULL);
    for (int j = 0; j < 16; j++) tile[j * 16 + 1] = 78;
    RealView_Tile(&d, 80, 144, tile);
    CHECK(pixels[RealView_Y(144) * 64 + RealView_X(81)] == 78);
    RealView_Track(2, 336, 272, 0, 0, NULL);
    SpriteGraphics src = {.sprData = tile, .centerX = 8, .centerY = 12, .pixWidth = 16, .nlines = 16, .wquads = 1};
    SpriteGraphics scaled;
    int16_t x = 24 - Render_CameraX(), y = 20 - Render_CameraY();
    RealView_Sprite(&scaled, &src, &x, &y, 0);
    CHECK(x + scaled.centerX == 24 && y + scaled.centerY == 24);
    CHECK(scaled.pixWidth == 12 && scaled.nlines == 12 && scaled.sprData[11] == 9);
    CHECK(src.pixWidth == 16 && src.sprData == tile);

    memset(pixels, 0, sizeof pixels);
    RealView_Radar(&d, 10, 5);
    CHECK(pixels[31 * 64 + 31] == 2 && pixels[31 * 64 + 32] == 15);
    memset(pixels, 0, sizeof pixels);
    TeamGeneralInfo *team = teams[0];
    team->controlledPlayer = team->spritesTable[7];
    team->playerNumber = 1;
    place(team->controlledPlayer, 40, 40);
    RealView_Indicators(&d, team);
    CHECK(pixels[34 * 64 + 30] == 14);
    memset(pixels, 0, sizeof pixels);
    place(&_ballSprite, 40, 45);
    RealView_Indicators(&d, team);
    CHECK(!pixels[34 * 64 + 30] && pixels[39 * 64 + 30] == 14);
    RealView_Begin(0);
    CHECK(!realView.scale && !realView.leadX16 && !realView.leadY16);
    realView = saved;
    return failures;
}
