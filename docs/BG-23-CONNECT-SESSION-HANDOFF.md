# BG-23 — Spotify Connect session / handoff doğrulaması

Tarih: 03.12.2026. Kaynak dal: `feature/bg22-bidirectional-connect`.
İlk kaynak commit: `a8408b4d259426320bcf13919324de1fa9c20fdd`.

> Durum: **Kaynak kod uygulandı, PSPDEV derlemesi ve PSP-3000 donanım testi BEKLİYOR.**
> BG-22'nin son çalışan EBOOT'u korunmalı. GAME / USER PRX değiştirilmemiştir.

## Problem ve mevcut kanıt

Kullanıcının son donanım testinde PC ve PSP **aynı şarkıyı birlikte çaldı**;
bilgisayar bağlantıyı "Bağlanıyor"da bıraktı. PSP ses aktarımı ve
tekrarlanan transferi engelleme çalışıyor. Ancak tam tek cihaz devri
gerçekleşmiyor. Son PSP logunda `CONNECT: state OK ... HTTP 200`
vardı, fakat `server active target PSP` teyidi yoktu. Daha sonra
`CONNECT: another device took over` ile PSP durduruldu.

**Log çıktısındaki kayıt ayrımı:** `07:22` logunda sonradan PSP
arayüzünden açılan `UI: play request 0 (list 133, 50 tracks)` tamamen
ayrı bir test; PC -> PSP devir kaydını değiştirmiyor.

## Kodda bu aşamada yapılanlar

`spotify/connect.c`:

1. **PlayerState.session_id (field 23)**: Her `connect_start()`
   çağrısında yeni 22 karakterlik base62 korelasyon kimliği üretilir.
   Bu kimlik aynı alıcı oturumunun WebSocket yeniden bağlantıları
   ve bütün PutStateRequest iletileri boyunca korunur. Güvenlik
   token'ı değildir; loga değeri yazılmaz.
2. **PutStateRequest.message_id (field 6)**: Her durum yazımında
   artan `put_message_id` kullanılır. Kaynak komutun
   `last_command_message_id` (field 8) ve
   `last_command_sent_by_device_id` (field 7) alanları korunur.
3. **PlayerState.is_system_initiated (field 15)** kullanılır.
4. **Ayrıntılı, kimlik gizleyen cluster teşhisi**: HTTP 200
   protobuf yanıtında `active_device_id` = self / other / empty /
   field-missing, `PlayerState.session_id` eşleşmesi ve
   `need_full_player_state` bilgisi ayıklanır. Ham cihaz kimlikleri,
   oturum kimliği, token ve JSON loglanmaz.
5. **Dealer kopma nedenleri**: TLS okuma hatası, sunucu WebSocket
   close kodu veya ping başarısızlığı ayrı loglanır.

Bu eklemeler Spotify Connect'in **tam devrini henüz kanıtlamaz**.
Protokol resmi/stabil bir üçüncü taraf API değildir. Yerel
durum `active=1` ve sunucudan HTTP 200 cevap gelmesi, Spotify
cluster'ının PSP'yi tek aktif cihaz seçtiği anlamına gelmez.

## Donanım testi — sonraki tek deneme

