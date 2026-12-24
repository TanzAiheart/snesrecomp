/* Stands in for snes_settings_menu.c and snes_rewind.c (SNESRECOMP_OLD_MENUS
 * off): the host's calls stay, and do nothing. No history is kept. The host
 * does not open the save-state browser either (StateMenuPollOpen); its slots
 * still work for hotkeys and the app menu. */
#include "snes_rewind.h"
#include "snes_settings_menu.h"

void snes_rewind_set_defaults(int enabled, int depth, int interval) {
  (void)enabled; (void)depth; (void)interval;
}
void snes_rewind_configure(void) {}
void snes_rewind_shutdown(void) {}
int snes_rewind_enabled(void) { return 0; }
void snes_rewind_note_frame(void) {}
void snes_rewind_note_framebuffer(const uint32_t *fb, int width, int height) {
  (void)fb; (void)width; (void)height;
}
int snes_rewind_open(void) { return 0; }
int snes_rewind_is_open(void) { return 0; }
void snes_rewind_step(int dir) { (void)dir; }
void snes_rewind_commit(void) {}
void snes_rewind_close(void) {}
float snes_rewind_selected_seconds(void) { return 0; }
int snes_rewind_overlay_image(const uint32_t **pixels, int *w, int *h) {
  (void)pixels; (void)w; (void)h;
  return 0;
}

int snes_settings_menu_add(const SnesSettingItem *item) { (void)item; return 0; }
void snes_settings_menu_clear(void) {}
int snes_settings_menu_count(void) { return 0; }
void snes_settings_menu_open(void) {}
void snes_settings_menu_close(void) {}
int snes_settings_menu_is_open(void) { return 0; }
int snes_settings_menu_take_dirty(void) { return 0; }
int snes_settings_menu_selected(void) { return 0; }
int snes_settings_menu_new_page(void) { return 0; }
int snes_settings_menu_page(void) { return 0; }
void snes_settings_menu_back(void) {}
void snes_settings_menu_poll_nav(uint32_t inputs, uint32_t ticks_ms) {
  (void)inputs; (void)ticks_ms;
}
void snes_settings_menu_handle_key(int key, int repeat) { (void)key; (void)repeat; }
int snes_settings_menu_overlay_image(const uint32_t **pixels, int *w, int *h) {
  (void)pixels; (void)w; (void)h;
  return 0;
}
void snes_settings_menu_set_preview(int enabled) { (void)enabled; }
int snes_settings_menu_previewing(void) { return 0; }
void snes_settings_menu_set_split_labels(int on) { (void)on; }
