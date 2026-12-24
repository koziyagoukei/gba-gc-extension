// audit-selftest: PARAMETRIZE_LABEL in a battle test (function tests only):
// the battle then plays no turn, as M4-B1d-c's first reference did.
SINGLE_BATTLE_TEST("lint fixture: label")
{
    u32 n = 0;
    PARAMETRIZE_LABEL("one turn") { n = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET);
        OPPONENT(SPECIES_WOBBUFFET);
    } WHEN {
        TURN {}
    } THEN {
        Test_MgbaPrintf("n=%d", n);
    }
}
