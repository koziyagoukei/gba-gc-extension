// audit-selftest: a Test_MgbaPrintf conversion the test runner lacks (%x, as
// M4-B1d-c's first E7LREF line had: it printed nothing and shifted the rest).
SINGLE_BATTLE_TEST("lint fixture: printf")
{
    u32 sel = 3;
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET);
        OPPONENT(SPECIES_WOBBUFFET);
    } WHEN {
        TURN {}
    } THEN {
        Test_MgbaPrintf("E7LREF lab=%d sel=%x "
                        "pp=%u", 250, sel, 1);
    }
}
