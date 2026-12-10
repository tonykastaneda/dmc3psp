# In-game Options and Debug Menu v2

The pause menu’s **Options** entry currently opens the debug menu directly. Give it a dedicated Options screen so the PSP port feels like a retail release, with debug tools still easy to reach during testing on a physical PSP.

## In-game Options

Use the supplied retail screenshots as the reference for the menu entries and hierarchy, with a layout designed for the PSP display.

| Entry | Behavior |
| --- | --- |
| **Game Options** | Opens the gameplay settings listed below. |
| **Language** | Choose from the game languages supported by the PSP build. Make this setting editable between missions. |
| **Subtitles** | Choose from the available subtitle languages. |
| **Volume** | Use a single slider to adjust the game’s audio independently of the PSP system volume. |
| **Control** | View and change PSP button assignments or restore the default controls. |
| **Default** | Restore the default player settings. |
| **Debug** | Open the existing debug menu. **Start + Select** also opens it directly. |
| **Exit** | Return to the pause menu. |

Use the PSP system controls for screen brightness. Follow the repository rules for the owner’s credit on the Options screen. [Credit rules](CLAUDE.md)

Retail PSP games support in-game volume controls. *Monster Hunter Freedom Unite* offers music and effects volume settings, and *Death Jr. II: Root of Evil* offers music, voice, and effects settings. The single **Volume** slider follows the supplied reference. [Monster Hunter Freedom Unite manual](https://device.report/m/d259545b534553ad745fef860d1c9126b082da8575088bfb75f5917f7b0cd585) · [Death Jr. II manual](https://device.report/m/8d780531cd17dcd8e5defbe27a9304c5566de10d82c3474bbfd6a5cee1365a53.pdf#page=8)

### Game Options

- **Turbo** switches between Normal and Turbo game speed.
- **Lock-on Display** toggles the on-screen target marker while locked on.
- **Exit** returns to the Options screen.

## Debug → Cheats

Add a **Cheats** submenu alongside the existing debug tools. Show each toggle’s On or Off state and the current value for each editable stat.

| Cheat | Behavior |
| --- | --- |
| Infinite Health | Toggle whether damage reduces Dante’s health. |
| Infinite Orbs | Toggle whether purchases deduct from the red orb balance. |
| Edit Orbs | Set the current red orb balance to an exact amount. |
| Add Style XP | Pick a style and add a specified amount of XP through its normal progression. |
| Edit Style Level | Pick a style and set its level within the supported range. |
| Edit Gun Level | Pick a gun and set its upgrade level within the supported range. |

Apply confirmed edits during the current session so testing can resume immediately. Use D-pad controls that make both small adjustments and large values practical on the PSP.

## PSP build behavior

- The current build includes English game text and English cutscene subtitles. **Subtitles** switches between English and Off. The **Language** row shows English.
- **Volume** controls music, sound effects, and cutscene audio. **Control** swaps button assignments with Left and Right. Menu navigation uses the standard PSP buttons.
- In a numeric cheat editor, Left and Right select a digit, Up and Down change its value, X applies, and Circle cancels.
- Style XP applies to Dante’s four levelable styles. New games start at Lv1. Older saves retain the port’s previous Lv3 style behavior and base gun levels. An explicit game save stores style XP, gun levels, and the orb balance. The infinite toggles apply for the session.
- The Shotgun uses six, eight, or ten pellets at Lv1, Lv2, or Lv3. The port uses estimated damage bonuses of 20% per upgrade on its damage-based gun hit paths. [Style progression reference](https://w.atwiki.jp/dmc3/pages/18.html)
