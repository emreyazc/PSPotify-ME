# BG-22 | Spotify Connect derin teknik inceleme ve takip planı

Tarih: **03.12.2026**. Dal: `feature/bg22-bidirectional-connect`.
Durum: **İNCELEME / PLAN** — bu doküman çalışma kodunu değiştirmez.
Kapsam: PC -> PSP alıcı devri; tek aktif cihaz; şarkı konumu; sonraki parça;
Dealer / connect-state oturum sürekliliği; PSP açılış siyah ekranı.

## 1. Kullanıcının net kabul kriterleri

- PC / telefon / TV / PSP arasından **yalnızca bir ses çıkışı aktif** olur.
- Kaynak cihazda PSP seçildiğinde kaynak cihazın sesi durur ve seçim
  "Bağlanıyor"da asılı kalmaz; PSP etkin oynatıcı olarak görünür.
- Aynı şarkı makul konum farkıyla devralınır, tekrarlanan transferde
  decoder veya ağ akışı yeniden başlatılmaz.
- Parça bitince gerçek çalma sırasındaki **sonraki** parça çalar.
- Önceki/sonraki, duraklat/devam, seek, shuffle/repeat ve ses kontrolleri
  cihazlar arasında tutarlı çalışır.
- GAME / USER arka plan PRX ve doğrulanmış oyun içi davranış korunur.

## 2. Donanım testlerinden doğrulanan kanıtlar

Kaynak: kullanıcının 03.12.2026 saat 07:09 ve 07:22 log çıktıları
(`spotify.log`); zamanlar uygulama açılışından sonra geçen saniyedir.

| Log zamanı | Kanıt | Yorum |
| ---: | --- | --- |
| 07:09 / 24.783 | `NEW_DEVICE HTTP 200`, `online as PSP-3000` | cihaz kaydı başarılı |
| 07:09 / 35.864 | `transfer`, doğru parça GID'den çözüldü | komut alındı |
| 07:09 / 49, 84, 97 | aynı şarkı için tekrar `transfer`; ses tekrar başlatıldı | eski sürümün gerçek hatası |
| 07:22 / 147.587 | `transfer`, ~116.5 s | yeni aktarım alındı |
| 07:22 / 149.938 | `UI: player starts queue[499]` | doğru parça PSP'de açıldı |
| 07:22 / 152.971 | `state OK reason=4 active=1 playing=1` | HTTP 200, *aktif cihaz onayı değil* |
| 07:22 / 160.871 | `duplicate transfer ignored; keeping current playback` | yeni sürüm tekrar başlamayı engelledi |
| 07:22 / 161-231 | `PLAYER` her 10 s, `0 waits` | decoder/CDN o aralıkta veriyi beklemiyor |
| 07:22 / 232.631 | `another device took over` | Spotify PSP'yi aktif tutmamış |
| 07:22 / 232.645 | `release: stopping playback and reporting inactive` | bırakma yolu çalıştı |
| 07:22 / 339.202 | PSP içinden yerel `UI: play request 0` | önceki Connect testinden ayrı |

Kullanıcı gözlemi: PC "Bağlanıyor"da kaldı, sonra yazı kayboldu;
PC ve PSP aynı anda ses verdi; şarkı bittiğinde sonraki parçaya
geçmedi. **Son logda** `PLAYER: stopped` satırı `CONNECT_RELEASE`
hemen ardından geldiği için *o belirli durmanın doğal şarkı sonu
olduğu ispatlanmış değildir*. Sonraki parçaya geçmeme, bağımsız bir
kuyruk tasarımı sorunu olarak incelenmelidir.

07:22 logundaki önceki `NEW_DEVICE` raporları ~19, 90, 139 s:
yeniden kayıtlar var; bunların nedeni (Dealer drop, ağ, alıcı
aç/kapat, yeniden bağlantı) **filtrelenmiş logdan belirlenemez**.
Tam logdan bağlantı kapanış nedenleri incelenmeli.

## 3. Kaynak kod denetimi / bulgular

### P0 — Tek aktif cihaz ve Connect oturumunun sahipliği (kritik)

**Kod:** `spotify/connect.c` `handle_transfer`, `handle_cluster`,
`put_state`, `build_state`, `handle_message`;
`spotify/ui.c` `report_connect`.

- PSP bir `transfer` Dealer komutunu alıp fiziksel olarak oynatabiliyor,
  fakat `state OK HTTP 200` **sadece durum PUT isteğinin başarılı
  işlendiğini** ifade eder. Dönen `Cluster.active_device_id` veya
  sonraki `ClusterUpdate` ile sahiplik doğrulanmalı.
