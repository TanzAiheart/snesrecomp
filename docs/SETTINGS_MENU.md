# In-game settings menu: title items, pages and audio

The desktop host's settings menu (`runner/src/snes_settings_menu.h`) is a
full-screen panel over the frozen game, opened by `[KeyMap] SettingsMenu`
(default Escape) or `[Controller] SettingsGesture` (default Select+L) when the
title sets `SnesDesktopHostGame.settings_menu = 1`. The host lists its own
display, audio, RetroAchievements and system items; a title adds its own from
its `on_machine_ready` hook with `snes_settings_menu_add`. Items read and
write through callbacks, so the menu holds no settings of its own.

## Pages (sub-lists)

Every item lives on a page. Page 0 is the main list and the default, so a
menu built without pages is the flat list it always was.

```c
static void jukebox_left(void *ud) { /* stop the preview song */ }

void my_title_menu_items(void) {
  const int jukebox = snes_settings_menu_new_page();
  snes_settings_menu_add(&(SnesSettingItem){
      .kind = kSnesSetting_Page, .label = "Jukebox", .target = jukebox,
      .page_left = jukebox_left, .help = "Play any song in the game."});
  for (int i = 0; i < song_count; i++)
    snes_settings_menu_add(&(SnesSettingItem){
        .kind = kSnesSetting_Action, .label = song_names[i],
        .action = play_song, .ud = (void *)(intptr_t)i, .page = jukebox});
}
```

- `snes_settings_menu_new_page()` returns a fresh page id (1, 2, ...).
- A `kSnesSetting_Page` item shows `>` and opens page `target` on A or Right.
  The opened page is titled with the item's label and starts on its first
  selectable item.
- Items with `.page = id` are listed only on that page. They may be added in
  any order, and while the page is shown.
- B (or Escape, Backspace) goes back to the list that opened the page, with
  its selection restored; on the main list it closes the menu. The key or
  gesture that opened the menu closes it from any page.
  `snes_settings_menu_back()` does the same from an Action item ("Back").
- `page_left(ud)` on the Page item runs whenever its page is left: by B, by
  `snes_settings_menu_back()`, or by the menu closing while the page (or a
  page below it) is open. Pages nest up to 8 deep; closing runs each
  `page_left`, innermost first, and the next opening starts on the main list.
- `snes_settings_menu_page()` returns the page shown (0 for the main list).
  `snes_settings_menu_selected()` still returns an index into all items in the
  order they were added.

`tests/host/settings_menu_test.c` covers navigation across interleaved pages,
nesting, back, `page_left` and a flat menu (run by `tests/run_c_tests.sh`
where SDL headers are found; `SNESRECOMP_TEST_SDL3_INCLUDE=<dir>` supplies
them without pkg-config).

## Audio while the menu is open

By default the host pauses the audio device while the menu is open. A title
that wants sound there (a jukebox page playing songs from a private SPC core)
sets `SnesDesktopHostGame.settings_menu_audio`, a function the host asks when
the menu opens and on every menu pump. While it returns nonzero the device
runs and plays the host streaming voices of `mod_audio.h`
(`snes_mod_audio_play_stream`) only. The guest stays frozen and its own
audio (S-DSP ring, MSU-1, clips) is neither produced nor consumed. See
[MOD_PACKAGES.md](MOD_PACKAGES.md#streaming-voices).
