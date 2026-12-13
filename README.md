# UsnLens

[![Latest release](https://img.shields.io/github/v/release/binaryexploitation/UsnLens)](https://github.com/binaryexploitation/UsnLens/releases/latest)
[![License: MIT](https://img.shields.io/github/license/binaryexploitation/UsnLens)](LICENSE)
![Platform: Windows 10/11](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D6)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C)

**See what happened on an NTFS drive: every file and folder that was created, deleted, renamed or modified — even files that no longer exist.**

UsnLens is a fast, read-only Windows viewer for the NTFS change journal (the *USN journal*). Windows keeps this journal on every NTFS volume; UsnLens reads it, rebuilds full paths (including folders that were deleted), and lets you sort, filter, search and export hundreds of thousands of events instantly.

![UsnLens showing changes in C:\Windows\Prefetch over the last 24 hours](docs/screenshot.png)

## Features

- **Scan any NTFS/ReFS drive** in about a second (≈300,000 events on a typical system drive), with a progress card and cancel.
- **Virtualized event table** — scrolls smoothly through millions of rows. Sort by any column (time, event, name, folder, size, USN, type); Shift+click a header to sort by several columns.
- **Event filters** — toggle Created / Deleted / Renamed / Modified / Attributes / Other, each with a live count. Ctrl+click a chip to show only that type.
- **Time range** — type a `From` / `To` time or use presets (last hour, today, 24 hours, 7 days).
- **Search** — words in the file name, the folder, or both. Filter files vs. folders, and "still on disk" vs. "gone".
- **Folder tree** — the drive's folders with event totals; click one to see only what happened inside it.
- **Details panel** — full path, every reason flag in plain words, whether the file still exists, its current path and size, IDs, and the file's complete history.
- **Deleted folders** — paths of folders that no longer exist are reconstructed from the journal itself and marked as such.
- **CSV export** of exactly what is shown (filters and sort applied). UTF-8, RFC 4180 quoting, with protection against spreadsheet formula injection.
- **Save / open scans** (`.usnlens` files) to look at a snapshot later or on another PC — no administrator rights needed to open one.
- **English and Romanian** interface, dark and light themes, per-monitor DPI aware.
- **Command-line companion** `usnlens-cli` with the same engine, for scripts.

## Read-only by design

UsnLens never writes to the drive, the journal, or your files:

- the volume is opened with `GENERIC_READ` only;
- it only uses `FSCTL_QUERY_USN_JOURNAL` and `FSCTL_READ_USN_JOURNAL` (never create/delete journal);
- live file checks open files by ID with `FILE_READ_ATTRIBUTES` only.

## Administrator rights

Reading a volume's change journal requires administrator rights. By default the executable carries a manifest that asks for elevation (UAC) when it starts. If you build it with `-DUSNLENS_REQUIRE_ADMIN=OFF`, UsnLens starts normally and shows a clear banner with a **Restart as administrator** button; saved scans can still be opened without elevation.

## Download / build

Requirements: Windows 10 or 11, Visual Studio 2022 (Desktop development with C++) and CMake 3.24+ (the one bundled with Visual Studio works). Git must be on `PATH`; dependencies are fetched automatically at configure time.

```powershell
git clone https://github.com/binaryexploitation/UsnLens.git
cd UsnLens
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The output is in `build\Release`:

| File | What it is |
| --- | --- |
| `UsnLens.exe` | the app (single portable .exe, static runtime) |
| `usnlens-cli.exe` | command-line version |
| `usnlens_tests.exe` | unit tests |

### Run the tests

```powershell
ctest --test-dir build -C Release --output-on-failure
```

- `unit` — parsing of USN_RECORD_V2/V3 buffers (including malformed ones), path reconstruction, filtering, sorting, time parsing, CSV escaping and snapshot round-trips. Runs anywhere.
- `live_journal` — creates, renames and deletes a temp file, then scans the real system drive and checks that the journal reports it. It needs an elevated shell and is reported as *skipped* otherwise.

## Using the app

1. Pick a drive and press **Scan** (or `F5`).
2. Narrow down with the event chips, search box (`Ctrl+F`), time range and folder tree.
3. Click a row for details; right-click for copy / open folder / "only this file".
4. **Export CSV** (`Ctrl+E`) or **Save scan…** (`Ctrl+S`); **Open scan…** with `Ctrl+O`.

Command-line options for the app: `UsnLens.exe --scan C:` starts scanning a drive, `UsnLens.exe file.usnlens` opens a saved scan.

## Command line

```text
usnlens-cli <drive | scan.usnlens> [options]
  --only LIST     event types: created,deleted,renamed,modified,metadata,other
  --search TEXT   words that must appear in the name or folder
  --from TIME     local time, YYYY-MM-DD[ HH:MM[:SS]]
  --to TIME       local time (a bare date means the end of that day)
  --gone | --exists
  --files | --folders
  --close-only    only the final record of each change
  --sort KEY      time,name,folder,event,size,usn,type; prefix '-' for descending
  --limit N       print at most N rows (default 20; 0 = all)
  --csv FILE      write the matching rows as CSV
  --no-check      skip checking whether files still exist (faster)
  --save FILE     save the whole scan as a .usnlens file
```

Example — files deleted today that are really gone, newest first, as CSV:

```powershell
usnlens-cli C: --only deleted --gone --from 2026-12-13 --sort -time --csv deleted.csv
```

## How it works

1. `FSCTL_QUERY_USN_JOURNAL` gives the journal's range; `FSCTL_READ_USN_JOURNAL` reads every record (V2 and V3) up to the current end, in 1 MB batches.
2. Folder IDs are resolved to paths with `OpenFileById` + `GetFinalPathNameByHandleW`. Folders that no longer exist are rebuilt from their own journal records (name + parent), walking up to a known folder.
3. Every file seen is checked once (in parallel) to see whether it still exists and how big it is now.
4. Names are stored once in a string pool with lowercase copies, so filtering and sorting 300k+ rows takes a few milliseconds.

Project layout: `src/core` (journal parsing, model, queries, CSV, snapshots — no UI), `src/app` (Dear ImGui + Direct3D 11 interface), `src/cli`, `tests`.

## Credits

- [Dear ImGui](https://github.com/ocornut/imgui) (MIT) for the interface, [doctest](https://github.com/doctest/doctest) (MIT) for tests.
- Inspired by [JournalTrace](https://github.com/ponei/JournalTrace) by ponei. UsnLens is an independent C++ rewrite with its own code and design; no source code was copied.

## License

[MIT](LICENSE)