- Geçerli örnekte başlangıçtaki `server active target another/none`
  satırından sonra PSP'nin aktif olduğu doğrulanmadı. Tek başına
  `unknown` değeri bile "PSP aktif" demek değildir.
- `spotify/ui.c` `report_connect()` mevcut şarkı oynuyorsa
  `is_active=1` bildiriyor; ancak bu Spotify'ın gerçekten PSP'yi
  seçtiği anlamına gelmiyor. Yerel oynatma ile Connect cluster
  sahipliği farklı durumlardır.
- `handle_cluster()` aktif cihaz PSP değilse ve ses oynuyorsa
  `CONNECT_RELEASE` uyguluyor. Transfer *beklemede* iken eski PC'nin
  aktif olduğuna ilişkin gecikmiş bir cluster mesajı da gelebilir:
  mesajın sırasını / neslini kontrol etmeyen bu karar bir yarış
  ihtimalidir. **Kesin kök neden henüz doğrulanmadı.**
- `build_state()` `PlayerState.session_id` (23),
  `index` (6), `next_tracks` (20), `queue_revision` (24) ve
  bazı diğer context/player alanlarını göndermiyor. Bunların tümünün
  zorunlu olduğu iddia edilmez; ancak librespot gibi gerçek Connect
  istemcileri bunları yönetiyor ve oturum tutarlılığı açısından
  karşılaştırılmalıdır.
- `handle_transfer()` `TransferState.current_session` içinden esasen
  yalnızca context URI'sini alıyor; `current_uid` ve geçerli session
  bağlamı ile `TransferState.queue` (field 4) korunmuyor.
- Dealer `reply(success=true)`, komut tipi tanınıyor diye **yükleme
  işlemi tamamlanmadan** gönderiliyor. Biçim olarak cevap doğru
  olabilir; fakat oynatmanın gerçekten etkinleştiğini garanti etmeyen
  iyimser ACK davranışı. İleride "komut kabul edildi" ve "cihaz aktif"
  aşamaları ayrı raporlanmalı.
- `last_command_device` / `last_command_id` doğru request payload
  düzeyinden alınıyor mu, anonimleştirilmiş sayısal logla kontrol edilmeli;
  eşleşmeyen ID, remote onayını bozabilir.

**Önerilen tasarım:** `DISCOVERABLE -> TRANSFER_PENDING ->
ACTIVE_CONFIRMED -> RELEASING -> INACTIVE` durum makinesi.
Ses çalma kararı, state gönderimi ve cluster onayı birbirine
bağlanmalı. Doğrulanmış aktif cihaz değişmeden "Bağlandı" denmemeli.
Cluster mesajına zaman damgası / nesil / son komut bağı eklenmeli.
Durum raporunun `session_id`, index, queue alanları mevcut
protobuf şemasıyla karşılaştırılarak kademeli uygulanmalı.
Ayrıca `librespot`un `put_connect_state_inactive()` ayrı
`PUT /devices/{device_id}/inactive?notify=false` yolunu kullandığı
görüldü; bizde yalnız `PUT /devices/{device_id}` reason 7 var.
Bu fark **inceleme maddesi**, doğrudan doğrulanmadan değiştirilmeyecek.

### P0 — Sunucu cevabının doğru çözülmesi ve gözlemlenebilirlik

- `put_state()` cevabı `Cluster` olarak okuyor ve
  `active_device_id=2` alanına bakıyor; mevcut `another/none`
  birleşik logu *aktif başka cihaz* ile *hiçbir cihaz yok* durumlarını
  ayırmıyor.
- Güvenli teşhis: `cluster.active_device_id` için yalnız
  `self` / `other` / `empty` / `parse-fail` etiketleri,
  cevap boyu, `need_full_player_state`, `player_state.session_id`in
  var/yok durumu; **ham device ID, token, header veya request JSON'u
  asla yazdırılmayacak**.
- `handle_cluster()` sadece değişimi logluyor; komut sırasını,
  yenileme olayını ve push timestamp'ini ilişkilendirmiyor.
- `run_dealer()` WebSocket çerçevesi kapandığında, TLS okumada hata
  olduğunda veya büyük frame atlandığında neden sınıflandırması
  artırılmalı; 19/90/139 sn yeniden kayıtları böyle açıklanabilir.
