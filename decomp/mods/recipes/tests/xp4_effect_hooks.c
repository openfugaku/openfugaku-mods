/* Host stand-ins for the clarity/xp4 and color-chrome/xp4 recipe entries that xp4/fields.c
 * references weakly (test_xp4_fields.py links them into one of its two libraries). */
static int clarity_calls, clarity_value, clarity_persist;
static int blue_calls, blue_value, blue_persist;

void FM_ClaritySet(int value, int persist)
{
    ++clarity_calls;
    clarity_value = value;
    clarity_persist = persist;
}

void ColorChrome_recipeApplyBlue(int blue, int persist)
{
    ++blue_calls;
    blue_value = blue;
    blue_persist = persist;
}

void RecipesXp4_hostHooksReset(void) { clarity_calls = clarity_value = clarity_persist = 0; blue_calls = blue_value = blue_persist = 0; }
int RecipesXp4_hostClarityCalls(void) { return clarity_calls; }
int RecipesXp4_hostClarityValue(void) { return clarity_value; }
int RecipesXp4_hostClarityPersist(void) { return clarity_persist; }
int RecipesXp4_hostBlueCalls(void) { return blue_calls; }
int RecipesXp4_hostBlueValue(void) { return blue_value; }
int RecipesXp4_hostBluePersist(void) { return blue_persist; }
