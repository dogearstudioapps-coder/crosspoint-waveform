# CrossPoint + Waveform

This is [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
with one addition: **Waveform**, an on-device companion for the Waveform task and
habit app for Android by [Dog Ear Studio](https://dogearapps.com). Setup guide:
[dogearapps.com/waveform/x4-pro.html](https://dogearapps.com/waveform/x4-pro.html).
Upstream CrossPoint keeps interactive apps and new sync connectors out of scope,
so this lives in its own fork.

**Upstream base:** `crosspoint-reader/develop` at
[`fc2de15`](https://github.com/crosspoint-reader/crosspoint-reader/commit/fc2de152c9c1725a166434139f17f11a8e8a3636)
("feat: move NotoSerif to optional SD font (#4022)", CrossPoint 1.6.5), the parent
of the first Waveform commit on `main`.
[Compare fc2de15...main](https://github.com/dogearstudioapps-coder/crosspoint-waveform/compare/fc2de152c9c1725a166434139f17f11a8e8a3636...main)
shows everything this fork adds.

## What it does

Home → **Waveform** opens on the Habits tab. It has four tabs:

- **Today** and **Upcoming**: tap a task to check it off; hold it to see its subtasks.
- **Habits**: tap to check in for today (habits with a daily goal count up, then clear).
- **Lists**: the Inbox and your lists.

The + button adds a task. The text goes through the phone's quick-add parser when it
syncs, so "Call mom tomorrow 5pm !high #Family" lands in Family, due tomorrow at 5 PM.
The sync button connects to WiFi (usually the phone's hotspot), finds the phone, pairs
once with a 4-digit code, sends changes made offline and stores the phone's snapshot.

**Settings → Sleep Screen → Waveform habits** shows your habits while the reader sleeps:
today's check-ins and a two-week strip per habit, as of the last sync. Before the
first sync it shows the default sleep screen.

Data lives on the SD card under `/.crosspoint/waveform/`. The wire protocol is in
[docs/waveform-sync.md](docs/waveform-sync.md).

## Where the code is

| Path | What |
|---|---|
| `src/waveform/` | Offline model, SD-card store and the HTTP client (no UI) |
| `src/activities/waveform/` | The Waveform screens, the sync screen and the habits sleep screen |
| `src/components/icons/waveform.h`, `waveformIcons.h` | Home menu icon and the header + icon |
| `test/waveform_model/` | Host tests for the model (views, outbox, JSON) |

Upstream files touched: the Home menu (`HomeActivity`, `CoverGridHomeUi`), the
activity manager (`goToWaveform`), the Lyra theme's menu icons, the sleep screen
setting (`CrossPointSettings`, `SettingsList`, `SleepActivity`, `english.yaml`), and `platformio.ini`
(the `x4pro-waveform` environment below).

## Building

```
git clone --recursive https://github.com/dogearstudioapps-coder/crosspoint-waveform.git
cd crosspoint-waveform
pio run -e x4pro-waveform
```

The firmware is `.pio/build/x4pro-waveform/firmware.bin`. Flash it at
crosspointreader.com → Flash tools → X4 Pro → Custom .bin. Flashing an official
CrossPoint release the same way goes back to stock. Don't install CrossPoint updates
from Settings on the device: they replace this build.

Host tests:

```
cmake -S test -B build && cmake --build build -j8 && (cd build && ctest)
```

## Updating from upstream

```
git remote add upstream https://github.com/crosspoint-reader/crosspoint-reader.git
git fetch upstream
git merge upstream/develop
git submodule update --init --recursive
```

Conflicts, if any, will be in the Home menu files listed above.
