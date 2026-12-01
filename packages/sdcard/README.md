# sdcard

> Civ-Autoloader releases no longer ship an SD zip or bundle kaiHEN. This
> folder is the local test staging. For a release, download kaiHEN and copy
> its `sdcard/` contents to the card instead.

```text
vendor/                 pinned prebuilt files (tracked)
  hbmenu.nro            ounce-hbmenu (kaiHEN 20261128.1)
  game/main             ounce-hbloader (kaiHEN 20261128.1)
  hen/main              kaiHEN HEN (Switch 1 titles)
  ro/main               kaiHEN RO
  bootstrap.bin         kaiHEN bootstrap
  lib/*.so              kaiHEN 20261128.1 shared libraries
  system.json           kaiHEN library versions
  ounceshell/ounceshell.nro  OunceShell app (kaiHEN 20261128.1)
  plugins/ftpd.nso      optional local FTP plugin (not in the release zip)
licenses/               third-party license texts
contents/               generated staging (gitignored)
```

Stage and copy:

```sh
python3 packages/sdcard/stage.py
cp -R packages/sdcard/contents/* /Volumes/<SD>/
```

The resulting SD layout:

```text
/hbmenu.nro
/kaihen/bootstrap.bin
/kaihen/bin/game/main
/kaihen/bin/hen/main
/kaihen/bin/ro/main
/kaihen/lib/...
/kaihen/system.json
/kaihen/config/kaihen.ini   (optional user settings)
/switch/ounceshell/ounceshell.nro
/kaihen/plugins/ftpd.nso   (optional, local test only)
/licenses/...
```

## hbloader and fsp-ldr

`game/main` is the kaiHEN 20261128.1 `nx-hbloader`. It passes HEN's fsp-ldr
root to launched NROs. Older hbloaders do not, so KaiDump reports
"ExeFS access is unavailable" even when the kaiHEN protocol is current.
Update `game/main` from the release SD zip when this changes.

## Switch 1 titles

`hen/main` uses the rtld path: holding R on a 64-bit Switch 1 game, or on a
Switch 2 Edition that runs as one, opens hbmenu through nx-hbloader as the
game's `rtld`. No donor package is built and no game code is copied to the
SD card. A 32-bit Switch 1 game starts normally.

## LayeredFS

`hen/main` also carries the upstream LayeredFS support added in 20261128.1.
Game mods go in `/kaihen/contents/<folder ID>/`, in the same layout as
Atmosphère. A Switch 2 game uses its `04` program ID with the last three
digits set to `000`; a Switch 1 game without a Switch 2 Edition uses its
`01` title ID. See the kaiHEN `layeredfs/README.md` for `romfs/`, `exefs/`,
`exefs.nsp`, and IPS/NRO patch details.

`kaihen/system.json` lists the shared libraries in `kaihen/lib` with their
versions and SHA-256. Keep it with the libraries it describes.

## hbmenu version

`hbmenu.nro` is from the **kaiHEN 20261128.1** release. It includes the
language fix introduced in 20261116 (no `setMakeLanguage` lookup) and the
load-failure explanations added for the 20261127 release.

If you replace the file yourself, take it from a kaiHEN release, not from a
raw ounce-hbmenu checkout: the Switch 2 build needs portlibs that the plain
devkitPro image does not ship.

OunceShell is included as `/switch/ounceshell/ounceshell.nro`; it is a hbmenu
app, not a background service. The separate `kaihen/plugins/ftpd.nso` is the
background FTP plugin and stays local-test-only; the release SD zip excludes
it.
