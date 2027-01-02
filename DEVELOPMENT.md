# Developing DUI

Wargame: Red Dragon HUD modifications and data inspection tools for executable build 131544.

| Directory | Purpose | Entry point |
| --- | --- | --- |
| [`tools/wgmod`](tools/wgmod/README.md) | Dostoyevsky UI, the freestanding 32-bit Windows HUD DLL | `src/core/wgmod.c` |
| [`tools/wgtool`](tools/wgtool/README.md) | .NET command-line tool for `.dat` and `.ndfbin` data | `src/Program.cs` |
| [`tools/re`](tools/re/) | Reverse-engineering notes and PE inspection helpers | `pe.py` |

The local `Wargame Red Dragon/` game copy and generated build output are excluded from version control.
Builds write to the tools' output directories; installing the DLL in the game is a separate step.

## Working on the HUD

```sh
sh tools/wgmod/build.sh
sh tools/wgmod/tests/run-all.sh
```

The DLL needs clang and LLVM's `llvm-dlltool` and `lld-link`; `LLVM` selects the LLVM binary directory
(default `/usr/lib/llvm/20/bin`). Host tests need Python 3, clang, 32-bit libc, and permission to run
32-bit executables. Startup, panel, rail and event fingerprint checks also need the unmodified local
`Wargame Red Dragon/WarGame3.exe`. Render previews go under `tools/wgmod/build/`.
See the [HUD README](tools/wgmod/README.md) for individual suites and native Windows validation limits.

`wgmod.c` assembles one translation unit and installs the modules listed in `src/modules/list.h`, in that order, one
patch transaction each. Implementation headers keep internal symbols static; they are included in dependency order
rather than compiled independently. Shared Windows support belongs in `runtime.h`, game ABI declarations in
`game_api.h`, and patching, hook chaining and image validation in `patch.h`. Keep each feature's native
layouts, hooks and executable fingerprints together. See the HUD README's source map for ownership.

To make an addon, start with [ADDONS.md](tools/wgmod/ADDONS.md).

A module (`src/lib/module.h`) has a folder under `src/modules/`. Its `config.h` holds its variables, its `dui.ini` defaults
and its rows on the options page, each with a `place` that decides where the row goes; its `module.h` names the installer,
what to switch off, and the modules it `needs`. Several modules may hook the same function or vtable slot: each calls on
through its own `next` pointer, and a handler that does not always do so is installed with `hook_replace`.
`tests/patches.txt` lists every address the mod patches, also with single features off or broken. When a change is meant
to patch something else, run `python3 tests/check-patches.py --update` and review the difference.

When changing hooks or native layouts, update their fingerprints and boundary regressions together.
Preserve complete patch transactions and panel teardown ordering. Simulation queries stay on the
producer thread; render callbacks consume copied data. Host mocks and fingerprint checks do not
replace native Windows playtesting.

## Releasing

Pushing a tag runs [`.github/workflows/release.yml`](.github/workflows/release.yml), which builds the DLLs on
Ubuntu 24.04 with clang 20 and publishes a GitHub release named after the tag, with `dui.zip` (the DLLs, `dui.ini`,
`INSTALL.txt` and the licences) and `dui.map`, which maps the addresses in that build's crash reports. The release description comes from
[`.github/release-notes.md`](.github/release-notes.md), so update it when the README's install steps change. A tag with a hyphen, such as `v2.0-pre`,
becomes a pre-release, described by [`.github/prerelease-notes.md`](.github/prerelease-notes.md) instead. The workflow does not run the tests, so run them before tagging.

## Working on the data tool

```sh
tools/wgtool/wgtool --help
```

The wrapper uses .NET 9 from `DOTNET_ROOT` (default `~/.dotnet`) and rebuilds when sources change.
`Program.cs` handles dispatch, `CommandLine.cs` handles arguments, `GameFiles.cs` loads loose and
packaged files, and `PackageCommands.cs` / `NdfCommands.cs` implement the command families.
`NdfEditor.cs` and `NdfFormatter.cs` own value editing and readable output.

The `vendor/moddingSuite/` subtree is adapted third-party code with a pinned upstream commit.
Prefer changes in `src/`; document necessary vendor changes in the
[data tool README](tools/wgtool/README.md). Use `ndf-check` on representative data after changing
readers or writers, and verify package replacement against a separate output copy.

## Licence

The original work here is released into the public domain under the [Unlicense](LICENSE).

**Wargame: Red Dragon is the intellectual property of Eugen Systems.** This is an unofficial, fan-made project, not
made, endorsed or supported by Eugen Systems. It includes no game files, grants no rights in the game, and needs a
legitimate copy of it. Third-party parts keep their own licences: the built-in Noto Sans glyphs are under the
[SIL Open Font License 1.1](tools/wgmod/NotoSans-OFL.txt), and `tools/wgtool/vendor/moddingSuite` is under the
[MIT License](tools/wgtool/vendor/moddingSuite/LICENSE).
