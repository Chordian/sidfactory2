<!-- markdownlint-disable MD013 -->
<!-- markdownlint-disable MD033 -->

These are the default key mapping for macOS. For explanation about the
functions behind the keys, please consult the manual.

## Global

| Key                                    | Function                       |
| -------------------------------------- | ------------------------------ |
| <kbd>F10</kbd>                         | Load                           |
| <kbd>F11</kbd>                         | Save as...                     |
| <kbd>ctrl</kbd> s                      | Save                           |
| <kbd>&#8984;</kbd> z                   | Undo                           |
| <kbd>&#8679;</kbd><kbd>&#8984;</kbd> z | Redo                           |
| <kbd>y / n </kbd>                      | Yes / No in popup dialogs      |
| <kbd>F9</kbd>                          | 6581 / 8580                    |
| &#8679; <kbd>F9</kbd>                  | PAL / NTSC                     |
| <kbd>ctrl</kbd> <kbd>F9</kbd>          | Stereo panning layout          |
| &#8679; <kbd>ctrl</kbd> <kbd>F9</kbd>  | Stereo panning mode            |
| &#8997; o                              | reSID / ASID / USBSID-Pico     |
| &#8679; &#8997; o                      | Select USBSID-Pico SIDs        |
| <kbd>ctrl</kbd> u                      | Upper / lower case hex numbers |
| <kbd>ctrl</kbd> <kbd>F7</kbd>          | Cycle colorscheme              |
| <kbd>ctrl</kbd> <kbd>F12</kbd>         | Window width 1 / 2 / 3 / 4 SID |
| <kbd>F6</kbd>                          | File utilities                 |
| <kbd>ctrl</kbd> <kbd>F10</kbd>         | Load tune in current driver    |

## Startup

| Key           | Function                          |
| ------------- | --------------------------------- |
| <kbd>F1</kbd> | Select MIDI device for ASID       |
| <kbd>F2</kbd> | Select USBSID-Pico boards         |
| <kbd>F3</kbd> | Select SIDs on USBSID-Pico boards |

## File menu

| Key            | Function                          |
| -------------- | --------------------------------- |
| &#9166;        | Open folder / file                |
| &#9003;        | Go to parent folder               |
| &#8677;        | Switch between browser / filename |
| a..z           | Jump to file starting with...     |
| <kbd>esc</kbd> | Exit file menu                    |

## Play

| Key                      | Function                     |
| ------------------------ | ---------------------------- |
| <kbd>F1</kbd>            | Play from start              |
| <kbd>F2</kbd>            | Play from current bookmark   |
| &#8679; <kbd>F2</kbd>    | Play from current sequence   |
| &#8984; <kbd>F2</kbd>    | Play from cursor             |
| <kbd>ctrl</kbd> p        | Follow play                  |
| -                        | Fast forward                 |
| &#8679; -                | Faster forward               |
| <kbd>ctrl</kbd> 1 / 2 /3 | Mute / unmute track 1 / 2 /3 |
| <kbd>ctrl</kbd> 4 &ndash; 9 | Mute / unmute track 4 &ndash; 9 |
| &#8679; <kbd>ctrl</kbd> 1 / 2 /3 | Mute / unmute track 10 / 11 / 12 |
| &#8997; 1 &ndash; 8      | Select bookmark slot         |
| <kbd>ctrl</kbd> g        | Jump to bookmark             |
| <kbd>ctrl</kbd> m        | Set bookmark                 |

## Sequences

| Key                                           | Function                                   |
| --------------------------------------------- | ------------------------------------------ |
| &#8677;                                       | Next track / table                         |
| &#8679;&#8677;                                | Previous track / table                     |
| &#9166;                                       | Jump between order / sequence              |
| &#8984; &larr; / &rarr;                       | Move between columns                       |
| <kbd>F5</kbd>                                 | New sequence                               |
| &#8679; <kbd>F5</kbd>                         | Add line to sequence                       |
| <kbd>ctrl</kbd> f                             | Insert next unused sequence                |
| <kbd>ctrl</kbd> &#8679; f                     | Insert next empty unused sequence          |
| <kbd>&#8984;</kbd> c / v                      | Copy/paste sequence                        |
| <kbd>ctrl</kbd> d                             | Duplicate and replace sequence             |
| <kbd>ctrl</kbd> &#8679; d                     | Duplicate and append sequence              |
| `qwer`.. `zxcv`..                             | Enter note                                 |
| &#8679;`qwer`.. `zxcv`..                      | Preview note                               |
| &#8682;                                       | Lock/unlock "hear what you enter"          |
| <kbd>F3</kbd> / <kbd>F4</kbd>                 | Octave                                     |
| &#8984; &uarr; / &darr;                       | Instrument selection up / down             |
| &#8679; &#8984; &uarr; / &darr;               | Command selection up / down                |
| <kbd>ctrl</kbd> i / o                         | Add value for current instrument / command |
| &bbrk;                                        | Clear value / `---` (gate off)             |
| <kbd>ctrl</kbd> &bbrk;                        | Clear row                                  |
| &#8679; &bbrk;                                | `+++` (gate on)                            |
| &#8679; &#9166;                               | `**` (tie note)                            |
| <kbd>ctrl</kbd> &#8679; &uarr; / &darr;       | Fill upwards / downwards                   |
| &#8679; <kbd>F3</kbd> / <kbd>F4</kbd>         | Transpose sequence semitone                |
| &#8679; &#8984; <kbd>F3</kbd> / <kbd>F4</kbd> | Transpose sequence octave                  |
| &#9003;                                       | Delete _previous_ row                      |
| &#8679; &#9003;                               | Insert row                                 |
| <kbd>ctrl</kbd> &#9003;                       | Delete _previous_ row and shrink sequence  |
| <kbd>ctrl</kbd> &#8679; &#9003;               | Insert row and grow sequence               |
| <kbd>ctrl</kbd> b                             | Split sequence at cursor                   |
| <kbd>fn</kbd> &uarr; / &darr;                 | Page up / down                             |
| <kbd>fn</kbd> &larr; / &rarr;                 | To begin/end of track                      |
| <kbd>ctrl> l                                  | Set loop point                             |
| &#8997; &uarr; / &darr;                       | Increase / decrease white intervals        |
| &#8679; &#8997; &uarr; / &darr;               | Move white intervals up / down             |

## Tables

| Key                                   | Function                                                                              |
| ------------------------------------- | ------------------------------------------------------------------------------------- |
| &#8997; c / i / w / p / f / h / a / t | Jump to Commands / Instruments / Wave / Pulse / Filter / HR / Arp / Tempo             |
| &#8677;                               | Next track/table                                                                      |
| &#8679; &#8677;                       | Previous track/table                                                                  |
| <kbd>ctrl</kbd> &#9166;               | Jump to row in table (when on a row pointer)                                          |
| &#9166;                               | Edit name (for supported tables, &#9166; when done, <kbd>esc</kbd> to cancel)         |
| &#8679; &#9166;                       | Edit bit values (when on a table value, &#9166; when done, <kbd>esc</kbd> to cancel ) |

## Song order / Bookmarks

| Key                     | Function                |
| ----------------------- | ----------------------- |
| <kbd>F7</kbd>           | Select tune number      |
| &#9166;                 | Jump to song position   |
| <kbd>ctrl</kbd> &#9166; | Play from song position |
