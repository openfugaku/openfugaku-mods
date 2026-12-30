/* Host fixtures advance the same topology change sources as lib/menu. */
unsigned int menu_test_settings_generation, menu_test_presentation_generation;
unsigned int x70_settings_generation(void) { return menu_test_settings_generation; }
unsigned int x70_menu_page_presentation_generation(void) { return menu_test_presentation_generation; }
