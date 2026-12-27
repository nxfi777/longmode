# Name, logo, colours

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="wordmark-on-dark.svg">
  <img src="wordmark-on-light.svg" alt="Longmode" width="430">
</picture>

**The name** is one word with a capital L: Longmode. In two words, "long mode" is AMD's name for the 64-bit state of an x86 processor.

**The mark** is the first o of the name, stretched to twice its height, with a dot at its right end. It's a long o. It's also a switch that is on, and a ring with something at its core, as the kernel sits in ring 0.

| File | Use |
|---|---|
| `wordmark-on-dark.svg`, `wordmark-on-light.svg` | The name. The first choice wherever there is room |
| `symbol.svg` | The mark alone, in one colour, from 32 pixels up |
| `symbol-small.svg` | The same, drawn fuller for sizes below that |
| `favicon.svg` | For browser tabs |
| `icon.svg` | The app's icon as a flat picture. The app itself uses `Source/VirtualIntelMac/AppIcon.icon` |

Leave room of at least half the mark's height on every side. The dot stays on the right: on the left, the switch is off.

| Colour | On dark | On light |
|---|---|---|
| Ground | `#2a2028` | `#f4f1f6` |
| Text and the ring | `#f5f1e9` | `#2a2028` |
| The dot | `#e0b252` | `#a87a1e` |
| Second ground, for measurements | `#16322e` | |

The purple is that of the ceramic on early Intel processors, the green that of a circuit board, and the gold that of the contacts. Gold means one thing only: this bit is set. Don't use it as decoration. For small text on light ground take `#8f6410`, because the lighter gold is too pale there.

**Type** is Archivo, wide for headlines and normal for everything else. Martian Mono is for registers and code. Both are free, and `site/fonts` has them.

The code is free to change and to pass on. If you publish a version of your own, please give it a name and a logo of its own as well, as we did.
