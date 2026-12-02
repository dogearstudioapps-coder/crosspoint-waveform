# Waveform ↔ X4 Pro sync protocol (v1)

Waveform syncs with an Xteink X4 Pro running the CrossPoint "Waveform" app over a local
network, usually the phone's hotspot. There is no cloud service and no account.
The phone is the server and the source of truth; the e-reader keeps an offline
copy and a queue of changes.

```
X4 Pro (client)                                   Phone (Waveform, server)
  joins hotspot ───────────────────────────────▶  hotspot gateway, TCP 8765
  POST /waveform/v1/sync {ops: [...]}  ─────────────▶  apply ops through Repository
                                   ◀─────────────  snapshot: lists, tasks, habits
  replace local copy, clear sent ops
```

The server only runs while Waveform is open on screen (`MainActivity` started).

## Transport

- HTTP/1.1 over TCP port **8765**, UTF-8 JSON bodies, `Connection: close`.
- Request bodies are limited to 256 KB and headers to 8 KB.
- All paths start with `/waveform/v1`.

## Finding the phone

The device tries, in order:

1. The host that answered the last successful sync (saved on the SD card).
2. The WiFi gateway address. On a phone hotspot the gateway is the phone.
3. An mDNS query for the `_waveform._tcp` service, which Waveform registers while the
   server runs. This also works when both devices are on the same home WiFi.

`GET /waveform/v1/hello` answers `{"app":"waveform","proto":1,"name":"<phone model>"}`
without authentication, so the device can confirm it found Waveform.

## Pairing

1. Device: `POST /waveform/v1/pair` with
   `{"deviceId":"<uuid>","deviceName":"X4 Pro","code":"4821"}`.
   The code is 4 random digits the device shows on its screen.
2. Phone: answers `{"pairId":"<id>","state":"pending"}` and shows
   "Allow X4 Pro to sync? Check that it shows 4821." Only one request can be
   pending; a new one replaces the old one. A request expires after 2 minutes.
3. Device: polls `GET /waveform/v1/pair/<pairId>` about every 2 seconds. Answers:
   - `{"state":"pending"}`
   - `{"state":"approved","token":"<64 hex chars>"}` (the token is sent once)
   - `{"state":"denied"}`
   - 404 when the request expired or is unknown.

The phone stores only a SHA-256 hash of each token. Pairing the same
`deviceId` again replaces its old token. Paired devices can be removed in
Waveform under **E-reader sync**.

## Sync

`POST /waveform/v1/sync` with `Authorization: Bearer <token>`.

```json
{
  "deviceTime": 1760745600000,
  "ops": [
    {"id": "op-1", "type": "complete", "task": "<task id>", "at": 1760745500000},
    {"id": "op-2", "type": "reopen",   "task": "<task id>", "at": 1760745510000},
    {"id": "op-3", "type": "habit", "habit": "<habit id>", "day": 20378, "count": 2, "at": 1760745520000},
    {"id": "op-4", "type": "add", "task": "<new uuid>", "text": "Call mom tomorrow 5pm !high",
     "list": "<list id or null>", "day": 20378, "at": 1760745530000}
  ]
}
```

- `at` and `deviceTime` are Unix milliseconds by the device clock. The phone
  corrects each `at` by `now - deviceTime`, so a device clock that is wrong but
  steady still orders correctly against phone edits. Corrected times never go
  past the phone's `now`.
- `day` values are epoch days (days since 1970-01-01) in the phone's time zone.
- Ops are applied in order. Every op is idempotent, so the device can resend
  the whole queue after a dropped response.

| type | Phone behavior |
|---|---|
| `complete` | If the task exists, isn't deleted and isn't done: complete it the same way the app does (repeating tasks spawn the next occurrence; the completion time is the op time). Otherwise nothing. |
| `reopen` | If the task is done and was completed no later than the op: reopen it. |
| `habit` | Set the check-in count for that habit and day if the phone's entry is older than the op (latest edit wins). Clears today's reminder when the target is reached. |
| `add` | If no task has that id (deleted ones included): parse `text` with the quick-add parser (dates, times, `!priority`, `#List`, repeats). `#List` wins over `list`; otherwise `list` is used if it still exists, else the Inbox. A parsed date wins over `day`. |

Unknown op types are ignored. The response lists every op id it handled in
`processed` (applied or not), and the device removes those from its queue.

### Response

```json
{
  "proto": 1,
  "now": 1760745601000,
  "tzOffsetMin": -240,
  "today": 20378,
  "weekStart": 7,
  "processed": ["op-1", "op-2", "op-3", "op-4"],
  "lists":   [{"id": "...", "name": "Errands"}],
  "tasks":   [{"id": "...", "title": "Buy milk", "list": null, "parent": null, "prio": 2,
               "due": 20378, "min": 1020, "repeat": "Weekly", "done": false, "doneAt": null}],
  "habits":  [{"id": "...", "name": "Water", "type": 0, "days": 127, "perWeek": 3, "target": 8}],
  "entries": [{"habit": "...", "day": 20378, "count": 3}]
}
```

- `weekStart` is the phone locale's first day of the week, 1 = Monday … 7 = Sunday.
- `tasks` holds every open top-level task, top-level tasks completed today or
  yesterday, and the subtasks of those tasks. Top-level tasks come first, in
  the app's order (priority, then due date, then due time, then age); subtasks
  follow in their own order. At most 300 top-level tasks are sent. Titles are
  cut to 200 characters. `min` is minutes after midnight. `repeat` is a display
  label only.
- `habits` holds active (not archived) habits. `type` is 0 = every day,
  1 = specific weekdays (`days` bit 0 = Monday), 2 = N times a week (`perWeek`).
  `target` is check-ins per day.
- `entries` holds non-zero counts for those habits from 13 days ago through
  tomorrow.

### Errors

| Status | Meaning |
|---|---|
| 400 | Malformed JSON or missing fields |
| 401 | Missing or unknown token: pair again |
| 404 | Unknown path, or unknown/expired pairing request |
| 413 | Body too large |
| 500 | Phone-side failure; the device keeps its queue and retries later |
