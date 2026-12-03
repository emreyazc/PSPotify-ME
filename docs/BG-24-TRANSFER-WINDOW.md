# BG-24 — Transfer window and player state rework (04 December 2026)

Status: source implementation, **not cross-compiled or hardware verified**.
Build branch remains `feature/bg22-bidirectional-connect`. Includes previous HTTP 411/204 framing and state retry fixes.

## Verified defect and implementation
- Last hardware test confirmed exact transferred track outside 500 loaded entries; old code appended at slot 499 and lost actual successor.
- Incoming TransferState now consumes Session.context pages and Playback.current_track UID, plus Queue.tracks. Known ordered entries are preserved; explicit queue entries are inserted after current, duplicates kept. When embedded pages cannot resolve the track in unshuffled playlist, playlist4 pagination uses from/length, validates ListItems.pos, scans up to 10 x 300 items and retains at most 64 context tracks around target (8 before). At most 32 explicit queue tracks. Current slot is local, source index separately retained when known. URI-only lookup cannot prove exact occurrence for duplicate tracks. When actual successors cannot be resolved, retain current and explicit queue only instead of pretending slot 499 is valid. No automatic page refill after window end in this package.
- Shuffle seed replay and queued-current context resumption are not implemented; for shuffle or queued-current, known explicit items only. User-initiated shuffle can override preserved order. Unknown/unsupported contexts fall back to exact current track, not a guessed list.
- State publisher now includes accurate loading/buffering, initial seek rather than transient zero, known UID, known context index, bounded prev/next neighbors (8 each), queue revision and queue/context providers. An inactive PSP sends initial loading intent before blocking metadata retrieval; no server ownership claim merely because a PUT returned HTTP 200. Dealer still resolves bounded context synchronously; separate worker and periodic refill remain future work.
- Logs distinguish decoded transfer position and sender timestamp age from actual decoder seek; compensate short, sane transfer-load delay only for positive running position. No invented position.
- Release clears pending UI request. Existing duplicate transfer suppression and server-authoritative release behavior retained; not a complete confirmed-ownership state machine.
- Existing device ID and stored credentials are unchanged; playback decoder and GAME/USER PRX files unchanged.

## References
- [TransferState](https://github.com/librespot-org/librespot/blob/dev/protocol/proto/transfer_state.proto), [Session](https://github.com/librespot-org/librespot/blob/dev/protocol/proto/session.proto), [Queue](https://github.com/librespot-org/librespot/blob/dev/protocol/proto/queue.proto), [PlayerState](https://github.com/librespot-org/librespot/blob/dev/protocol/proto/player.proto), [Playlist4 ListItems](https://github.com/librespot-org/librespot/blob/dev/protocol/proto/playlist4_external.proto)
- [librespot transfer handling](https://github.com/librespot-org/librespot/blob/dev/connect/src/state/transfer.rs)

## Test on PSP
Build EBOOT only using `tools/build_bg20_eboot.ps1`; backup-install with `tools/install_bg20_eboot.ps1`. One PC -> PSP transfer from a known unshuffled playlist of >500 tracks, current track beyond item 500 if convenient. Note actual PC position at selection and next track name. Verify:
1. PC audio stops and picker acknowledges PSP (owner=1). No claim that BG-24 fixes ownership until verified.
2. Source raw position, sender age and decoder seek; no restart on duplicate.
3. `CONNECT: transfer window` source/count/current/explicit and published next count; normal EOF continues only if real next present.
4. `CONNECT: inactive endpoint HTTP 204` if relinquished; no repeated 411.
5. Local play and games unaffected. No GAME/USER PRX installation change.
If owner remains other, preserve full filtered log and focus next on actual state/identity acceptance. The startup black debug screen and white text replacement remains tracked in BG-22 audit.

## Follow-up guards
- Unshuffled album / Liked Songs / other context can reuse the existing bounded ID page, retaining a window only when the current URI has a single match; raw remote position is not asserted in that fallback.
- Repeat-track remains available; repeat-context does not wrap a partial received window as if it were an entire playlist. Refill/true repeat-context and exact shuffled sequence remain follow-ups.
- Explicit queued tracks do not advertise a fabricated context index. `transfer window` logs local current slot and verified source index separately.

## BG-25 — transfer transaction and matched source position (04 December 2026)

Hardware test of BG-24 (`11dfc9b`) confirms embedded UID/URI window count 64 current 6, six previous and eight next reported, no network waits, duplicate transfer preserved; **ownership still other**. Raw position=0 and sender_age=47214 ms (then 61589 ms on retry) despite user selecting during playback. Stop at 94.454 was PLAYER_STOPPED, not natural EOF. No inactive response in this capture; HTTP 411/204 fix remains unverified.

Changes in this follow-up: observe Cluster active source and device-map registration without logging IDs; recover position only from a recent matching sender and track (UID where available), compatible play/pause state, valid timestamp and duration, and no buffering. Otherwise retain existing conservative transfer position. This is not a blind 47-second seek. Move transfer Dealer reply after validation and prepared loading/queue state HTTP 200, keeping duplicate transfer idempotence; reject if prepared write fails. Ordinary remote commands retain earlier low-latency reply. Reference: librespot `connect/src/spirc.rs` handle_connect_state_request / handle_request (Transfer), go-librespot `dealer/msg.go` / `dealer/recv.go`. The synchronous bounded context lookup may delay ACK on large/slow playlists; full async preparation remains open. Device ID and stored credentials remain unchanged, and registry fields self_key/self_info/name_match now test rather than assume registration identity. No ownership claim merely from HTTP 200. No cross-compile/hardware verification of BG-25 yet. Startup graphical splash remains on backlog.

## BG-26 — preserve transferred session and distinguish ownership (04 Dec 2026)

BG-25 hardware: `registry entries=2 self_key=1 self_info=1 name_match=1 active_id_len=40`; device key, device-info ID and name are registered correctly. Matched sender and track at 28.429 recovered 46251 ms (raw 3207 + source timestamp delta ~43044); prepared 46926 ms, actual range seek ~50 s, user confirmed correct start. Embedded window count 64/current 7/next 8. At 82.226 cluster identifies another active device and UI stops at 101 s with PLAYER_STOPPED=1, not natural EOF. Inactive endpoint returns HTTP 204, confirming transport fix. No evidence automatic EOF transition failed; it remains untested.

Reference go-librespot `daemon/player.go:applyTransferSession` uses Session.original_session_id if supplied, preserves Context.url and PlayOrigin, and sets origin device_identifier to actual sender; `handlePlayerCommand` reports zero playback speed while buffering. PSP previously generated its own session ID, synthesized context URL, omitted PlayOrigin, and reported speed 1 while buffering. BG-26 carries those actual transfer fields into PlayerState, retains bounded session data for matching active context, clears on inactivity or unrelated context; fallback unchanged when original session absent. Validated field numbers against librespot `session.proto`, `context.proto`, `play_origin.proto`, and `player.proto`. No opaque identifier fabrication or device-ID migration. Added state payload byte count, actual published-session matching, reply transport result and confirmed-vs-never-confirmed release diagnostics. Existing cluster release is retained: ignoring other-active updates or forcing PC pause would mask the ownership failure. Server acceptance remains unproven; no cross-compile or hardware test for BG-26 yet. No change to successful BG-24 queue or BG-25 position recovery. No change to decoder, AP/login identity, or GAME/USER PRX sources.
