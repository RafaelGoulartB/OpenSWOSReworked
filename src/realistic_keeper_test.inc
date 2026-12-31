/* Place the outfielders away from the shot and poll the defending team first. */
static Sprite *keeperScene(int end, int x, int depth)
{
    startEleven(0);
    int line = end ? 769 : 129, sign = end ? -1 : 1;
    for (int i = 1; i <= 10; i++) {
        place(teams[end]->spritesTable[i], 110 + i * 8, 449);
        place(teams[!end]->spritesTable[i], 480 + i * 8, 449);
    }
    _lastTeamPlayed = teams[!end];
    _lastPlayerPlayed = _lastTeamPlayed->spritesTable[10];
    Sprite *k = teams[end]->spritesTable[0];
    place(k, 336, line + sign * 15);
    place(&_ballSprite, x, line + sign * depth);
    _frameCount = end;
    return k;
}

static int keeperTests(void)
{
    int failures = 0;
    Sprite *b = &_ballSprite;
    for (int end = 0; end < 2; end++) {
        TeamGeneralInfo *team = teams[end], *opp = teams[!end];
        int line = end ? 769 : 129, sign = end ? -1 : 1;

        Sprite *k = keeperScene(end, 416, 90);
        tick(0);
        CHECK(k->destX > 348 && k->destX < 368);
        k = keeperScene(end, 256, 90);
        tick(0);
        CHECK(k->destX < 324 && k->destX > 304);

        /* No handling just beyond the line, even at touching distance. */
        k = keeperScene(end, 336, 89);
        place(k, 336, line + sign * 86);
        tick(0);
        CHECK(Realistic_Live() && _lastTeamPlayed == opp);

        /* On a penalty the original keeper keeps his destination between
         * positioning polls, even when the opponent has a clear path. */
        extern int16_t _penalty;
        k = keeperScene(end, 355, 96);
        _penalty = 1;
        _frameCount += 2;
        opp->playerHasBall = 1;
        tick(0);
        CHECK(k->destX == 336 && k->destY == line + sign * 15);
        _penalty = 0;

        /* Close the unmarked striker. Stay deeper with covering defence. */
        for (int cover = 0; cover <= 1; cover++) {
            k = keeperScene(end, 336, 60);
            place(_lastPlayerPlayed, 336, b->y.s.i + sign * 3);
            opp->playerHasBall = 1;
            if (cover) place(team->spritesTable[3], 336, line + sign * 40);
            tick(0);
            CHECK(cover ? sign * (k->destY - line) < 16 : sign * (k->destY - line) > 28);
        }

        /* The same near shot and launch time. Only quick reflexes get
         * across before the ball passes the keeper. */
        for (int good = 0; good <= 1; good++) {
            k = keeperScene(end, 350, 35);
            squads[end].players[0].goalieSkill = good ? 7 : 0;
            opp->passingKickingPlayer = _lastPlayerPlayed;
            opp->passKickTimer = 22;
            b->speed = 2048;
            b->destY -= sign * 500;
            b->deltaY.raw = -sign * 4 * 65536;
            tick(0);
            CHECK(good ? k->playerState == PL_GOALIE_DIVING_LOW : k->playerState == PL_NORMAL);
            for (int i = 0; i < 6 && Realistic_Live(); i++) tick(0);
            CHECK((_lastPlayerPlayed == k) == good);
            if (good) {
                CHECK(team->goalkeeperDivingRight && !Realistic_Live());
                for (int i = 0; i < 68 && team->goalkeeperDivingRight; i++) {
                    DoGoalkeeperSprites();
                    tick(0);
                }
                CHECK(!team->goalkeeperDivingRight && team->controlledPlayer == k);
            }
        }

        /* A fresh, fast shot just inside the post beats an average
         * keeper before he has time to cover the width of the goal. */
        k = keeperScene(end, 362, 65);
        opp->passingKickingPlayer = _lastPlayerPlayed;
        opp->passKickTimer = 25;
        b->speed = 2560;
        b->destY -= sign * 500;
        b->deltaY.raw = -sign * 5 * 65536;
        for (int i = 0; i < 12 && Realistic_Live(); i++) tick(0);
        CHECK(Realistic_Live() && _lastTeamPlayed == opp && sign * (b->y.s.i - k->y.s.i) < -4);

        /* Firm central shot. A spill stays live with the keeper credited
         * for the last touch, a clean catch starts the regular restart. */
        for (int good = 0; good <= 1; good++) {
            k = keeperScene(end, 336, 19);
            squads[end].players[0].goalieSkill = good ? 7 : 0;
            b->speed = 2230;
            b->destY -= sign * 500;
            b->deltaY.raw = -sign * 4 * 65536;
            tick(0);
            CHECK(_lastPlayerPlayed == k && _lastTeamPlayed == team);
            CHECK(good ? !Realistic_Live() && team->controlledPlayer == k
                       : Realistic_Live() && b->speed > 0 && sign * b->deltaY.raw > 0);
        }

        /* High catches finish the original jump before handing control
         * to the keeper. A ball above his reach must travel on. */
        for (int high = 0; high <= 1; high++) {
            k = keeperScene(end, 336, 19);
            b->z.raw = (high ? 25 : 15) * 65536;
            b->deltaZ.raw = -18000;
            tick(0);
            if (high) {
                CHECK(Realistic_Live() && _lastTeamPlayed == opp);
            } else {
                CHECK(!Realistic_Live() && team->goalkeeperDivingLeft);
                for (int i = 0; i < 32 && team->goalkeeperDivingLeft; i++) {
                    DoGoalkeeperSprites();
                    tick(0);
                }
                CHECK(!team->goalkeeperDivingLeft && team->controlledPlayer == k);
            }
        }

        /* Track a dropping cross across the six-yard box and lead a
         * through pass while the ball is still outside the penalty area. */
        k = keeperScene(end, 269, 32);
        b->speed = 1536;
        b->destX += 500;
        b->deltaX.raw = 3 * 65536;
        b->z.raw = 20 * 65536;
        b->deltaZ.raw = 30000;
        tick(0);
        CHECK(k->destX > 290 && k->destX < 336 && k->destY == line + sign * 32);
        for (int i = 0; i < 28 && Realistic_Live() && _lastPlayerPlayed != k; i++) tick(0);
        CHECK(_lastPlayerPlayed == k);

        k = keeperScene(end, 375, 127);
        opp->passInProgress = 1;
        b->speed = 1536;
        b->destY -= sign * 500;
        b->deltaY.raw = -sign * 3 * 65536;
        tick(0);
        CHECK(k->destX == 375 && sign * (k->destY - line) > 30 && sign * (k->destY - line) < 80);
        CHECK(Realistic_Live() && _lastTeamPlayed == opp);

        /* A teammate's deliberate back-pass is played with the feet. */
        k = keeperScene(end, 336, 19);
        _lastTeamPlayed = team;
        _lastPlayerPlayed = team->spritesTable[1];
        tick(0);
        CHECK(Realistic_Live() && team->goalkeeperPlaying && team->controlledPlayer == k);

        /* Advance the catch to the restart. Block the central lane,
         * then both lanes. Exercise DoPass and the long clearance. */
        for (int blocked = 0; blocked <= 1; blocked++) {
            extern uint16_t _stoppageTimerActive;
            k = keeperScene(end, 336, 19);
            tick(0);
            CHECK(!Realistic_Live() && team->controlledPlayer == k);
            play(6, 0); /* let UpdateBall raise the held ball to height 5 */
            Sprite *wide = team->spritesTable[2];
            place(team->spritesTable[1], 336, line + sign * 80);
            team->spritesTable[1]->fullDirection = end ? 0 : 128;
            place(wide, 396, line + sign * 75);
            wide->fullDirection = end ? 32 : 96;
            place(opp->spritesTable[1], 336, line + sign * 55);
            if (blocked) place(opp->spritesTable[2], 366, line + sign * 45);
            _gameStatePl = ST_WAITING_ON_PLAYER;
            _stoppageTimerActive = 60;
            _frameCount = end;
            tick(0);
            CHECK(Realistic_Live() && team->passingKickingPlayer == k);
            CHECK(blocked ? team->shooting && b->deltaZ.raw > 0
                          : team->passToPlayerPtr == wide && b->deltaX.raw > 0 && !b->deltaZ.raw);
        }
    }
    printf("Goalkeepers: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}
