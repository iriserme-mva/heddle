# Heddle OSC protocol

> Last verified against: **0.1.44** (2026-12-16: morph command surface added).

Transport: **OSC 1.0 over UDP** (the same framing works over TCP).
Types used: `f` (float32), `i` (int32), `s` (string), `b` (blob).

**Wire framing:** each datagram is a **4-byte big-endian total-length
header followed by the OSC 1.0 message** (address, type tags, args — see
`heddle::oscEncode`/`oscDecode` in `core/src/osc.cpp`). This is NOT
plain OSC 1.0: external senders that emit bare OSC datagrams (no length
header) fail to decode and are **dropped silently** — no error, no
counter. When building test packets or external clients, link against the
core and encode with `heddle::oscEncode` rather than hand-rolling bytes.

The Heddle host listens on a configurable port (default `9001`) and optionally
sends replies to the client's source address.

## Addressing

### Commands (client → host)

| Address | Args | Meaning |
|---|---|---|
| `/chain/query` | (none) | list slots → reply `/reply/chain` |
| `/chain/<slot>` | (none) | **query all params of the slot** → one `/reply/<slotId>/<paramTitle>` string line per param |
| `/chain/<slot>/<param>` | `f` value | **set param by name** (value normalized 0..1) |
| `/chain/<slot>/<param>` | `i` id, `f` value | **set param by id** (first arg is the param id) |
| `/chain/<slot>/reset` | (none) | reset that slot's params to plugin defaults |
| `/chain/reset` | (none) | reset all slots |
| `/chain/apply` | `s` path | (re)load a config file; hot-apply (no reload of unchanged plugins) |
| `/chain/config` | `b` json blob | (re)load config from a raw JSON blob |
| `/chain/status` | (none) | host status line → `/reply/status` |
| `/chain/quit` | (none) | reply `/reply/status` `"quitting"`, host exits 0 |

**Slot token** `<slot>` is either the slot `id` from the config (e.g. `comp`)
or the numeric index as a string (e.g. `0`). Resolution is done by `Chain`.

**Disambiguation of set-by-name vs set-by-id:** with one float argument the
message sets by *param name*; with `int, float` it sets by *param id*.
A bare `/chain/<slot>/<param>` with *no* arguments **queries** all params of
the slot (one string reply per param). A bare `/chain/<slot>` (slot token, no
param, no args) is the same slot query — the form the proxy's DISCOVER issues
after `/chain/query`.

### Replies (host → client)

| Address | Args | Meaning |
|---|---|---|
| `/reply/chain` | `s` | one line per slot: `index<TAB>id<TAB>path<TAB>enabled` |
| `/reply/<slotId>/<paramTitle>` | `s` per param | query-all of the slot: one message per param, line = `id<TAB>title<TAB>value<TAB>min<TAB>max<TAB>steps<TAB>kind`, plus one extra tab-separated column per `listItems` label (enum/chord params) |
| `/reply/<slotId>/<paramTitle>` | `f` | ack of a set: the param's current normalized value |
| `/reply/<slot>` | `s` | error reply for unknown slot / unknown param (e.g. `error: no such slot: x`) |
| `/reply/status` | `s` | host status line (e.g. `loaded: 3 slots`); also the `quitting` reply to `/chain/quit` |

### Pushes (host → client, unsolicited)

| Address | Args | Meaning |
|---|---|---|
| `/change/<slot>/<param>` | `f` | a plugin changed its own param (UI touch, internal automation); current normalized value |

## Examples

```
# set "Threshold" of slot "comp" to 0.6
/chain/comp/Threshold  f(0.6)

# set param id 17 of slot index 0 to 0.25
/chain/0/Cutoff  i(17) f(0.25)

# reset slot "fx2"
/chain/fx2/reset

# hot-apply a new config file
/chain/apply  s("/home/me/rigs/main.json")

# hot-apply an inline config
/chain/config  b('{"sample_rate":48000,"block_size":512,"chain":[]}')
```

## Morph (00034, 0.1.44)

Three-state morph engine. States are full snapshots of the live model
values; the managed set is auto-detected as the params where the captured
states disagree (no route config needed).

| Command | Effect |
|---|---|
| `/morph/capture A\|B\|C` | Snapshot the live values as state A/B/C; auto-saved to `<chain>.morph.json` |
| `/morph/load A\|B\|C` | Apply a captured state immediately (jump) |
| `/morph/set <p 0..1>` | Activate the engine and move to position p (p<0.5: A→B, p>=0.5: B→C) |
| `/morph/stop` | Deactivate; values hold; trim resets to unity |
| `/morph/status` | Capture stamps, managed count, `pos=`, `active=`, `trimDb=`, and the current interpolated `vals=` per managed target |

Replies arrive at `/reply/morph`. Interpolation domains (per param name /
VST3 metadata): frequency-like = geometric (log) in raw Hz; gain-like =
dB-domain; everything else linear; discrete/categorical params snap by
thirds (no half-states). Constant volume is enforced host-side: a slow
windowed-RMS trim (250 ms windows, ±12 dB clamp) steers the output toward
the RMS measured at activation — unity on silent/null-audio hosts.
E2E: `scratch/morph_e2e_m2.py` (host-side, null-audio).

## Implementation notes

- `OscUdp` (core/include/heddle/osc_io.hpp): `bind()` to listen, `openOut()` to
  send, `poll()` is non-blocking — the host calls it from its timer.
 `poll(msg, &src)` captures the sender address of the last packet and
 `sendTo(msg, src)` replies to that explicit address (client-reply routing).
- `osc_addr::classify()` maps a raw `OscMsg` to a `ParamAction`; unknown
  prefixes classify as `Unknown` (ignored, no error push).
- The decoder rejects malformed input (unterminated strings, missing tag
  separator, arguments that would run past the declared frame length) and
  returns `false` — no partial state is applied.
- The *core* library owns the message model + addressing; the *app* owns the
  UDP sockets (split by design: wrapper describes params, app transports).
