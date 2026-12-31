# A cartridge with a clock

The board of *Tengai Makyou Zero* has an RTC-4513 that runs on a battery. The game
waits on it: eggs, shop hours, festivals, the player's birthday. This is what the
framework does with it, and what a title adds. The chip is `runner/src/snes/rtc4513.c`.

## What works by itself

| Situation | What happens |
|---|---|
| The program is closed | `save.rtc`, beside `save.srm`, holds the date and the host's time. At the next start the time between is added. |
| Paused, slow, rewound, an old save state loaded | The clock is brought back to real time, at the distance the game itself set (`RtlCartClockUpdate`). It never goes back. |
| Fast forward | It waits, so real time catches up. |
| The game saves | The background save writes `save.rtc` too. |
| Scripts, captures, replays, netplay, `SNESRECOMP_RTC_EPOCH` | It stays on emulated time, so a run repeats. `SNESRECOMP_RTC_FOLLOW=0` or `1` overrides that. |

A `save.rtc` whose time stamp (the last 8 bytes) is zero starts at the host's date: use
that for saves you hand out, or they jump by the years since they were made.

## What a title adds

- **A way to skip the waits.** `RtlCartClockSkip(seconds)` moves the clock forward as if the
  console had been off that long. Any game with a clock has to cope with that, so nothing
  else needs changing. Android: return true from `hasClock()` ([APP_MENU.md](APP_MENU.md)).
  PC: `cart_clock_skip = 1` in the host descriptor binds Ctrl+T, Alt+T and Shift+T.
- **Today's date in a new game.** The game may offer the year it came out. A
  [mod hook](MOD_HOOK.md) where the screen fills in its defaults can put the host's date
  there. Check the years the screen accepts, and that the birthday's screen, which may
  share the code, keeps its own default.

## Checks worth making

- A wait in progress at a few minutes, a day, a month: does it end, and does anything spoil?
- A countdown on screen: is it this clock, or frames? Only the first moves with a skip.
- The clock set back: the game should count no time, not a huge one.
- An input script has `clock <seconds>`.
