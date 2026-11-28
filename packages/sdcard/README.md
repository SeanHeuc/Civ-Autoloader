# sdcard

```text
vendor/                 pinned prebuilt files (tracked)
  hbmenu.nro            ounce-hbmenu
  game/main             ounce-hbloader
  hen/main              kaiHEN HEN
  ro/main               kaiHEN RO
  bootstrap.bin         kaiHEN bootstrap
  hen-options.txt       kaiHEN options
  plugins/ftpd.nso      optional FTP plugin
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
/kaihen/hen-options.txt
/kaihen/plugins/ftpd.nso   (optional)
/licenses/...
```

## hbloader and fsp-ldr

`game/main` is the kaiHEN 20261127.1 `nx-hbloader`. It passes HEN's fsp-ldr
root to launched NROs. Older hbloaders do not, so KaiDump reports
"ExeFS access is unavailable" even when the kaiHEN protocol is current.
Update `game/main` from the release SD zip when this changes.

## Switch 1 titles

`hen/main` carries the [kaihen-switch1-titles][s1] change: holding R on a
Switch 1 game opens hbmenu in that game's process, without needing a Switch 2
game first. Stock HEN only armed Switch 2 content attributes, so an R-held
Switch 1 launch just started the game.

The first R-launch of a Switch 1 game builds the shared donor package on the
console (`/kaihen/bin/s1/default.nsp`, about 15 seconds, the game starts
normally while it is written). Every R-launch after that opens hbmenu. The
package contains that game's own code, so it is built from your copy and is
not something to share. A game can also have its own package at
`/kaihen/bin/s1/<program ID>.nsp`, which HEN prefers; delete either file to
have HEN build it again.

[s1]: https://github.com/ignotusbucius/kaihen-switch1-titles

## hbmenu version

`hbmenu.nro` is from the **kaiHEN 20261116** release: ounce-hbmenu
`43845d2`, which no longer looks up the system language at startup. The
previous build (`d7e10c0`) called `setMakeLanguage`, which returns
2345-0011 on consoles whose language is not in the settings service's list
for applications, and the menu then did not start.

If you replace the file yourself, take it from a kaiHEN release, not from a
raw ounce-hbmenu checkout: the Switch 2 build needs portlibs that the plain
devkitPro image does not ship.

OunceShell is intentionally not included.
