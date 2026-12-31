/* Mirrored, fixed screens for the decision and positioning hooks. */
#include "realistic_options.h"

static int cpuTests(void)
{
    extern uint8_t _gameTime[4];
    extern uint16_t _team1TotalGoals, _team2TotalGoals;
    RealOptions saved = realOptions;
    uint8_t time[4];
    memcpy(time, _gameTime, sizeof time);
    int g1 = _team1TotalGoals, g2 = _team2TotalGoals;
    int failures = 0;
    for (int end = 0; end < 2; end++) {
        startEleven(end);
        realOptions = realDefaults;
        TeamGeneralInfo *team = teams[end], *opp = teams[!end];
        RealPlan *plan = Real_Plan(team);
        int dir, f = end ? -1 : 1;
        Sprite *p = team->spritesTable[7], *near = team->spritesTable[6], *far = team->spritesTable[9];
        Sprite *block = opp->spritesTable[3], *keeper = opp->spritesTable[0];
        int styles = 0;
        for (int t = 0; t <= TACTIC_DEFEND; t++) {
            team->tactics = t;
            styles |= 1 << Real_Style(team);
        }
        CHECK(styles == (1 << (STYLE_WIDE + 1)) - 2);
        team->tactics = TACTIC_DEFAULT;
        for (int i = 0; i < 11; i++) {
            team->spritesTable[i]->sentAway = team->spritesTable[i] != p;
            opp->spritesTable[i]->sentAway = 1;
        }
        _team1TotalGoals = _team2TotalGoals = 0;
        plan->style = STYLE_POSSESSION;
        CHECK(Real_Decide(team, p, 6, &dir).kind == K_NONE && dir == -1);
        CHECK(Real_Decide(team, p, 30, &dir).kind == K_NONE && dir == (end ? 0 : 4));
        near->sentAway = far->sentAway = 0;
        place(near, 390, 449 + f * 40);
        place(far, 336, 449 + f * 166);
        RealKick k = Real_Decide(team, p, 60, &dir);
        CHECK(k.kind == K_GROUND && k.target == near && f * k.y > 0 && k.x > 0);
        CHECK(k.ticks >= 1 && k.ticks <= 15 && fabs(hypot(k.x, k.y) - 1) < 1e-8);
        plan->style = STYLE_DIRECT;
        k = Real_Decide(team, p, 60, &dir);
        CHECK(k.kind == K_LOFT && k.target == far);

        /* Screen the forward ball and offer an outlet behind the press. */
        block->sentAway = 0;
        place(block, 336, 449 + f * 21);
        place(near, 280, 449 - f * 37);
        CHECK(Real_Decide(team, p, 8, &dir).kind == K_NONE && dir == -1);
        block->deltaY.raw = -f * 65536;
        k = Real_Decide(team, p, 8, &dir);
        CHECK(k.kind == K_GROUND && k.target == near && k.y * f < 0);
        place(block, 140, 449 + f * 90);
        place(keeper, 336, 449 + f * 300);
        keeper->sentAway = 0;
        realOptions.offside = 1;
        plan->style = STYLE_COUNTER;
        plan->order[9] = ORDER_RUN;
        place(far, 336, block->y.s.i);
        k = Real_Decide(team, p, 60, &dir);
        CHECK(k.kind == K_THROUGH && k.target == far);
        far->y.raw += f;
        CHECK(Real_Decide(team, p, 60, &dir).target != far);
        realOptions.offside = 0;

        /* Same late clock. A trailing team looks to release earlier. */
        memset(_gameTime, 0, sizeof time);
        _gameTime[2] = 8;
        _gameTime[3] = 8;
        plan->style = STYLE_POSSESSION;
        _team1TotalGoals = end;
        _team2TotalGoals = !end;
        CHECK(Real_Decide(team, p, 12, &dir).kind || dir != -1);
        _team1TotalGoals = !end;
        _team2TotalGoals = end;
        CHECK(Real_Decide(team, p, 12, &dir).kind == K_NONE && dir == -1);
        CHECK(_gameTime[2] == 8 && _gameTime[3] == 8);
        _team1TotalGoals = _team2TotalGoals = 0;
        plan->style = STYLE_WIDE;
        place(p, 150, 449 + f * 210);
        place(&_ballSprite, 150, p->y.s.i);
        place(far, 342, 449 + f * 257);
        k = Real_Decide(team, p, 40, &dir);
        CHECK(k.kind == K_CROSS && k.target == far);
        place(p, 336, 449 + f * 264);
        place(&_ballSprite, 336, p->y.s.i);
        place(keeper, 351, 449 + f * 307);
        k = Real_Decide(team, p, 25, &dir);
        CHECK(k.kind >= K_SHOT && !k.target && k.x < 0 && k.y * f > 0);

        startEleven(end);
        *plan = realDefaults.plan[0];
        int original = team->tactics;
        plan->attackShape = TACTIC_ATTACK + 1;
        plan->defenseShape = TACTIC_DEFEND + 1;
        for (int attack = 0; attack <= 1; attack++) {
            Sprite slot = {.playerOrdinal = near->playerOrdinal};
            team->tactics = attack ? TACTIC_ATTACK : TACTIC_DEFEND;
            SetPlayerWithNoBallDestination(&slot, team, 336, 449);
            team->tactics = original;
            SetPlayerWithNoBallDestination(near, team, 336, 449);
            Real_Shape(team, near, attack);
            CHECK(near->destX == slot.destX && near->destY == slot.destY && team->tactics == original);
        }
        *plan = realDefaults.plan[0];
        place(near, 266, 449);
        Real_Shape(team, near, 1);
        CHECK(near->destX == 266 && near->destY == 449);
        plan->line = plan->width = 4;
        Real_Shape(team, near, 0);
        CHECK(near->destX < 266 && (near->destY - 449) * f > 0);
        *plan = realDefaults.plan[0];
        plan->order[6] = ORDER_WIDE;
        Real_Shape(team, near, 1);
        CHECK(near->destX < 145);
        plan->order[6] = ORDER_AUTO;
        plan->transition = 4;
        Attack_Touch(team, p);
        Attack_Reset(); /* tackle */
        Attack_Touch(opp, block);
        place(near, 266, 449);
        Real_Shape(team, near, 0);
        CHECK(near->destX > 266);
        for (int t = 0; t < 40; t++) Attack_Prepare(opp, block, 0);
        place(near, 266, 449);
        Real_Shape(team, near, 0);
        CHECK(near->destX == 266);
        Attack_Reset();
    }
    realOptions = saved;
    memcpy(_gameTime, time, sizeof time);
    _team1TotalGoals = g1;
    _team2TotalGoals = g2;
    printf("CPU and shape: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}