1. Windows: `git pull --ff-only origin feature/bg22-bidirectional-connect`
2. `./tools/build_bg20_eboot.ps1` (PowerShell'de `.\tools\build_bg20_eboot.ps1`).
3. Derleme geçerse PSPotify kapalı ve PSP USB modundayken
   `.\tools\install_bg20_eboot.ps1` ile **yedekli EBOOT kurulumu**.
4. PSP `settings.ini`: `debug = on` (zaten kullanıcı tarafından
   açıldı ve kurulumda korunuyor). PSPotify açılır.
5. PC Spotify'da **ilk şarkı dışından** bir parça ~30 s dinlenir;
   PC cihaz seçiciden `PSP-3000` seçilir; tek aktarım.
6. PC'deki sesin kesilip kesilmediği, "Bağlanıyor" durumunun
   sona erip ermediği, PSP'nin aynı şarkıyı tek başına çalıp
   çalmadığı gözlenir. İlk denemeden sonra tekrar seçmeyin.
7. PSPotify normal çıkış ve USB modundan son log okunur:

```powershell
$log = 'E:\PSP\GAME\CAT_Araclar\PSPOTIFY\spotify.log'
Get-Item $log | Select-Object Name,Length,LastWriteTime
Get-Content $log -Tail 1400 |
    Where-Object {
        $_ -match 'CONNECT: (cluster reply|server active|state OK|command|request|transfer|playing|duplicate|another device|websocket|dealer connection|online|registration)' -or
        $_ -match 'UI: player starts|UI: track|PLAYER:'
    } | Select-Object -Last 130
```

**Başarı kriteri**: Kaynak PC'nin sesi durur; Spotify PSP'yi etkin
cihaz olarak görür; PSP tek başına ve kesintisiz oynatır. Bu üçü
birlikte doğrulanmadan tamamlandı sayılmayacak.

## Hâlâ yapılacaklar (BG-22 derin incelemeye bağlı)

- Gerçek `active_device_id` ve `session_match` loglarını yorumlamak;
  tutarsızlıkta aktifleştirme sırasını ve son komut ACK'ini
  doğrulamak.
- `PlayerState.index`, `prev_tracks`, `next_tracks`,
  `queue_revision` ve `TransferState.queue/current_uid`
  desteğini gerçek playlist konumuyla eklemek;
  `queue[499]` son-parça sorunu için ayrı P1 paketi.
- Gerekiyorsa `/connect-state/v1/devices/{id}/inactive` yolunun
  gerçek davranışını karşılaştırmak.
- PSP -> PC/telefon/TV aktarımındaki OAuth/Web API 429 sorunu.
- **Görsel backlog**: siyah arka plan + beyaz debug metinli
  açılış yerine 480×272 PSPotify splash ekranı. Detay:
  `BG-22-CONNECT-DEEP-AUDIT-2026-12-03.md` §5.

## Teknik referans

- PSP: `spotify/connect.c`, `spotify/connect.h`,
  `spotify/ui.c`, `spotify/webapi.c`.
- https://protodoc.io/devgianlu/go-librespot/spotify.connectstate
- https://github.com/librespot-org/librespot/blob/dev/connect/src/state.rs
- https://github.com/librespot-org/librespot/blob/dev/connect/src/spirc.rs

## 03.12.2026 07:40 hardware follow-up — BG-23 first test

**Test done:** Build + SHA256 installation of commit `91d8f21` succeeded.
User observed PC still played after PSP selected; desktop picker never confirmed
connected. This **refutes the claim that adding session_id and request message_id
alone can complete handoff**.

User-provided filtered log:
- `19.321`: NEW_DEVICE status HTTP 200; `owner=2` = another active device,
  `session_match=0`, `need_full=1`.
- `33.773`: first inbound `transfer`; valid GID, starting at 0s.
- `36.505`: local PSP plays `queue[499]`.
- `39.693`: PSP reports active=1 but server reply still `owner=2`,
  `session_match=0`, `need_full=1`.
- `47.077`: retry for same song was ignored correctly; no restart.
- `51.086`: remote cluster reports other owner; code issues
  `CONNECT_RELEASE`; local stream stops with PLAYER_STOPPED.
- `57.098` and `70.478`: more transfers for the same song at
  63 and 97 seconds (PC still owns it); `60.220, 62.556, 73.568, 75.895`
  all still `owner=2, session_match=0, need_full=1`.
- `99.297`: `PLAYER: stopped` and `UI: track ended (1)`;
  this is a **manual/control stop**, not confirmed natural EOF.
- `0 waits`: streaming is not implicated in this capture.

**Protocol cross-check:** Cluster field 2 is active_device_id, field 3
is PlayerState with session_id field 23, field 8 is
need_full_player_state. The parse is compatible with the published schema.
`session_match=0` while another device is active may be perfectly normal;
the mismatch is **not proof our session_id is invalid**.
`need_full=1` is the server's request for a full player state and does
not itself prove an error; it still matters because PSP sends a very
minimal PlayerState. The user's filtered output excludes
`CONNECT: state update HTTP ...` failures, so inactive PUT status
after release **cannot be verified from this excerpt**.

### Safely staged source follow-up — NOT YET BUILT/TESTED

Commit `dc8b1970418e06f0b88cccc7f032594925bab345`:
- `connect_session_id`: from 22-character base62 to **32-character
  lowercase hexadecimal**, matching session IDs commonly observed in
  compatible librespot clients; still stable throughout WebSocket retries.
- `Capabilities.needs_full_player_state` proto field 22 set to true,
  matching librespot's corresponding capability. This does **not**
  implement full prev/next/context support by itself. Experimental
  compatibility step, not a proven ownership fix.
- Legacy `SPOTIFY_DEVICE_ID` and saved Spotify credentials **not touched**.

**Priority suspect not yet changed:** `spotify/config.h` sets
`SPOTIFY_DEVICE_ID = "sony-psp-3000-media-engine"` rather than
a 40-character lowercase hexadecimal ID. Librespot and another open-source
Connect session client commonly use/expects 40 hex. This is a **protocol
compatibility hypothesis only**, not proof this ID causes the failure:
Spotify clearly advertises PSP in the picker. This identifier is reused
for AP login and persistent credential blob encryption, so a change can
invalidate the saved login. Do not change it without designing
an isolated identity migration and preserving the original `spotify.cfg`
and rollback EBOOT. No config deletion or blind re-pairing.

**Important state-machine issue:** `handle_cluster()` currently posts
`CONNECT_RELEASE` whenever a different device is active while PSP is
playing. A transfer may still be pending with the previous PC active;
this should eventually distinguish `PENDING`, `CONFIRMED`,
and `REVOKED` via authoritative cluster/timestamps to avoid premature
stop or two concurrent players. Not changed by the compatibility patch.

**Next test:** compile, install with backup, once select PC -> PSP;
check real PC audio / active device and PSP. Read owner/session/need_full,
both state OK **and state update HTTP** lines. No further blind
retry loops until a specific protocol difference is isolated.

**Startup UI backlog remains active:** replace black debug screen and
small white text with PSPotify splash; see BG-22 deep audit, section 5.

## Subsequent hardware log: repeated zero-position transfer and inactive HTTP 422

Following installation backed up at `20261203_235907`, the user tested the
32-hex session + full-player-state capability version. Observed desktop
still on "Connecting"; PSP starts transferred song at **0 ms** instead of
current PC progress.

Exact excerpts of the provided filter:
- `66.379` transfer resolved current song from GID, **position=0 ms**
- `69.700` `UI: play request 499`; PSP starts queue index 499 at 0.
- `73.946` cluster reply `owner=2 session_match=0 need_full=1`;
  local state claims `active=1`. PC still owns playback.
- `80.270` duplicate transfer position=0; appropriately ignored.
- `92.132` other device cluster; PSP stops, then `92.460` **HTTP 422**
  while publishing inactive. A second such cycle occurs at `107.934`
  and HTTP 422 at `108.269`.
- `92.833`, `109.824`: additional incoming transfers also show 0 ms.
- All logged `PLAYER:` records report **0 buffering waits**.

**Interpretation:** Source position is already zero as *currently decoded*
from the transfer protobuf; previous correct-position transfers prove
the audio seek path can work, but this capture does **not** establish
whether Spotify sent field 2 as zero/omitted or our current-transfer
parser is missing a different field. The inactive PUT request is
refused with 422; neither Spotify's actual rejection reason nor the
owner transition is proven by the status code alone.

### Applied source follow-up — awaiting local cross-compile / PSP test

Commits:
- `d03b653` add typed `spotify_sp_put_state_inactive` API declaration.
- `e822978` implement explicit
  `PUT /connect-state/v1/devices/{device_id}/inactive?notify=false`,
  no protobuf body; reference clients expect **HTTP 204**.
- `e048e24` route `BECAME_INACTIVE` through explicit endpoint;
  report HTTP result; only treat HTTP 204 as successful. The Dealer loop
  now marks state sequence published only after HTTP success and throttles
  error retries to avoid falsely losing an unacknowledged state change.
- `e048e24` also instruments transfer protobuf Playback field presence:
  timestamp (1), position (2), associated track (6), associated
  position (7); no track IDs/tokens in diagnostics. When normal position
  is zero/missing and associated position is positive, only use it
  if the associated track ID matches the transferred current song.
  Otherwise retain zero; do not invent a seek.

**Boundaries:** The new source has not been cross-compiled or tested on
PSP. The fix is supported by third-party Connect clients, not a guarantee
Spotify will now select PSP. It should address the invalid inactive
state path but does **not** solve the already-different `owner=2`
by itself. The `queue[499]` ordering bug is a separate follow-up.
Legacy device ID / saved credentials / GAME and USER background PRX are
untouched.

Next local build and diagnostic pass:
```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/bg22-bidirectional-connect
if ($LASTEXITCODE -ne 0) { throw "Git update failed" }
.\tools\build_bg20_eboot.ps1
if ($LASTEXITCODE -ne 0) { throw "EBOOT build failed" }
```

If compilation succeeds, use the backup-enabled
`tools/install_bg20_eboot.ps1` when convenient. Observe *one*
PC->PSP transfer. Capture `CONNECT: transfer fields`,
`CONNECT: using associated position`, `CONNECT: inactive endpoint`,
`CONNECT: cluster reply`, `CONNECT: state OK`, and
`PLAYER: seek`. Do not confuse release-triggered PLAYER_STOPPED
with the natural end of the song.

Reference implementation for inactive:
- https://github.com/librespot-org/librespot/blob/dev/core/src/spclient.rs
- https://github.com/devgianlu/go-librespot/blob/master/spclient/spclient.go
- Transfer playback fields:
  https://protodoc.io/kokarare1212/librespot-python/spotify.player.proto.transfer

**Still on backlog:** Replace startup black background / white small
technical lines with PSPotify graphical splash (BG-22 deep audit §5).


## 04.12.2026 — confirmed seek, context truncation and empty PUT framing

Device test following installation backup `20261204_000836` (head `503e3df`):
- `19.357`: server clock correction -23,412,724 ms (~6 h 30 min 13 s).
  This merits a separate RTC / sender timestamp check. It is not evidence
  by itself that the offset algorithm or Spotify's timestamp is incorrect.
- `56.982`: transfer Playback has timestamp and position, no associated
  position; resolved position 4806 ms. `63.037`: decoder seeks to 5 s.
  Decoder seek works; PC's observed progress still differs. The log does
  not disclose the raw position or time delta separately.
- `61.215`: exact transferred track outside loaded context. This
  **confirms** the 500-track truncation / insertion-at-last-slot defect
  for this test. Never treat local slot 499 as Spotify's real context index.
- `64.104`, `70.725`: owner=2, session_match=0, need_full=1.
  The PC remains the active player; adding fields and changing session
  ID representation has not fixed ownership.
- `104.539` cluster says another device active; `104.563` playback stops
  at position 47 s, with no buffering waits. ~43 s elapsed since UI start.
- From `105.228`: explicit inactive PUT returns HTTP 411 repeatedly.
  This is a new transport error, not a successful relinquishment.
- `141.454` local play request is separate from transfer test.

### Concrete fixes applied; not built or tested yet

- `9ba4527`: `spotify/http.c` previously appended Content-Length only
  for non-null body or POST. Inactive PUT passes NULL and length 0,
  so the header was absent. Empty PUT now carries Content-Length: 0.
  HTTP 204 is also recognized as bodyless at end of headers; do not
  await EOF on keep-alive. Invalid nonempty framing is refused.
- `7cfe687`: exponential state-write retry delay (2,4,8,16,30 s cap)
  on monotonic PSP timer, keeping last successful state timestamp.
  HTTP 200 normal / 204 inactive success clears retry delay.
  Redacts Dealer pusher connection URI from future logs.
  No audio / GAME or USER PRX binary changes.

### Architecture comparison — stop relying on guessed identity fields

Reference librespot source (`connect/src/spirc.rs` handle_transfer,
handle_activate, handle_disconnect; `connect/src/state.rs` set_status,
reset_playback_to_position, became_inactive):
- Activates receiver on incoming transfer, keeps transfer/session data,
  schedules asynchronous context resolve, loads current track.
  PSP instead synchronously resolves/loads up to 500 tracks, discards
  most transfer session/queue fields, and only publishes active after UI
  playback. This is a concrete architectural difference, not a proven
  causal explanation for Spotify leaving ownership on PC.
- Reference publishes player context index, real prev/next tracks and
  updates restrictions/queue revision as context resolves. PSP does not.
- Reference also stops on another active device; ignoring that cluster
  indefinitely would only create persistent double playback.
- Reference disconnect sends stopped state before explicit inactive.
  PSP currently stops local audio and sends inactive endpoint; revisit
  transition order and cluster authority together.
- Investigate fresh, same-source PlayerState position/timestamp vs incoming
  raw transfer position; no blindly reusing stale cluster positions.
- Next meaningful feature package: preserve incoming track UID and context,
  true queue/window ordering, and publish accurate loading / ready state
  while resolving context asynchronously. Design and test these together,
  instead of repeating speculative session-ID formatting changes.

Do not claim ownership or position fixed by the HTTP patch.
No need to repeat the entire user test for a mere transport change;
verify new transport on next substantive Connect package. The startup
black-screen/white-text splash backlog remains open (BG-22 audit §5).

## BG-24 follow-up

See [BG-24 Transfer Window and Player State](BG-24-TRANSFER-WINDOW.md). This is a staged architectural improvement, not a confirmed complete handoff fix. Startup splash backlog remains open.
