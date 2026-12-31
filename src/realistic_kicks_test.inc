/* Included by realistic_training.c alongside the other drill tests. */
#include "realistic_v2.h"

static int kickTests(void)
{
    int failures = 0;
    int power = g_arcadeOpts->pass_power, assist = g_arcadeOpts->pass_assist, shots = realOptions.shotAssist;
    g_arcadeOpts->pass_power = 100;
    g_arcadeOpts->pass_assist = realOptions.shotAssist = 0;
    startDrill(0);
    TeamGeneralInfo *team = teams[0];
    Sprite *p = team->spritesTable[1], *q = team->spritesTable[4], *b = &_ballSprite;
    Sprite saved = *b;
    RealLaunch tap[K_LOW + 1];
    for (int kind = K_GROUND; kind <= K_LOW; kind++) {
        /* Manual input is neither rounded to a sprite bearing nor drawn to
         * the nearby teammate. Clamp both ends of the 0.6 second charge. */
        int last = 0;
        for (int t = 0; t <= 16; t++) {
            RealKick kick = {kind, 30000, -1100, t, NULL};
            RealLaunch r = Real_Ballistics(team, p, kick);
            CHECK(!r.target && fabs(r.y / r.x + 1100. / 30000) < 1e-12);
            CHECK(fabs(hypot(r.x, r.y) - 1) < 1e-12);
            CHECK(t == 1 || t == 16 ? r.speed == last : r.speed > last);
            if (t == 1) tap[kind] = r;
            last = r.speed;
        }
        g_arcadeOpts->pass_power = 140;
        RealLaunch full = Real_Ballistics(team, p, (RealKick){kind, 0, 0, 1, NULL});
        CHECK(full.x == 1 && full.y == 0);
        CHECK(full.speed == (kind < K_SHOT ? (tap[kind].speed * 140 + 50) / 100 : tap[kind].speed));
        g_arcadeOpts->pass_power = 100;
    }
    CHECK(!memcmp(&saved, b, sizeof saved) && !team->passingToPlayer && !team->passToPlayerPtr);
    CHECK(tap[K_DRIVEN].speed > tap[K_GROUND].speed && !tap[K_DRIVEN].dz && !tap[K_THROUGH].dz);
    CHECK(tap[K_CROSS].dz > 0 && tap[K_LOFT].dz > 0 && !tap[K_LOW_CROSS].dz);
    CHECK(tap[K_POWER].speed > tap[K_SHOT].speed && tap[K_PLACED].speed < tap[K_SHOT].speed);
    CHECK(tap[K_CHIP].speed < tap[K_PLACED].speed && tap[K_CHIP].dz > tap[K_SHOT].dz && !tap[K_LOW].dz);

    /* Sweep the eight animation sectors, including the wrap across north. */
    const double rad = 3.141592653589793 / 180;
    for (int deg = 0; deg < 360; deg++) {
        p->direction = ((deg + 22) / 45) & 7;
        double x = sin(deg * rad), y = -cos(deg * rad);
        place(b, p->x.s.i, p->y.s.i);
        RealLaunch r = Real_Ballistics(team, p, (RealKick){K_SHOT, x, y, 6, NULL});
        CHECK(fabs(r.x - x) < 1e-12 && fabs(r.y - y) < 1e-12);
    }
    startDrill(0);
    g_arcadeOpts->pass_power = REAL_PASS_POWER_DEFAULT;
    g_arcadeOpts->pass_assist = 6;
    place(q, 357, 449);
    for (int sign = -1; sign <= 1; sign += 2) {
        q->deltaY.raw = sign * 24000;
        for (int kind = K_THROUGH; kind <= K_LOW_CROSS; kind++) {
            RealLaunch a = Real_Ballistics(team, p, (RealKick){kind, 1, 0, 8, NULL});
            CHECK(a.target == q && sign * a.y > 0 && fabs(atan2(a.y, a.x)) <= 6 * rad + 1e-12);
        }
        q->deltaY.raw = sign * 65536;
        RealLaunch fast = Real_Ballistics(team, p, (RealKick){K_LOW_CROSS, 1, 0, 8, NULL});
        CHECK(fast.target == q && fabs(atan2(fast.y, fast.x) - sign * 6 * rad) < 1e-12);
    }
    place(q, 357, 469);
    RealKick cross = {K_CROSS, 1, 0, 8, NULL};
    CHECK(!Real_Ballistics(team, p, cross).target);
    q->deltaY.raw = -40000; /* running into the cone */
    CHECK(Real_Ballistics(team, p, cross).target == q);
    q->sentAway = 1;
    CHECK(!Real_Ballistics(team, p, cross).target);
    q->sentAway = 0;

    /* Explicit CPU passes do not need assistance. A clearance with only a
     * vector must not pick a receiver even with maximum human assistance. */
    team->playerNumber = 0;
    g_arcadeOpts->pass_assist = 0;
    RealLaunch foot = Real_Ballistics(team, p, (RealKick){K_GROUND, 0, 0, 5, q});
    CHECK(foot.target == q && fabs(foot.y / foot.x - 20. / 120) < 1e-12 && !foot.dz);
    g_arcadeOpts->pass_assist = 10;
    RealLaunch clear = Real_Ballistics(team, p, (RealKick){K_GROUND, 10, 1, 5, NULL});
    CHECK(!clear.target && fabs(clear.y / clear.x - 0.1) < 1e-12);

    /* Exercise the field's real gravity and friction in midfield. At the
     * same range a loft drops to the feet and a cross arrives for a header. */
    const enum RealKind kinds[] = {K_LOFT, K_CROSS, K_CHIP, K_POWER};
    const int charge[] = {8, 8, 8, 12};
    for (int i = 0; i < 4; i++) {
        startDrill(0);
        p->direction = 4;
        place(p, 237, 446);
        place(q, 237, i ? 589 : 574); /* loft leads a stationary runner by 15 */
        RealLaunch r = Real_Ballistics(team, p, (RealKick){kinds[i], 0, 1, charge[i], NULL});
        CHECK(r.target == (i < 2 ? q : NULL) && r.y > 0.999);
        b->speed = r.speed;
        b->deltaZ.raw = r.dz;
        b->destY += 2048;
        int peak = 0, end = i < 2 ? 589 : 549;
        for (int f = 0; f < 70 && b->y.s.i < end; f++) {
            UpdateBall();
            if (b->z.s.i > peak) peak = b->z.s.i;
        }
        CHECK(b->y.s.i >= end && b->z.s.i <= 15);
        if (i == 0) CHECK(peak > 10 && b->z.s.i <= 3);
        if (i == 1) CHECK(b->z.s.i >= 5 && b->z.s.i <= 10 && b->deltaZ.raw < 0);
        if (i == 2) CHECK(peak > 15 && b->deltaZ.raw < 0);
    }

    /* Both ends of the pitch, with the same near miss and a deliberately
     * wide shot. Changing the human aid cannot change a CPU decision. */
    for (int end = 0; end < 2; end++) {
        startDrill(1);
        TeamGeneralInfo *side = teams[end];
        Sprite *shooter = side->spritesTable[1];
        int forward = end ? -1 : 1;
        side->playerNumber = end + 1;
        shooter->direction = end ? 0 : 4;
        place(shooter, 370, 449 + forward * 217);
        place(b, 370, 449 + forward * 220);
        RealKick close = {K_SHOT, 0, forward, 8, NULL};
        realOptions.shotAssist = 0;
        CHECK(!Real_Ballistics(side, shooter, close).x);
        realOptions.shotAssist = 6;
        RealLaunch corrected = Real_Ballistics(side, shooter, close);
        CHECK(corrected.x < 0 && corrected.x > -0.105 && corrected.y * forward > 0);
        CHECK(370 + 100 * corrected.x / fabs(corrected.y) <= 367);
        RealLaunch wide = Real_Ballistics(side, shooter, (RealKick){K_SHOT, .2, forward, 8, NULL});
        CHECK(fabs(wide.x / wide.y - .2 * forward) < 1e-12);
        side->playerNumber = 0;
        CHECK(!Real_Ballistics(side, shooter, close).x);
    }

    startDrill(0);
    realOptions.shotAssist = 0;
    RealKick straight = {K_SHOT, 1, 0, 8, NULL};
    PlayerInfo *info = &squads[0].players[1];
    info->position = POS_RIGHT_WING;
    place(b, 237, 452);
    RealLaunch strong = Real_Ballistics(team, p, straight);
    info->position = POS_LEFT_WING;
    RealLaunch weak = Real_Ballistics(team, p, straight);
    CHECK(!strong.y && weak.y && weak.speed < strong.speed);
    place(b, 237, 449);
    p->direction = 6;
    CHECK(Real_Ballistics(team, p, straight).y != 0);
    p->direction = 2;
    p->deltaY.raw = 65536;
    CHECK(Real_Ballistics(team, p, straight).y > 0);
    p->deltaY.raw = 0;
    Sprite *marker = teams[1]->spritesTable[1];
    marker->sentAway = 0;
    place(marker, 239, 449);
    RealLaunch hurried = Real_Ballistics(team, p, straight);
    RealLaunch again = Real_Ballistics(team, p, straight);
    CHECK(hurried.y && hurried.x == again.x && hurried.y == again.y);
    RealLaunch placed = Real_Ballistics(team, p, (RealKick){K_PLACED, 1, 0, 8, NULL});
    CHECK(fabs(placed.y) < fabs(hurried.y));
    info->finishing = info->shooting = info->ballControl = 7;
    RealLaunch composed = Real_Ballistics(team, p, straight);
    CHECK(fabs(composed.y) < fabs(hurried.y) && composed.speed > hurried.speed);

    g_arcadeOpts->pass_power = power;
    g_arcadeOpts->pass_assist = assist;
    realOptions.shotAssist = shots;
    startDrill(0);
    printf("REALISTIC ballistics: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}