- `status_now` UI tarafından, `put_state` Dealer thread'i tarafından
  eşzamanlı erişiliyor; struct snapshot ve sequence için uygun
  kilitleme/hafıza sırası ayrıca kontrol edilmeli.

### P1 — Otomatik sonraki şarkı / büyük liste (yüksek)

**Kod:** `spotify/connect.c` `MAX_CONNECT_TRACKS=500`,
`load_context`, `start_context`; `spotify/ui.c`
`MAX_TRACKS=500`, `build_order`, `next_index`,
`player_thread`.

- Alınan ilk 500 şarkı içinde hedef yoksa mevcut kod hedefi
  `play_tracks[n]` konumuna koyuyor; 500 doluysa indis **499'un
  üzerine yazıyor**. Bu konum müzik listesinin gerçek sırası değil.
  İlk sayfaya sığmayan şarkının *gerçek* ardılı böyle bulunamaz.
- Logda `queue[499]` görülmesi bu senaryoyla **uyumlu**, fakat
  **tek başına kanıt değildir**. `CONNECT: exact transferred track
  outside loaded context` satırı veya gerçek context sırası
  üzerinden doğrulanmalı.
- `next_index(499)`, 500 öğelik listede repeat açık değilse
  `-1` döndürür; dolayısıyla bu durumda doğal bitişte yeni şarkı
  planlanmaz.
- Ayrıca shuffle için mevcut `build_order()` PSP tarafında
  rastgele bir liste üretir; kaynak cihazın shuffle seed'i, kuyruk
  `uid`/sırası ve sunucunun next_tracks bilgisi taşınmıyor.
- Çözüm: transferin `current_session.context` / `queue` /
  `current_uid` ile gerçek bağlamını kullanmak; 500 öğeyi bir kerede
  taşımak yerine **mevcut parça etrafında sayfalama/pencere**,
  `next_tracks` ve `prev_tracks` listelerini doldurmak,
  gerektiğinde sonraki sayfayı getirmek. Ağ ve RAM kullanımı
  PSP-3000 üzerinde ölçülmeli.
- Test: 5 şarkılık, 50 şarkılık ve 500+ şarkılık gerçek listeler;
  ortadan seçilen şarkı; shuffle açık/kapalı; repeat; normal şarkı
  bitişiyle `PLAYER_STOPPED` arasında ayrım.

### P1 — Tekrar eden transfer, seek ve yanıt sırası (yüksek)

- Son sürümde `duplicate transfer ignored` donanımda **başarılı**;
  aynı şarkıyı yeniden başlamaktan koruyor.
- Tekrar transferde göndericinin konumu farklı olsa bile şimdilik
  mevcut oynatmayı koruyoruz. Yeni *kasıtlı seek* ile *stale retry*
  ayrımı (`message_id`, `session_id`, timestamp, track uid)
  daha sonra yapılmalı.
- Dealer thread'i `load_context()` ile 500 şarkıya metadata
  getirirken bloklanıyor; bu sırada yeni websocket mesajları
  işlenemeyebilir. Yükleme işinin ayrı worker'a taşınması
  değerlendirilmeli; kuyruk mailbox ömrü ve `play_tracks_busy`
  korunmalı.
- Gecikmiş transferin, yeni bir oturumun kontrolünü bozmasını
  önlemek için artan nesil/komut sayacı ve idempotent işlem gerekli.

### P2 — PC ↔ PSP / cihaz keşfi ve kontrol (izlenecek)

- BG-21'in cihaz keşfi / dışa aktarma yolu Spotify Web API
  `GET /v1/me/player/devices` üzerinde **HTTP 429** vermişti;
  PSP'den PC/TV'ye transfer ve uzaktan kontrol **henüz doğrulanmadı**.
- Bu 429, inbound Dealer receiver'ın çalışmasıyla karıştırılmamalı.
  OAuth scope, `Retry-After`, resmi API geliştirme kotası ve
  özel Connect-state kontrol yolu ayrı araştırılmalı.
- Kullanıcının hedefi hâlâ **tek aktif ses çıkışlı çift yönlü Connect**.
  Çalışıyor denmeden iki yönün de cihaz üzerinde doğrulanması gerek.

## 4. Güvenli uygulama sırası

1. **P0 pasif teşhis:** Yalnız anonimleştirilmiş active id sınıfı,
   session var/yok, command id, reconnect nedeni, transfer state
   bilgisi. Kayıtlar gerçek cihazda doğrulansın.
2. **P0 oturum / sahiplik modeli:** Transfer kabulü, aktiflik
   teyidi, PC sessize geçişi, release işleminin tek cihaz garantisi.
   Aynı parça ve seek korunacak.
