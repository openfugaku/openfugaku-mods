/* Stock's UI mode for diag_check.c, writable here: diagnostics.c declares it const. */
volatile unsigned char ui_mode[1];
void set_ui_mode(unsigned char now);
void set_ui_mode(unsigned char now) { ui_mode[0] = now; }
