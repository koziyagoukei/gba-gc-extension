// audit-selftest: what the lint accepts. A comment may say %x or
// PARAMETRIZE_LABEL; a function test may use PARAMETRIZE_LABEL.
SINGLE_BATTLE_TEST("lint fixture: good")
{
    u32 n = 0;
    PARAMETRIZE { n = 1; }  /* not PARAMETRIZE_LABEL */
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET);
        OPPONENT(SPECIES_WOBBUFFET);
    } WHEN {
        TURN {}
    } THEN {
        Test_MgbaPrintf("n=%d %S %.*s 100%%", n, gText_EmptyString2, 2, "ab");
    }
}

TEST("lint fixture: a function test")
{
    u32 n = 0;
    PARAMETRIZE_LABEL("one") { n = 1; }
    EXPECT_EQ(n, 1);
}
