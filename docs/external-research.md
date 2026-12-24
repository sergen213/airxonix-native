# External research: AirXonix

Looked up on 2026-12-24. **Confirmed** = stated by the developer, or read by us in the bytes of a supplied program. **Claimed** = said by a
shop, a player or another project; not checked here. Projects on GitHub are in [github-research.md](github-research.md).

## The game in the developer's words

| Subject | Statement | Source |
|---|---|---|
| Idea | A 3D remake of *Xonix*: fly over the field and cut off areas that contain no balls | [AxySoft](https://axysoft.com/airxonix/index.htm) |
| Losing a life | A ball must not touch the open trail; mines move on the filled areas and must be avoided | same |
| Time | Limited in every level | same |
| Bonuses | Extra life, score, more time, slower balls and mines | same |
| Content | 5 types of games, more than 80 levels in the full version | same |
| Needs | 3D graphics card, DirectX 7, 300 MHz | same. The [manual of a full version](https://oldgamesdownload.com/readme/airxonix-windows-readme-english/) says 166 MHz, 32 MB, Windows 95 to XP |
| Credits | Program: Vladimir Savin. Music and sound: Maksim Zozulya. Art: George Soy Weird, Vadim Sobolev | manual |

Bonuses that the pages above leave out: a news entry of August 2000 speaks of "new bonuses" in 1.30
([archived news](https://web.archive.org/web/20020806035243/http://www.axysoft.com/news.php3)); a collector names them as speed and
surprise ([Internet Archive](https://archive.org/details/airxonix_versions), claimed).

**Controls**, from the manual: arrow keys move. Backspace restarts the level, five times per game. Escape aborts, Pause or P pauses, Ctrl+M
changes the music, Ctrl+R restarts the game, Ctrl+Q leaves to the menu. In menus Enter or Space chooses, Escape or Backspace goes back.
Keys, joystick buttons and axes can be assigned. There is no mouse control. The joystick has to be switched on in the start dialog.

**Start dialog**, from the manual: graphics device, resolution, high-quality objects, high-quality textures, mip-mapping, vertical blank,
sound, joystick and its sensitivity.

## Versions

| Version | Date | Changes | Status |
|---|---|---|---|
| 1.21b | 2000-07-27 | First public beta | Confirmed: [news](https://web.archive.org/web/20020806035243/http://www.axysoft.com/news.php3) |
| 1.30 | 2000-08-23 | Joystick, new bonuses and effects, a score table per game type, picture errors on Voodoo and i740 fixed | Confirmed: same |
| 1.35 | 2000-12-08 | New effects and music, bugs fixed | Confirmed: same |
| 1.36 | 2001-05-31 | Minor bugs fixed | Confirmed: same |
| "1.37" | 2001 to 2002 | Said to be the only version with saved games, and with better music | Claimed: [Internet Archive](https://archive.org/details/airxonix_versions). The version is missing in the news list, which was read as of August 2002 |
| 1.40 | – | Said to support high refresh rates | Claimed: same |
| 1.41 | – | Font and interface | Claimed: same. The [old menu page](https://www.axysoft.com/menu1plus.htm) names 1.41 |
| 1.45 | by 2007-05 | Current shareware version, 3.5 MB | Confirmed: [AxySoft](https://axysoft.com/index.htm). Date: [CHIP](https://www.chip.de/downloads/AirXonix_13002372.html) |

**"1.37" is a label, not what the program says.** Confirmed in all six supplied builds: `program.exe` contains the text
`Version 1.35g (8-Jan-2001)`, although the files were linked in September 2001 and December 2002. Identify a build by its SHA-256, never by its version text.

## Builds and editions

| Edition | Evidence | Status |
|---|---|---|
| Greenstreet, Europe, CD | `program.exe` SHA-256 `438afaad4bc5…`, linked 2001-09-26 | Confirmed: supplied. Released 2001-11-09 according to [GameFAQs](https://gamefaqs.gamespot.com/pc/565890-airxonix/data) |
| Milka promotion, CD | English `444d8f32885c…`, linked 2002-12-09; Bosnian, Croatian, Serbian, Slovene, linked 2002-12-17 | Confirmed: supplied |
| Microforum, Italy | MD5 `887e9f6ff24a…`, linked 2001-05-13, also says 1.35g | Claimed: [AirXonix-Revived](https://github.com/XSauroxPlayer/AirXonix-Revived/blob/main/NOTES.md). Not among our builds |
| Sinapsa, Israel | MD5 `7b1030cf6f1c…`, called 1.37 | Claimed: [airxonix-hd](https://github.com/dor2500/airxonix-hd). Not among our builds |
| eGames, USA | 2001 | Claimed: [GameFAQs](https://gamefaqs.gamespot.com/pc/565890-airxonix/data) |
| X3D Technologies, USA | 2003, "X3D AirXonix" | Claimed: [BestOldGames](https://www.bestoldgames.net/airxonix), [Internet Archive](https://archive.org/details/Nova_X3DAirXonix_USA) |
| Alawar | Full version without an installer; a Russian version | Claimed: manual, [Old-Games.ru](https://www.old-games.ru/game/4752.html) |
| Kellogg's promotion | 18 MB ISO | Claimed: [Internet Archive](https://archive.org/details/airxonix_202501) |

Redump lists two European discs, [38723](http://redump.info/disc/38723/) and [85301](http://redump.info/disc/85301/). The Internet Archive copies are
one BIN of about 20.9 MB with a small CUE, so raw sectors are a real case for our import. Only the file lists were read; nothing was
downloaded. [My Abandonware](https://www.myabandonware.com/game/airxonix-iid) offers 1.36, 1.37, the Milka CD and the 1.45 trial.

**Trial version.** Seven levels, no time limit, in 1.45: [Wine AppDB](https://appdb.winehq.org/objectManager.php?sClass=version&iId=17482) and
[CHIP](https://www.chip.de/downloads/AirXonix_13002372.html) (claimed).

**Phones.** *AirXonix* for iPhone and iPad appeared in September 2015, by the same programmer, with touch control and the same count of games and
levels ([AxySoft](https://www.axysoft.com/ax/)). It is a separate product. Nothing about its rules may be taken as evidence for Windows.

## Problems on present systems

| Problem | Reported for | Source | Status here |
|---|---|---|---|
| Does not start; "Creating Texture Surfaces error". Cause given: Direct3DX stores private data on each texture and needs `SetPrivateData` | 1.35g, Windows 10 and 11 | [AirXonix-Revived](https://github.com/XSauroxPlayer/AirXonix-Revived/blob/main/NOTES.md) | Claimed. Our `ddraw7.cpp` implements the call |
| Does not start without Windows 8 compatibility mode | 1.45, Windows 11 | [DxWnd forum, 2023](https://sourceforge.net/p/dxwnd/discussion/general/thread/9ec928a475/) | Claimed |
| Starts without trouble | Windows 7 | [Old-Games.ru, 2015](https://www.old-games.ru/game/4752.html) | Claimed |
| Only full screen, only 4:3, at most 1400×1050 | 1.41 | [DxWnd forum, 2020](https://sourceforge.net/p/dxwnd/discussion/general/thread/618b032452/) | Confirmed for our builds in code: 4:3 only, width up to 1600. The list also depends on the monitor |
| Pointer invisible over the window | 1.45 in a window | [DxWnd forum, 2023](https://sourceforge.net/p/dxwnd/discussion/general/thread/9ec928a475/) | Intended: the game has no mouse and answers `WM_SETCURSOR` itself |
| Returns to the title at level 8 of the classic game | 1.45 | [DxWnd forum, 2020](https://sourceforge.net/p/dxwnd/discussion/general/thread/618b032452/) | Fits the seven levels of the trial version (our inference) |
| About 64 pictures per second, uneven, and up to 4 % slow through rounding | 1.35g, Windows | [AirXonix-Revived](https://github.com/XSauroxPlayer/AirXonix-Revived/blob/main/NOTES.md) | The code fits: `GetTickCount`, at least 6 ms, mean cut to whole milliseconds. With our 8 ms step nothing is lost in the mean |
| Low frame rate, better with DXVK | 1.45, Wine 10 | [Wine AppDB, 2025](https://appdb.winehq.org/objectManager.php?sClass=version&iId=17482) | Claimed. Ratings: Gold (10.0), Silver (9.17), Platinum (8.5); did not run in 1.1.31 |
| Uneven in Wine, smooth in Proton GE | version not given | [Reddit](https://www.reddit.com/r/linux_gaming/comments/1txk0s8/ive_managed_to_run_airxonix_smoothly/) | Claimed |

A useful detail for wide screens, claimed by AirXonix-Revived: when the view becomes wider, the edges of the sea around the field and of the menu
backdrop show and have to be extended, and the status display must be placed apart from the scene.

## Reviews

| Source | Judgement |
|---|---|
| [PC-Welt, 2000-12-10](https://www.pcwelt.de/article/1118125/xonix-klassiker-in-neuem-gewand.html) | News item with a description; mentions enemies that destroy captured area. It says a level needs 100 %, which conflicts with AxySoft's "majority of the field" |
| [CHIP](https://www.chip.de/downloads/AirXonix_13002372.html) | "Very good" |
| [Old-Games.ru](https://www.old-games.ru/game/4752.html) | 7 of 10; striped balls destroy captured area |
| Adrenaline Vault, 2000 | One of its twelve best shareware games, according to [AxySoft's news](https://web.archive.org/web/20020806035243/http://www.axysoft.com/news.php3); the article itself was not found |

## Not found or not reachable

- PCGamingWiki refused access (HTTP 403), and a web search showed no page for AirXonix. **Not conclusive.**
- ProtonDB: no entry found. The game was never seen on Steam.
- MobyGames and CNET refused access; dates from there are not used.
- No native Linux version, no patch by AxySoft outside the versions above, and no published source code were found.
- Middleware: none is named anywhere. The program links only Microsoft's Direct3DX and C runtime; mixing and music are AxySoft's own code.
