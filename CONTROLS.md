# Controls and PC settings

[Project home](README.md) · [Installation and save transfer](docs/INSTALL.md)

These are the **0.1 defaults**. Existing settings retain your saved bindings. Open **Options → Controls** to change primary and alternate bindings or choose **Reset PC controls**.

Click the ready title screen or press a keyboard key to begin. Modifier keys alone, held keys, and system shortcuts do not advance it. Tutorials use **Interact** (default **E**) to dismiss. Supported prompts follow your bindings and active input device; some original controller illustrations may remain.

## Menus

| Action | Mouse and keyboard |
| --- | --- |
| Select a menu item | Point and click; W/S or arrow keys |
| Move between tabs or change a value | Click the arrows; A/D or left/right arrows |
| Confirm a native menu selection | Enter; E or Space where supported |
| Back | Escape or Backspace |
| Pause / Start | Escape during gameplay; F1 |
| Scroll a supported list | Mouse wheel or its scrollbar |
| Adjust a supported slider | Click an arrow, click the bar, or drag |

Pause information panels and Extras lists support clickable scroll arrows, track clicks, and thumb dragging. Native selection and locked-content rules still apply.

The new PC settings support mouse input, keyboard arrows and Enter, or controller navigation. Use the D-pad or left stick to navigate, A to confirm, and B to go back. In these pages, right click also goes back; during a display preview, it reverts the preview.

## Gameplay

| Action | Default binding |
| --- | --- |
| Move | W / A / S / D |
| Look | Mouse; I / J / K / L as keyboard fallback |
| Walk | Ctrl |
| Sprint | Shift |
| Interact / use | E |
| Flashlight | F |
| Left-hand melee / fire gun | Left mouse |
| Right-hand melee / aim gun | Right mouse |
| Melee block | Middle mouse; inactive with guns |
| Gun melee | V |
| Hook modifier | Q |
| Kick | Space |
| Throw | G |
| Drop weapon | B; alternate Down arrow |
| Stun gun | T; alternate Up arrow |
| Check health / ammunition | H |
| Forensic tools | R |
| Objectives | Tab |
| Quick Save | F5 |
| Quick Load | F9 |

**Gun melee** is a separate action and can be rebound. It uses the native gun-bash path while a supported firearm is held. Q remains the hook modifier; it is not the dedicated gun-melee binding.

Unsupported Lean actions are not shown in the controls list.

## Investigation and tools

The actions below use the same rebindable gameplay controls. For example, changing **Interact** changes the E prompt.

| Action | Default input |
| --- | --- |
| Zoom in / examine | Hold right mouse |
| Select an evidence choice | W / S |
| Accept the choice | E |
| Move between stacked choices | A / D |
| Exit examination | Left mouse |
| Submit investigation choices | H, when Submit is available |
| Open the tool wheel | Hold R |
| Select a tool | Move the mouse toward it while holding R |
| Equip the selected tool | Release R |
| Camera focus | W / S |
| Take a picture | E |
| Exit camera | R |
| Pan the GPS map | W / A / S / D |
| GPS zoom | I / K |
| GPS view action | E |
| Change GPS floor | G / Shift |

The tool wheel uses the original arrow artwork for selection feedback. Controller selection remains available; keyboard directional selection is also available before mouse selection takes over.

To tune a television antenna, grab it with **Interact** and move the mouse. Its position stays steady when the mouse stops. Follow the on-screen **Release** binding; controller stick and I/J/K/L adjustment remain available.

To drag a corpse, aim at a reachable body part and hold **Interact** for about **0.6 seconds**. Release the key to keep holding it; another hold drops it. Normal taps retain their original interactions. Opening a menu, losing focus, or losing the interaction releases the body.

## Options

Open **Options** from the main or pause menu. The four categories are **Audio**, **Graphics**, **Controls**, and **Saves**. Pause Options waits for the handheld animation to finish.

### Audio

Adjust the original volume controls and the PC speaker output. Available output choices include automatic, mono, stereo, 5.1, and 7.1. The original audio mix is 5.1; 7.1 output is routing of that mix, not a newly authored 7.1 soundtrack.

### Graphics

- **Display:** fullscreen, borderless or windowed mode, resolution, aspect ratio, frame-rate controls, and VSync.
- **Quality:** rendering and filtering options, anti-aliasing, motion blur, and film grain.
- **Camera:** field-of-view adjustments.
- **HUD:** a status-HUD toggle; prompts and subtitles remain visible.
- **Cinematics:** framing, zoom, and drawn-border controls.

**Original 16:9** is the default. **Match display**, **21:9**, and **32:9** are experimental choices under Aspect ratio; menus and the HUD stay centered at their original proportions. See [ultrawide setup and limitations](docs/INSTALL.md#experimental-ultrawide) before testing them.

Cinematic zoom crops the image while preserving its proportions. Turning drawn borders off cannot remove black bars encoded inside a video; those require cropping. The original targeting-crosshair toggle is under Controls.

Display changes have a **15-second confirmation timer**. If the selected mode is unusable, let the timer expire to revert it.

### Controls

The scrolling page combines the original game/controller preferences with mouse sensitivity, mouse-Y inversion, and the keyboard/mouse binding list. It includes look sensitivity, controller layout, targeting crosshairs, subtitles, vibration, and auto aim / lock-on.

**Text language** switches the original game text and subtitles between **English** and **Español** when you choose **Apply**, without restarting. Turn **Subtitles** on for dialogue captions. The added PC settings labels remain in English. **Reset PC controls** preserves your language choice.

Select a primary or alternate binding and press the desired key or mouse button. **Cancel binding** cancels capture, and **Clear binding** clears that slot. Escape or controller B cancels; Delete clears. Reserved or conflicting bindings are rejected with an explanation. Menu navigation and the keyboard controller aliases below remain available independently of gameplay bindings.

### Saves

The page lists the native checkpoint and available archived checkpoints. **Load selected** follows the original load/confirmation flow. **Save now** is available in eligible paused gameplay. Deleting an archived checkpoint requires confirmation and does not delete the current native checkpoint.

Quick Save and Quick Load use the same native save system and its restrictions. They do not capture arbitrary running state.

### Applying changes

**Apply** saves the draft. **Back** leaves the edit page and returns to category navigation; unapplied changes are discarded. A failed settings write reports the error and restores the previous live settings.

In a portable installation, PC settings are stored in **game/settings.toml** and saves in **game/hdd**. See [save-transfer instructions](docs/INSTALL.md#saves-and-settings).

## Controller support and keyboard aliases

Physical controllers remain available on their configured runtime ports. Keyboard/mouse input is assigned to a player port and merges with that controller's report. The new in-game menus support controller navigation; the launcher provides mouse and keyboard focus navigation.

The default mappings have been exercised with focused checks and selected live paths, not every controller model or every campaign interaction.

These fixed aliases can help with a remaining native Xbox prompt:

| Xbox input | Keyboard alias |
| --- | --- |
| A | Numpad 0 |
| B | Numpad 1; Backspace |
| X | Numpad 2 |
| Y | Numpad 3 |
| LB | Numpad 4 |
| RB | Numpad 6 |
| Left-stick press | Numpad 7 |
| Right-stick press | Numpad 9 |
| Back | Numpad 5 |
| Start | Numpad 8; F1 |

## Mouse focus

The game captures the mouse during gameplay and releases it in menus. Switching away, minimizing, or opening host UI releases the cursor and clears pending mouse movement and button input. Click inside the gameplay window to recapture after switching away; that first click does not attack.

Mouse look uses raw relative movement. Windows pointer settings are not changed. Mouse sensitivity is separate from the controller's stick sensitivity.
