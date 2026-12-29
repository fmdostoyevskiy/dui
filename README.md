# DUI (Dostoyevsky UI)
tldr: A mod for Wargame: Red Dragon to improve the UI and port features from Warno.
- Fully compatible with vanilla multiplayer
- Line of sight tool, like in Warno
- Visible orders, like in Warno
- Scrollable event log with configurable audio notifications
- Much more intuitive unit view UI
- Clearer unit labels
- Compact side UI
- Planes show exact repair times
- Artillery salvos from you or your teammates leave a clear marker
- See exact decimal income in team games
- Wanted to be able to see the morale effect of an artillery strike without clicking on each unit individually?

Slopcode warning: vibe coded with Claude.

## Features
### Line of Sight Tool
Hold down Alt to see a mesh showing the unit's exact line of sight. Double tap to toggle, or left click on the ground to freely move it around. If you additionally use the sidebar redesign (see below) you also get access to rings showing your unit's stealth/optics thresholds, weapons range, supply units' supply, and a cone showing the direction of armored units' front armor.

Note: only works when a single unit is selected; having stacks or multiple units selected will not show any of the above.

### Visible orders
Move/unload/attack/whatever orders will now visibly show on the ground, including queued orders. Styles/logic ported from Warno. By default only selected units show their orders; an option makes all your units show them all the time.

### Redesigned unit view UI
Wargame's HUD is actually really good out of the box (unlike Warno's) but there are still certain things that are either arbitrarily hidden from the player, unclear, or require you to have a pre-existing understanding of game mechanics to interpret correctly. All that's been fixed:
- See a unit's exact morale numbers (only for your own team)
- See exact second numbers when a unit is aiming/reloading (no more guessing how much of an ATACMS's 240 second reload you have left from the aiming squares)
- See when a unit is aligning it's turret before aiming
- See exact ammo/salvo counts that Eugen hides by default
- Muted color palette with colors for low stats, so urgent things pop out immediately
- It now takes the same amount of space regardless of how many units are selected

### Redesigned siderail
The base game's right side of HUD is atrocious. It takes up an enormous amount of space and never goes away, despite that most of the space is functionally useless. That part has been replaced with a slim siderail with an optional collapsible player list. The player list also clearly separates surrendered players from ones in-game and highlights players with high ping.

### Improved unit labels
Base game's unit labels were done quite well, but certain things were inefficient.
- Instead of the easily-missable panic indicator, units now have a morale ring surrounding the label.
- The low ammo/health/fuel indicators have been slimmed down
- The aiming indicator has been redesigned, and is much easier to make out now.
- Crits now show a one-word description indicating exactly what the effect is instead of a lore-friendly-but-abstract effect
- Stunned units now have a dashed label, with a timer indicating the duration of the stun

### Improved multi-unit selection
Redesigned the UI for multi-unit selection. Now, it shows you unit health and actions, stays out the way, and allows you to select the same kinds of unit easily and quickly. Also, shows graphically view your command groups.

### Artillery ring
When either you or a player places down an artillery order, a ring is put on the map, showing the radius, exact number of shots, HE, and travel time for each round. No more having to remember where exactly you placed the order down.

### Event log
A fully configurable events/notification system that lets you see all important events at a glance and control if they make a sound. Custom sounds are supported, with a good deal of configurability. Yes, you can make exact voice-acted lines for when a specific objective is taken now.

### Airport panel shows exact seconds until planes are resupplied
Self-explanatory.

### Point counter shows decimals points for income/stored points in team games
Self-explanatory.

### Minimap shows NESW markers
Self-explanatory.

### Use consistent objective names on both blue and red
Redfor uses a really stupid adaptation of the Russian phonetic alphabet for objective names. Not only does this complicate communication, it's not even immersive since the names are adapted however Eugen felt like it and the order of the letters is still based on the English alphabet. Use all-NATO objectives for both sides, or all-PACT if you hate yourself I suppose.

### Visible orders
Self-explanatory. Movement orders, unload, resupply, reverse, attack, etc. are all visible on the map when you make them. No more wondering if your Tunguska is about to travel through an ATGM killzone unintentionally.

## Installation and configuration
Please navigate to the [releases section](https://github.com/fmdostoyevskiy/dui/releases) and download the latest version of `dui.zip`. Copy all the files into your game's installation folder. To update, repeat the process overwriting the existing files. To uninstall, delete the files.

Due to legal restrictions, I am not allowed to redistribute the game's font with this mod. A placeholder (Noto) is used by default. If you want the mod's fonts to match the game's, also download the Bombardier font from [this link](https://www.dafont.com/bombardier.font) and place BOMBARD_.ttf into the game's folder.

All the features are configurable and can be enabled/disabled at will by editing the .ini file that comes with the mod. The default configuration comes with everything enabled. Edit to your liking.

## Stability
The mod has received fairly thorough testing from about a dozen individuals throughout its development. However, due to the intrusive nature of how it works, it may cause crashes. Please report any bug reports to me, either through Github or directly any other platform I'm on.