3. **P1 kuyruk:** `TransferState.queue`, current uid,
   context index ve ileri/geri sayfa desteği.
4. **P1 otomatik devam / kontrol:** Next/previous, natural EOF,
   shuffle/repeat, çok uzun playlist ve oyun içinde test.
5. **P2 outbound:** Web API 429 / resmi yetki veya alternatif
   Connect-state mimarisi; ayrıca telefon / TV doğrulaması.
6. **Görsel kalite:** Aşağıdaki açılış ekranı borç maddesi.

**Her adımda:** EBOOT-only derleme, yedekli
`tools/install_bg20_eboot.ps1`; GAME/USER PRX'e dokunma;
kötüleşirse eski EBOOT'a dön. Log açık test sonunda kapatılmalı.

## 5. AÇILIŞ EKRANI / UI BACKLOG — UNUTULMAYACAK

**Kullanıcı isteği:** PSPotify başlarken beliren **siyah arka plan,
küçük beyaz teknik Wi-Fi/Spotify/ME log yazıları** yerine modern,
PSPotify görsel dilinde anlaşılır **açılış/yükleme ekranı**.

Kodla doğrulandı:
- `main.c:main()` hemen `pspDebugScreenInit()` açıyor.
- `network_probe()` ağ profillerini sırayla kontrol edip
  `log_printf("Wi-Fi: Trying profile ...")` vb. yazıyor.
- `spotify/log.c` başlangıçta `echo=1`; bu teknik satırları
  PSP debug ekranına basıyor.
- `spotify_ui_run()` içindeki `log_set_echo(0)` ve
  `render_gu_init()` **ağ hazır olduktan sonra** çalışıyor.
  Bu yüzden Spotify'ın mevcut hoş grafik UI'si açılışın
  ilk aşamasını kapsamıyor.

**Hedef arayüz:** PSP'nin doğal 480×272 ekranında sade tasarım;
PSPotify ME başlığı/logo, güvenli durum aşamaları
(`Sistem hazırlanıyor`, `Wi-Fi ağına bağlanılıyor`,
`Spotify oturumu açılıyor`, `Müzik hazırlanıyor`),
gerçek aşamaya bağlı ilerleme göstergesi ve anlaşılır
hata/yeniden dene mesajı. Başarılı olunca ana UI'ya geçiş.
Sahte yüzde, sonsuz ilerleme ve gereksiz bekleme yapılmayacak.

**Teknik yaklaşım:** En az riskli ilk adım:
`log` dosyasına teknik bilgileri tut, ekrana ham satırları basma
(üretimde `debug = off`; teşhiste `on`). Ağ öncesi basit
statik splash veya erken GU açılışı seçeneklerini
RAM/VRAM maliyeti, ME init güvenliği ve firmware hata ekranı
gereksinimleri ile ölç. Font atlasları zaten `setup_ui()`
içinde oluşturuluyor; bunu erken açmak doğrudan risksiz değil.
Ayrı bir küçük splash renderer düşünülmeli.
**Şu an sadece backlog; kod değiştirilmedi.**

## 6. Referanslar

- PSP kaynak: `spotify/connect.c`, `spotify/connect.h`,
  `spotify/ui.c`, `spotify/webapi.c`, `spotify/player.c`,
  `main.c`, `spotify/log.c`.
- Protocol protobuf alanları / `Cluster.active_device_id` /
  `TransferState.queue` / `PlayerState.session_id`:
  https://protodoc.io/devgianlu/go-librespot/spotify.connectstate
  ve https://protodoc.io/kokarare1212/librespot-python/connectstate
- Gerçek istemci durum modeli: https://github.com/librespot-org/librespot/blob/dev/connect/src/state.rs
- Gerçek istemci akış kontrolü: https://github.com/librespot-org/librespot/blob/dev/connect/src/spirc.rs
- Ayrı inactive endpoint / transfer endpoint:
  https://github.com/librespot-org/librespot/blob/dev/core/src/spclient.rs
- Dealer yanıt biçimi / mesaj kimlikleri:
  https://pkg.go.dev/github.com/devgianlu/go-librespot@v0.10.5/dealer

**Not:** Spotify Connect'in bu bölümü resmi ve stabil bir geliştirme
API'si değildir; üçüncü taraf protokol uygulamaları referanstır,
Spotify'ın birebir davranış garantisi değildir. Her teknik öneri
gerçek PSP testinde doğrulanmalıdır.
