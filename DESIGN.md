# nTune theme: "Tide"

nTune's default look ("Midnight", dark with rounded panels, is the
alternative in Settings > Look). The brief: layered
shades of blue and chunky, framed blocks everywhere. It should feel like a
classic desktop media player rebuilt for a 320×240 calculator screen: dense,
panelled, every region its own tile. It is an original design, not a
recreation of any existing skin.

## Principles

1. **Everything is a block.** Header, content, footer, now-playing, and
   panels each sit in their own framed tile. Tiles never touch: a 2 px
   gutter of the darkest blue shows between them, so the screen reads as a
   grid of blocks rather than one surface.
2. **Depth from bevels, not shadows.** Each tile has a 1 px light edge on
   top and left and a 1 px dark edge on bottom and right. Raised tiles
   (buttons) use a stronger bevel. Pressed or selected tiles flip it.
3. **Square corners.** Radius 0 everywhere. Round shapes are kept only
   where the shape carries meaning (the dwell ring, the volume knob).
4. **Blue in layers.** Five steps from near-black navy to bright sky. The
   lighter the blue, the closer the element is to you: background <
   tile < raised tile < selection < accent.
5. **Labels on strips.** Sections get a small uppercase label on a darker
   strip at the top of their tile ("NOW PLAYING", "UP NEXT", "QUEUE"),
   like a panel caption.
6. **The progress line stays sacred.** It is still exactly 1 px at y = 0,
   drawn above everything, in the accent blue. Only the hot-corner panel
   thickens it to 3 px for seeking.

## Palette

| Role | Hex | Use |
|---|---|---|
| Gutter | `#060D1A` | screen background, gaps between tiles |
| Tile | `#0F213B` | header, content, footer, panels |
| Tile raised | `#173257` | buttons, label strips, scroll track |
| Bevel light | `#2C5487` | top/left edge of tiles |
| Bevel dark | `#040912` | bottom/right edge of tiles |
| Selection | `#1E4A82` | selected row block |
| Track | `#1A2C47` | unfilled part of bars and the progress line |
| Text | `#E2EEFB` | primary |
| Text 2 | `#8FB0D6` | secondary (artist, album) |
| Text 3 | `#56769E` | hints, numbers, disabled |
| Accent (default "Sky") | `#47A3FF` | progress, playing track, play button |

Accent choices for this theme: Sky `#47A3FF`, Ice `#86D8FF`, Cobalt
`#4C72FF`, Teal `#2CC7B8`, Signal `#FFB547`, Coral `#FF7A6B`.

## Layout (320 × 240)

```
y=0    ████████████░░░░░░░░░░░░░░░  1 px progress line (accent / track)
y=2    ┌ header tile ───────────────────────────────┐  title + tabs
y=22   └────────────────────────────────────────────┘
y=24   ┌ content tile ──────────────────────────────┐
       │ rows: flat blocks, selected = solid block   │
       │ with a 3 px accent bar on the left           │
y=216  └────────────────────────────────────────────┘
y=219  ┌ footer tile ───────────────────────────────┐  mini player
y=238  └────────────────────────────────────────────┘
```
Tiles span x = 2…317 with a 2 px gutter.

### Header

The screen name on the left; on the Library screen the four lists
(Songs, Albums, Artists, Folders) follow it as small tabs, the current one a
raised block with an accent underline. Every top-level screen ends with a
**settings block** (gear) at the right edge: it is the `doc` key's button,
raised and accent-coloured while Settings is open. A search chip (magnifier
and the typed text) sits just left of it while you search.

### Now Playing

A grid of four tiles:

* **Art tile** (left, 140×140): the cover with a 4 px tile frame around it.
* **Info tile** (right, 162×140): label strip "NOW PLAYING" (or "PAUSED"),
  then title, artist (accent), album · year. At the bottom: the elapsed time
  large with the length small beside it, a **block seek bar** (5 px blocks
  with 1 px gaps, filled smoothly, clickable), and the format line
  ("Opus · 128 kbps · 48 kHz").
* **Up next tile** (full width, under both): label strip "UP NEXT" with the
  next track.
* **Output tile**: a slim strip with the output device.

### Settings

Rows sit in captioned groups (PLAYBACK, HOT CORNER, LOOK,
LIBRARY & HELP), each caption on a raised strip. The selected value shows
`< value >` in the accent so it is clear that Left and Right change it;
actions end in `>`. The accent colour row carries a small swatch. The footer
tile explains the selected row in one line instead of showing the mini
player.

### Busy and scan screens

A single centred tile with a caption strip ("USB AUDIO", "LOOKING FOR
MUSIC", "READING TAGS"), the icon in the accent and a block progress bar
like the seek bar: it fills while tags are read and a short run of lit
blocks sweeps along while folders are walked.

### Lists

Rows are flat. The selected row becomes a solid `Selection` block, with a
3 px accent bar on its left edge and no rounding. While the pointer is in
use, the row under it gets a quieter raised block, so a click's target is
always visible. The playing track's title is accent blue. The scrollbar is a
raised track with a light thumb block; row text keeps clear of it. Folders
show their own name, with where they are in the line below.

### Menus and toasts

* **Menus** are a tile with a label strip ("ACTIONS") and square-cornered
  rows.
* **Toasts and the volume display** are small raised tiles with a bevel.

### Hot-corner panel

* **The panel** is a tile with a 2 px gutter around it, so it reads as a
  block lifted off the app underneath. Its top row holds the track title,
  artist and time.
* **Transport buttons** are square raised blocks (26×26) in a row. Play is
  a larger accent-filled block with a dark icon.
* **Hover** brightens a button block. Shuffle and repeat light up in the
  accent when on.
* **Volume** sits in its own row: square − and + blocks with a segmented
  meter of 23 small blocks between them.
* **The dwell ring** in the corner keeps its round shape and sits on a
  small square tile.

## Behaviour

* Tide is the default. Settings > Theme switches to Midnight and back
  instantly; the choice is saved, and the accent list follows the theme.
* Both themes share every behaviour; only drawing changes.
* The pointer is TI-OS's own, a hardware cursor above everything nTune draws;
  nTune gives it TI-OS's plain white arrow while its screens are up. Hover
  blocks and the dwell ring only show while it does. (In the stand-alone mode
  on unknown OS versions nTune draws the same arrow itself.)
