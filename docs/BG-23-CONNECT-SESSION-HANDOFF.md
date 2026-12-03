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
