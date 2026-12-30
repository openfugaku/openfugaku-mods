#ifndef FM_AE_BKT_CHOICES_H
#define FM_AE_BKT_CHOICES_H

/* Menu label, stored value, settings name. */
#define FM_AE_BKT_FRAMES(X) \
    X("+3", FRAMES_PLUS_3, "plus_3") \
    X("+/-3", FRAMES_PM_3, "pm_3") \
    X("-3", FRAMES_MINUS_3, "minus_3")

#define FM_AE_BKT_STEPS(X) \
    X("1/3 EV", 0, "1_3") \
    X("2/3 EV", 1, "2_3") \
    X("1 EV", 2, "1") \
    X("1 1/3 EV", 3, "4_3") \
    X("1 2/3 EV", 4, "5_3") \
    X("2 EV", 5, "2") \
    X("2 1/3 EV", 6, "7_3") \
    X("2 2/3 EV", 7, "8_3") \
    X("3 EV", 8, "3")

#define FM_AE_BKT_SEQUENCES(X) \
    X("0 > - > +", 0, "zero_minus_plus") \
    X("- > 0 > +", 1, "minus_zero_plus") \
    X("+ > 0 > -", 2, "plus_zero_minus")

#endif
