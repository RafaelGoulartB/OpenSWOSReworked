#include "realistic_offside.h"
#include "realistic_v2.h"

static int offsideTests(void)
{
    extern uint16_t _gameState, _foulXCoordinate, _foulYCoordinate, _whichCard;
    extern TeamGeneralInfo *_lastTeamPlayedBeforeBreak;
    int failures = 0, saved = realOptions.offside;
    realOptions.offside = 1;
    for (int end = 0; end < 2; end++) {
        startEleven(end);
        TeamGeneralInfo *team = teams[end], *opp = teams[!end];
        Sprite *passer = team->spritesTable[7], *runner = team->spritesTable[10];
        Sprite *back = opp->spritesTable[2], *keeper = opp->spritesTable[0];
        int dir = end ? -1 : 1, line = 449 + dir * 80;
        for (int i = 0; i < 11; i++) {
            place(opp->spritesTable[i], 100 + i * 16, 449 - dir * 30);
            place(team->spritesTable[i], 100 + i * 16, 449 - dir * 60);
        }
        place(passer, 370, 449 - dir * 10);
        place(&_ballSprite, 370, 449 - dir * 7);
        place(runner, 370, 449);
        Offside_Kick(team, passer);
        CHECK(!Offside_Touch(team, runner)); /* halfway itself */

        /* Keeper out, last two defenders level, one outside the camera.
         * A sent-off defender on the goal line cannot play a runner onside. */
        place(keeper, 144, 449 + dir * 20);
        place(opp->spritesTable[1], 160, line);
        place(back, 180, line);
        back->onScreen = 0;
        opp->spritesTable[3]->sentAway = 1;
        place(opp->spritesTable[3], 200, line + dir * 150);
        place(runner, 370, line);
        Offside_Kick(team, passer);
        place(runner, 370, line + dir * 12);
        CHECK(!Offside_Touch(team, runner)); /* ran beyond the line after release */
        place(opp->spritesTable[1], 160, line + dir * 30);
        place(&_ballSprite, 370, runner->y.s.i);
        Offside_Kick(team, passer);
        CHECK(!Offside_Touch(team, runner)); /* level with the ball */
        place(&_ballSprite, 370, 449);
        place(passer, 370, line + dir * 2);
        Offside_Kick(team, passer);
        CHECK(!Offside_Touch(team, passer));

        place(passer, 370, 449);
        _gameStatePl = ST_WAITING_ON_PLAYER;
        Offside_Kick(team, passer);
        _gameStatePl = ST_GAME_IN_PROGRESS;
        CHECK(!Offside_Touch(team, runner));
        Offside_Kick(team, passer);
        CHECK(!Offside_Touch(opp, back) && !Offside_Touch(team, runner));
        Offside_Kick(team, passer);
        CHECK(!Offside_Touch(team, team->spritesTable[5]) && !Offside_Touch(team, runner));
        Offside_Kick(team, passer);
        Realistic_Stop();
        CHECK(!Offside_Touch(team, runner));
        realOptions.offside = 0;
        Offside_Kick(team, passer);
        realOptions.offside = 1;
        CHECK(!Offside_Touch(team, runner));
        Offside_Kick(team, passer);
        realOptions.offside = 0;
        CHECK(!Offside_Touch(team, runner));
        realOptions.offside = 1;
        static const int exempt[] = {ST_GOAL_OUT_LEFT, ST_GOAL_OUT_RIGHT, ST_CORNER_LEFT, ST_CORNER_RIGHT,
                                     ST_THROW_IN_FORWARD_RIGHT, ST_THROW_IN_BACK_LEFT};
        for (unsigned i = 0; i < sizeof exempt / sizeof *exempt; i++) {
            _gameState = exempt[i];
            Offside_Kick(team, passer);
            _gameState = ST_GAME_IN_PROGRESS;
            CHECK(!Offside_Touch(team, runner));
        }

        /* A single fractional step beyond the line, then a run back. The
         * ball rebounds to him rather than the designated receiver. */
        place(runner, 370, line);
        runner->y.raw += dir;
        team->passToPlayerPtr = team->spritesTable[9];
        place(team->passToPlayerPtr, 200, line + dir * 20);
        team->passingToPlayer = team->passInProgress = 1;
        _lastTeamPlayed = team;
        _lastPlayerPlayed = passer;
        int fouls = team->teamStatsPtr->foulsConceded;
        Offside_Kick(team, passer);
        CHECK(Realistic_Live());
        _lastTeamPlayed = opp; /* keeper parry, no controlled recovery */
        _lastPlayerPlayed = keeper;
        place(back, 180, line + dir * 60);
        place(runner, 370, 449 - dir * 12);
        place(&_ballSprite, 369, runner->y.s.i);
        _ballSprite.destX = 430;
        _ballSprite.speed = 1200;
        tick(0);
        CHECK(!Realistic_Owner() && _gameStatePl == ST_STOPPED && _gameState == ST_FOUL);
        CHECK(_lastTeamPlayedBeforeBreak == opp && _foulXCoordinate == 370 && _foulYCoordinate == 449 - dir * 12);
        CHECK(!team->passInProgress && !team->passToPlayerPtr && !_ballSprite.speed && !_ballSprite.deltaX.raw);
        CHECK(!_whichCard && !runner->cards && team->teamStatsPtr->foulsConceded == fouls);

        /* Emulate the restart transition without running the presentation. */
        _gameStatePl = ST_GAME_IN_PROGRESS;
        _lastTeamPlayed = opp;
        _lastPlayerPlayed = back;
        Offside_Kick(opp, back);
        _gameState = ST_GAME_IN_PROGRESS;
        CHECK(Offside_DirectGoal());
        CHECK(!Offside_Touch(team, passer) && !Offside_DirectGoal());
    }
    startDrill(1);
    Sprite *target = teams[0]->spritesTable[3];
    place(target, 330, 550);
    Offside_Kick(teams[0], teams[0]->spritesTable[1]);
    CHECK(!Offside_Touch(teams[0], target) && Realistic_Live());
    realOptions.offside = saved;
    printf("Offside: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}
