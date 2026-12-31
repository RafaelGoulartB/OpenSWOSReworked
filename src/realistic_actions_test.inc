/* Go through the 50 Hz sampler, the alternating team poll, possession and
 * UpdateBall. A correct launch calculation alone cannot test that path. */
static int actionTests(void)
{
    int failures = 0;
    TeamGeneralInfo *team = teams[0];
    Sprite *p = team->spritesTable[1], *ball = &_ballSprite;
    int assist = g_arcadeOpts->pass_assist;
    g_arcadeOpts->pass_assist = 0;
    for (int parity = 0; parity < 2; parity++) {
        int ground = 0;
        for (enum RealKind kind = K_GROUND; kind <= K_LOW; kind++) {
            startDrill(0);
            play(12 + parity, 0);
            RealisticInput in = {.x = 30000, .y = 3900, .pass = kind <= K_DRIVEN,
                                 .shot = kind >= K_SHOT, .trigger = kind == K_POWER,
                                 .through = kind == K_THROUGH || kind == K_LOFT,
                                 .cross = kind == K_CROSS || kind == K_LOW_CROSS};
            if (kind == K_CHIP || kind == K_LOFT) in.shoulders = REAL_LB;
            if (kind == K_PLACED || kind == K_DRIVEN) in.shoulders = REAL_RB;
            int keys = in.shot || in.pass ? MATCH_FIRE : 0;
            if (kind == K_LOW || kind == K_LOW_CROSS) {
                tickInput(keys, in);
                play(2, 0);
                CHECK(Realistic_Owner() == p && Real_LastKick(team) == K_NONE);
                tickInput(keys, in);
            } else {
                for (int f = 0; f < 12; f++) tickInput(keys, in);
                int shot;
                CHECK(Realistic_Owner() == p && Real_LastKick(team) == K_NONE);
                CHECK(fabs(Real_Charge(team, &shot) - 0.4) < 0.01 && shot == in.shot);
            }
            play(3, 0);
            if (Real_LastKick(team) != kind)
                fprintf(stderr, "Kick %d, parity %d, received %d\n", kind, parity, Real_LastKick(team));
            CHECK(Real_LastKick(team) == kind && !Realistic_Owner() && ball->speed > 0);
            int high = kind == K_CROSS || kind == K_LOFT || (kind >= K_SHOT && kind != K_LOW);
            CHECK((ball->deltaZ.raw > 0) == high);
            if (!in.shot) {
                CHECK(!team->passingToPlayer && ball->deltaX.raw > 0);
                CHECK(fabs(atan2(ball->deltaY.raw, ball->deltaX.raw) - atan2(in.y, in.x)) < 0.001);
            }
            if (kind == K_GROUND) ground = ball->speed;
            if (kind == K_DRIVEN) CHECK(ball->speed > ground + 200);
        }
    }
    /* A lead pass should give a moving teammate a rendezvous ahead of him.
     * Let the actual off-ball controller run all the way to first touch. */
    startDrill(0);
    g_arcadeOpts->pass_assist = 8;
    play(12, 0);
    for (int f = 0; f < 16; f++)
        tickInput(0, (RealisticInput){.x = 30000, .through = 1});
    Sprite *receiver = team->spritesTable[4];
    place(receiver, 335, 449);
    receiver->deltaX.raw = 44000;
    play(3, 0);
    CHECK(Real_LastKick(team) == K_THROUGH && team->passToPlayerPtr == receiver);
    CHECK(team->ballX > receiver->x.s.i);
    for (int f = 0; f < 80 && !Realistic_Owner(); f++) tick(0);
    CHECK(Realistic_Owner() == receiver && ball->x.s.i > 335);
    g_arcadeOpts->pass_assist = assist;

    /* Ask for a first-time finish while the ball is still several frames
     * away. The same player must take it once, held or released. */
    for (int parity = 0; parity < 2; parity++) {
        for (int hold = 0; hold < 2; hold++) {
            incoming(1, parity, -24, 0, 1700);
            _lastTeamPlayed = team;
            _lastPlayerPlayed = team->passingKickingPlayer = team->spritesTable[2];
            team->passKickTimer = 25;
            team->passInProgress = 1;
            for (int f = 0; f < 11; f++) {
                if (!f || hold) tickInput(MATCH_FIRE, (RealisticInput){.shot = 1, .y = 30000});
                else tick(0);
            }
            CHECK(!Realistic_Owner() && Real_LastKick(team) == K_SHOT && ball->deltaY.raw > 0);
        }
    }

    /* Fake either way. No release may leak through when both keys go up.
     * A fresh tap must still work after a fake or a cancelled charge. */
    for (int i = 0; i < 3; i++) {
        startDrill(0);
        play(12, 0);
        for (int f = 0; f < 8; f++)
            tickInput(MATCH_FIRE, (RealisticInput){.shot = i != 0, .pass = i == 0});
        if (i == 2) Realistic_CancelInput(1);
        else tickInput(MATCH_FIRE, (RealisticInput){.pass = 1, .shot = 1});
        play(10, 0);
        CHECK(Realistic_Owner() == p && Real_LastKick(team) == K_NONE);
        tick(MATCH_FIRE);
        play(4, 0);
        CHECK(Real_LastKick(team) == K_GROUND);
    }

    startDrill(0);
    play(12, 0);
    tickInput(0, (RealisticInput){.rightY = 32000});
    play(3, 0);
    CHECK(Realistic_Owner() == p && ball->y.s.i > p->y.s.i + 2);
    play(16, 0);
    tickInput(0, (RealisticInput){.trigger = 1, .rightX = 32000});
    play(2, 0);
    CHECK(!Realistic_Owner() && ball->deltaX.raw > 0 && Real_LastKick(team) == K_NONE);

    int distance[3];
    for (int i = 0; i < 3; i++) {
        startDrill(0);
        play(12, 0);
        int start = p->x.raw;
        for (int f = 0; f < 30; f++)
            tickInput(MATCH_RIGHT, (RealisticInput){.x = 32000, .contain = i < 2, .trigger = i > 0});
        CHECK(Realistic_Owner() == p && Realistic_Sprinting(p) == (i == 2));
        distance[i] = p->x.raw - start;
    }
    CHECK(distance[0] > 0 && distance[0] < distance[1] && distance[1] < distance[2]);
    printf("Advanced controls and dribbling: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}
