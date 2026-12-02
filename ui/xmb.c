#include "ui.h"
#include "draw.h"
#include "font.h"
#include "icons.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Shared UI translations. English strings remain canonical so existing
 * themes, saved settings and user-supplied song names are not changed. */
static int ui_language;

void ui_set_language(int language) { ui_language = language == 1 ? 1 : 0; }

const char *ui_tr(const char *english)
{
    if (!english || !ui_language) return english;
    static const struct { const char *en, *tr; } messages[] = {
        { "Search", "Ara" },
        { "Devices", "Cihazlar" },
        { "Refresh devices", "Cihazları yenile" },
        { "Discover Spotify Connect players", "Spotify Connect cihazlarını bul" },
        { "PSP receiver", "PSP alıcısı" },
        { "Press X to enable receiver", "Alıcıyı açmak için X'e bas" },
        { "Connecting to Spotify Connect", "Spotify Connect'e bağlanıyor" },
        { "Registered with Spotify Connect", "Spotify Connect'e kaydedildi" },
        { "Receiver enabled", "PSP alıcısı açıldı" },
        { "Receiver disabled", "PSP alıcısı kapatıldı" },
        { "Transfer playback here", "Müziği bu cihaza aktar" },
        { "Move music to this device", "Çalmayı bu cihaza devret" },
        { "Transfer requested", "Müzik aktarımı istendi" },
        { "Device volume control unavailable", "Bu cihazın sesi uzaktan ayarlanamıyor" },
        { "Remote: Play", "Uzaktan: Çal" },
        { "Remote: Pause", "Uzaktan: Duraklat" },
        { "Remote: Next", "Uzaktan: Sonraki" },
        { "Remote: Previous", "Uzaktan: Önceki" },
        { "Remote: Volume +10", "Uzaktan: Ses +10" },
        { "Remote: Volume -10", "Uzaktan: Ses -10" },
        { "Controls Spotify on this device", "Bu cihazdaki Spotify'ı yönet" },
        { "Command sent", "Komut gönderildi" },
        { "Remote command failed", "Uzaktan komut başarısız" },
        { "Remote needs Spotify API access", "Spotify API erişimi gerekli" },
        { "No Spotify devices found", "Spotify cihazı bulunamadı" },
        { "Spotify remote rate limited", "Spotify uzaktan kontrol kotası doldu" },
        { "Spotify remote unavailable", "Spotify uzaktan kontrol kullanılamıyor" },
        { "Device is restricted", "Cihazın kontrolü kısıtlı" },
        { "Pair this PSP with your Spotify account", "PSP'yi Spotify hesabınla eşleştir" },
        { "On a phone or computer, open spotify.com/pair and enter:", "Telefonda/PC'de spotify.com/pair aç, kodu gir:" },
        { "Waiting for approval… (only once)", "Onay bekleniyor… (yalnızca bir kez)" },
        { "Pairing with Spotify...", "Spotify ile eşleştiriliyor…" },
        { "Signing in...", "Oturum açılıyor…" },
        { "Sign-in failed (no stored credentials)", "Oturum açılamadı (kayıtlı bilgi yok)" },
        { "Connecting to Spotify...", "Spotify'a bağlanılıyor…" },
        { "Spotify login failed", "Spotify oturumu açılamadı" },
        { "Could not get an access token", "Erişim anahtarı alınamadı" },
        { "See spotify.log. START: exit", "spotify.log dosyasına bak. START: çıkış" },
        { "debug = on in settings.ini logs it. START: exit", "Günlük için debug = on yap. START: çıkış" },
        { "Checking for updates…", "Güncellemeler kontrol ediliyor…" },
        { "Next:", "Sıradaki:" },
        { "24-hour", "24 saat" },
        { "12-hour", "12 saat" },
        { "Circle", "Daire" },
        { "25 songs", "25 şarkı" },
        { "50 songs", "50 şarkı" },
        { "75 songs", "75 şarkı" },
        { "100 songs", "100 şarkı" },
        { "%d results", "%d sonuç" },
        { "Install now", "Şimdi yükle" },
        { "Not now", "Şimdi değil" },
        { "Quit now and start it again", "Şimdi çık ve yeniden aç" },
        { "Later", "Sonra" },
        { "Select to download", "İndirmek için seç" },
        { "Theme installed", "Tema yüklendi" },
        { "Couldn't download the theme", "Tema indirilemedi" },
        { "Couldn't check for updates", "Güncellemeler kontrol edilemedi" },
        { "Update failed, nothing changed", "Güncelleme başarısız, değişiklik yapılmadı" },
        { "Play", "Çal" },

        { "↑↓ Move", "↑↓ Taşı" },
        { "↑↓ Vol", "↑↓ Ses" },
        { "SELECT Move", "SELECT Taşı" },
        { "Installed · select to download again", "Yüklü · tekrar indirmek için seç" },
        { "Couldn't check · select to try again", "Kontrol edilemedi · tekrar dene" },
        { "Update failed, nothing changed · select to try again", "Güncelleme başarısız · tekrar dene" },
        { "Couldn't play: not enough memory", "Çalınamadı: yetersiz bellek" },
        { "Spotify refused this track (Premium needed?)", "Spotify şarkıyı reddetti (Premium gerekli mi?)" },
        { "No playable version of this track", "Çalınabilir sürüm bulunamadı" },
        { "Couldn't play this track", "Şarkı çalınamadı" },
        { "Loading your library…", "Kütüphanen yükleniyor…" },
        { "Stopping…", "Kapatılıyor…" },
        { "Could not sign in to Spotify", "Spotify oturumu açılamadı" },
        { "Good night", "İyi geceler" },
        { "Downloading the update…", "Güncelleme indiriliyor…" },
        { "This theme has no wallpaper", "Bu temada duvar kâğıdı yok" },
        { "Shows once a song with a cover plays", "Kapaklı şarkı çalınca gösterilir" },
        { "Sleep timer: paused", "Uyku sayacı: duraklatıldı" },
        { "16 themes at most: remove one from THEMES", "En fazla 16 tema: THEMES'den birini sil" },
        { "Still busy: try in Settings → About", "Meşgul: Ayarlar → Hakkında'dan dene" },
        { "Settings → About installs it later", "Sonra Ayarlar → Hakkında'dan yükleyebilirsin" },
        { "Updated: the new version starts next time", "Güncellendi: yeni sürüm sonraki açılışta başlar" },
        { "The PSP turns off when the timer ends", "Sayaç bitince PSP kapanır" },
        { "Playback pauses when the timer ends", "Sayaç bitince oynatma duraklar" },

        { "Recent", "Son Dinlenenler" },
        { "Liked Songs", "Beğenilen Şarkılar" },
        { "Playlists", "Çalma Listeleri" },
        { "My Playlists", "Listelerim" },
        { "Now Playing", "Şimdi Çalıyor" },
        { "Queue", "Çalma Kuyruğu" },
        { "Settings", "Ayarlar" },
        { "Pause", "Duraklat" },
        { "Open", "Aç" },
        { "Back", "Geri" },
        { "Select", "Seç" },
        { "Change", "Değiştir" },
        { "Done", "Bitti" },
        { "Options", "Seçenekler" },
        { "Shuffle", "Karıştır" },
        { "Repeat", "Tekrarla" },
        { "Pin", "Sabitle" },
        { "Unpin", "Sabitlemeyi Kaldır" },
        { "Pin to the top", "Üste Sabitle" },
        { "Use for game music", "Oyun müziği olarak seç" },
        { "Use Liked Songs for games", "Oyunda Beğenilenleri çal" },
        { "Disable game auto music", "Otomatik oyun müziğini kapat" },
        { "Playlist saved for your next GAME", "Çalma listesi oyun için kaydedildi" },
        { "Liked Songs saved for your next GAME", "Beğenilenler oyun için kaydedildi" },
        { "Automatic GAME music disabled", "Otomatik oyun müziği kapatıldı" },
        { "Couldn't change GAME music selection", "Oyun müziği seçimi değiştirilemedi" },
        { "Couldn't save: install BG game plugin", "Kaydedilemedi: BG eklentisini kur" },
        { "Playing", "Çalıyor" },
        { "Pinned to the top", "Üste sabitlendi" },
        { "Unpinned", "Sabitleme kaldırıldı" },
        { "Loading…", "Yükleniyor…" },
        { "Searching…", "Aranıyor…" },
        { "Nothing here yet", "Henüz içerik yok" },
        { "Nothing playing", "Çalan şarkı yok" },
        { "Pick a song in Liked Songs, Playlists or Search.", "Beğenilenler, Listeler veya Ara'dan şarkı seç." },
        { "Press □ to search Spotify", "Spotify'da aramak için □ tuşuna bas" },
        { "Themes", "Temalar" },
        { "Theme gallery", "Tema galerisi" },
        { "Appearance", "Görünüm" },
        { "Layout", "Yerleşim" },
        { "Categories", "Kategoriler" },
        { "Sound", "Ses" },
        { "Playback", "Oynatma" },
        { "Controls", "Kontroller" },
        { "About", "Hakkında" },
        { "Quit", "Çıkış" },
        { "Language", "Dil" },
        { "Colors and wallpapers from the THEMES folder", "THEMES klasöründeki renkler ve duvar kâğıtları" },
        { "Download themes from the PSPotify ME site", "PSPotify ME sitesinden temaları indir" },
        { "Background, covers, text and animations", "Arka plan, kapaklar, metin ve animasyonlar" },
        { "Start screen, Now Playing and playlists", "Başlangıç ekranı, oynatıcı ve listeler" },
        { "Reorder or hide the categories", "Kategorileri sırala veya gizle" },
        { "Equalizer and loudness", "Ekolayzır ve ses düzeyi" },
        { "Sleep timer, battery and CPU speed", "Uyku sayacı, pil ve işlemci hızı" },
        { "Buttons and the headphone remote", "Tuşlar ve kulaklık kumandası" },
        { "Version and updates", "Sürüm ve güncellemeler" },
        { "Back to the PSP menu (START does it too)", "PSP menüsüne dön (START ile de çıkılır)" },
        { "Cover colors", "Kapak renkleri" },
        { "Background", "Arka plan" },
        { "Cover shape", "Kapak şekli" },
        { "Text size", "Yazı boyutu" },
        { "List style", "Liste biçimi" },
        { "List artwork", "Liste görselleri" },
        { "Animations", "Animasyonlar" },
        { "Clock", "Saat" },
        { "Button hints", "Tuş ipuçları" },
        { "Visualizer on Now Playing", "Çalma ekranında görselleştirme" },
        { "Start screen", "Başlangıç ekranı" },
        { "Sort playlists", "Çalma listelerini sırala" },
        { "Sort songs", "Şarkıları sırala" },
        { "Songs per load", "Yükleme başına şarkı" },
        { "Equalizer", "Ekolayzır" },
        { "Same loudness for every song", "Şarkıların sesini eşitle" },
        { "Sleep timer", "Uyku sayacı" },
        { "When the timer ends", "Sayaç bitince" },
        { "Battery saver", "Pil tasarrufu" },
        { "CPU speed", "İşlemci hızı" },
        { "Spotify Connect", "Spotify Connect" },
        { "Game music (WAV test)", "Oyun müziği (WAV testi)" },
        { "Test WAV music enabled for games", "Oyunlarda WAV test müziği açıldı" },
        { "Game music disabled", "Oyun müziği kapatıldı" },
        { "Couldn't enable game music: PRX files missing", "Oyun müziği açılamadı: PRX dosyaları eksik" },
        { "Confirm button", "Onay tuşu" },
        { "L and R", "L ve R" },
        { "Volume step", "Ses adımı" },
        { "Headphone remote", "Kulaklık kumandası" },
        { "Check for updates at start", "Başlangıçta güncelleme kontrolü" },
        { "On", "Açık" },
        { "Off", "Kapalı" },
        { "Plain", "Düz" },
        { "Blurred cover", "Bulanık kapak" },
        { "Theme wallpaper", "Tema duvar kâğıdı" },
        { "Square", "Kare" },
        { "Rounded", "Yuvarlatılmış" },
        { "Normal", "Normal" },
        { "Small", "Küçük" },
        { "Large", "Büyük" },
        { "Comfortable", "Rahat" },
        { "Compact", "Sıkışık" },
        { "Text only", "Yalnızca yazı" },
        { "Archive View", "Arşiv Görünümü" },
        { "Archive View always hides list artwork", "Arşiv Görünümü liste kapaklarını gizler" },
        { "Smooth", "Akıcı" },
        { "Fast", "Hızlı" },
        { "Hidden", "Gizli" },
        { "Shown", "Görünür" },
        { "Centered", "Ortalanmış" },
        { "Classic", "Klasik" },
        { "Spotify order", "Spotify sırası" },
        { "Name", "Ad" },
        { "Most songs", "En çok şarkı" },
        { "Newest first", "En yeni önce" },
        { "Oldest first", "En eski önce" },
        { "Title A-Z", "Başlık A-Z" },
        { "Artist A-Z", "Sanatçı A-Z" },
        { "All", "Tümü" },
        { "One", "Bir" },
        { "15 min", "15 dk" },
        { "30 min", "30 dk" },
        { "45 min", "45 dk" },
        { "60 min", "60 dk" },
        { "90 min", "90 dk" },
        { "Turn off the PSP", "PSP'yi kapat" },
        { "222 MHz (saves battery)", "222 MHz (pil tasarrufu)" },
        { "333 MHz (fastest)", "333 MHz (en hızlı)" },
        { "Cross", "Çarpı" },
        { "Seek", "İleri/geri sar" },
        { "Skip", "Şarkı atla" },
        { "Tap skips, hold seeks", "Basınca atla, basılı tutunca sar" },
        { "2%", "2%" },
        { "Pinned", "Sabitlendi" },
        { "Playlist", "Çalma Listesi" },
        { "Theme", "Tema" },
        { "Active", "Etkin" },
        { "Downloading…", "İndiriliyor…" },
        { "Up to date", "Güncel" },
        { "Always shown", "Her zaman görünür" },
        { "Installed", "Yüklü" },
        { "Select to check for updates", "Güncelleme kontrolü için seç" },
        { "Couldn't reach the theme site", "Tema sitesine ulaşılamadı" },
        { "Check the Wi-Fi · select to try again", "Wi-Fi kontrol et · yeniden denemek için seç" },
        { "Play now", "Şimdi çal" },
        { "Remove from queue", "Kuyruktan çıkar" },
        { "Add to queue", "Kuyruğa ekle" },
        { "Remove from Liked Songs", "Beğenilenlerden çıkar" },
        { "Save to Liked Songs", "Beğenilenlere ekle" },
        { "Added to queue", "Kuyruğa eklendi" },
        { "The queue is full", "Kuyruk dolu" },
        { "Removed from queue", "Kuyruktan çıkarıldı" },
        { "Couldn't load listening history", "Dinleme geçmişi yüklenemedi" },
        { "Couldn't update Liked Songs", "Beğenilenler güncellenemedi" },
        { "Still saving the last change", "Önceki değişiklik kaydediliyor" },
        { "Still busy, try again in a moment", "Şu an meşgul, birazdan tekrar dene" },
        { "Settings stays, so you can come back", "Geri dönebilmen için Ayarlar görünür kalır" },
        { "The new version starts next time", "Yeni sürüm sonraki açılışta başlayacak" },
        { "Up to 16 pins", "En fazla 16 sabitleme" },
        { "Theme wallpaper (this theme has none)", "Tema duvar kâğıdı (bu temada yok)" },
        { "Search Spotify", "Spotify'da ara" },
        { "Search for songs", "Şarkı ara" },
        { "Bass boost", "Basları artır" },
        { "Treble boost", "Tizleri artır" },
        { "Vocal", "Vokal" },
        { "Custom", "Özel" },
        { "Loudness", "Ses dengesi" },
        { "Rock", "Rock" },
        { "Pop", "Pop" },
        { "Gallery", "Galeri" },
        { "Wallpaper", "Duvar kâğıdı" },
    };
    for (size_t i = 0; i < sizeof messages / sizeof messages[0]; ++i)
        if (strcmp(messages[i].en, english) == 0) return messages[i].tr;
    return english;
}

#define SCREEN_W 480
#define SCREEN_H 272
#define NAV_Y 31            /* scrollable compact tab row below button hints */
#define NAV_H 26
#define NAV_SIDE 10.0f
#define NAV_GAP 5.0f
#define LIST_X 100
#define LIST_TOP 92
#define MINI_H 34
#define ARCHIVE_MINI_H 44 /* One readable two-line player instead of duplicate details */
#define SEEK_HOLD 0.45f     /* L/R held longer than this seeks */

static const char *const cat_names[UI_CATS] = {
    "Search", "Recent", "Liked Songs", "Playlists", "Now Playing", "Queue", "Settings",
    "My Playlists", "Devices"
};
static const unsigned cat_icons[UI_CATS] = {
    ICON_SEARCH, ICON_HISTORY, ICON_HEART, ICON_LIST_MUSIC, ICON_MUSIC, ICON_QUEUE, ICON_SLIDERS,
    ICON_USER, ICON_CAST
};

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Exponential ease towards target; frame-rate independent. */
static float approach(float v, float target, float rate, float dt)
{
    v = target + (v - target) * expf(-rate * dt);
    return fabsf(v - target) < 0.001f ? target : v;
}

/* An easing rate under the user's animation setting. */
static float anim_rate(const ui_state *ui, float rate)
{
    switch (ui->style.anim) {
    case UI_ANIM_FAST: return rate * 2.2f;
    case UI_ANIM_OFF: return 1000.0f;
    default: return rate;
    }
}

static void format_time(unsigned ms, char *out, size_t cap)
{
    unsigned s = ms / 1000u;
    snprintf(out, cap, "%u:%02u", s / 60u, s % 60u);
}

/* Position of a category among the ones shown. */
static int cat_slot(const ui_state *ui, int cat)
{
    for (int i = 0; i < ui->cat_count; ++i)
        if (ui->cat_order[i] == cat) return i;
    return 0;
}

/* ------------------------------------------------------------ input */

static void emit(ui_state *ui, ui_event_type type, int value)
{
    if (ui->event_count >= UI_MAX_EVENTS) return;
    ui_event *e = &ui->events[ui->event_count++];
    e->type = type;
    e->category = ui->cat;
    e->level = ui->level[ui->cat];
    e->index = ui->sel[ui->cat][e->level];
    e->value = value;
}

/* One easing step per channel; always moves at least one unit so the
 * color reaches its target instead of stalling just short of it. */
static uint32_t ease_color(uint32_t from, uint32_t to, float t)
{
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        int a = (int)((from >> shift) & 0xFF), d = (int)((to >> shift) & 0xFF) - a;
        int step = (int)((float)d * t);
        if (step == 0 && d != 0) step = d > 0 ? 1 : -1;
        out |= (uint32_t)(a + step) << shift;
    }
    return out;
}

int ui_init(ui_state *ui)
{
    memset(ui, 0, sizeof *ui);
    theme_defaults(&ui->theme);
    ui->theme_target = ui->theme;
    ui->volume = 80;
    ui->quick_return_cat = -1;
    ui->style.list_covers = 1; /* Keep the existing look for preview clients. */
    for (int i = 0; i < UI_CATS; ++i) ui->cat_order[i] = i;
    ui->cat_count = UI_CATS;
    ui->cat = UI_CAT_PLAYLISTS;
    ui->cat_pos = (float)cat_slot(ui, ui->cat);
    return draw_init();
}

void ui_set_categories(ui_state *ui, const int *order, int count)
{
    int n = 0, seen[UI_CATS] = { 0 };
    for (int i = 0; i < count; ++i) {
        const int c = order[i];
        if (c < 0 || c >= UI_CATS || seen[c]) continue;
        seen[c] = 1;
        ui->cat_order[n++] = c;
    }
    if (!seen[UI_CAT_SETTINGS]) ui->cat_order[n++] = UI_CAT_SETTINGS;
    ui->cat_count = n;
    int shown = 0;
    for (int i = 0; i < n; ++i) shown |= ui->cat_order[i] == ui->cat;
    if (!shown) ui->cat = ui->cat_order[0];
    ui->cat_pos = (float)cat_slot(ui, ui->cat);
}

static void copy_label(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void ui_menu_open(ui_state *ui, const char *const *items, int count)
{
    ui_menu *m = &ui->menu;
    if (count > UI_MENU_ITEMS) count = UI_MENU_ITEMS;
    for (int i = 0; i < count; ++i) copy_label(m->items[i], sizeof m->items[i], ui_tr(items[i]));
    m->count = count;
    m->title[0] = '\0';
    m->sel = 0;
    m->open = count > 0;
}

void ui_toast(ui_state *ui, const char *text)
{
    copy_label(ui->toast, sizeof ui->toast, ui_tr(text));
    ui->toast_left = 2.0f;
}

static void animate(ui_state *ui, float dt);

/* Input while the menu is open: it takes every button. */
static void menu_input(ui_state *ui, unsigned pressed, unsigned act)
{
    ui_menu *m = &ui->menu;
    if (act & UI_BTN_UP) m->sel = m->sel > 0 ? m->sel - 1 : m->count - 1;
    if (act & UI_BTN_DOWN) m->sel = m->sel + 1 < m->count ? m->sel + 1 : 0;
    if (pressed & UI_BTN_CROSS) {
        if (ui->event_count < UI_MAX_EVENTS) {
            ui_event *e = &ui->events[ui->event_count++];
            e->type = UI_EV_MENU;
            e->category = m->category;
            e->level = m->level;
            e->index = m->index;
            e->value = m->sel;
        }
        m->open = 0;
    }
    if (pressed & (UI_BTN_CIRCLE | UI_BTN_TRIANGLE)) m->open = 0;
}

/* Input while a row is picked up: ↑/↓ move it, anything else drops it. */
static void move_input(ui_state *ui, unsigned pressed, unsigned act)
{
    const int lvl = ui->level[ui->cat];
    const ui_list *list = &ui->lists[ui->cat][lvl];
    int *sel = &ui->sel[ui->cat][lvl];
    int dir = (act & UI_BTN_UP) ? -1 : (act & UI_BTN_DOWN) ? 1 : 0;
    if (dir && *sel + dir >= 0 && *sel + dir < list->count) {
        emit(ui, UI_EV_MOVE, dir);
        *sel += dir;
    }
    if (pressed & (UI_BTN_CROSS | UI_BTN_CIRCLE | UI_BTN_SELECT)) ui->moving = 0;
}

void ui_open_level(ui_state *ui, int cat)
{
    if (cat < 0 || cat >= UI_CATS) return;
    ui->level[cat] = 1;
    ui->sel[cat][1] = 0;
    ui->scroll[cat][1] = 0.0f;
}

void ui_update(ui_state *ui, unsigned buttons, float dt)
{
    ui->event_count = 0;
    if (ui->style.swap_confirm) {
        /* Everything below treats ✕ as confirm and ○ as back. */
        const unsigned cross = buttons & UI_BTN_CROSS, circle = buttons & UI_BTN_CIRCLE;
        buttons &= ~(unsigned)(UI_BTN_CROSS | UI_BTN_CIRCLE);
        if (cross) buttons |= UI_BTN_CIRCLE;
        if (circle) buttons |= UI_BTN_CROSS;
    }
    const unsigned pressed = buttons & ~ui->buttons, released = ~buttons & ui->buttons;
    const unsigned dirs = buttons & (UI_BTN_UP | UI_BTN_DOWN | UI_BTN_LEFT | UI_BTN_RIGHT);
    unsigned repeat = 0;
    if (pressed & dirs) {
        ui->repeat_at = 0.35f;
    } else if (dirs) {
        ui->repeat_at -= dt;
        if (ui->repeat_at <= 0.0f) {
            repeat = dirs;
            ui->repeat_at += (dirs & (UI_BTN_LEFT | UI_BTN_RIGHT)) ? 0.18f : 0.07f;
        }
    }
    const unsigned act = pressed | repeat;
    ui->buttons = buttons;
    if (ui->menu.open) {
        menu_input(ui, pressed, act);
        animate(ui, dt);
        return;
    }
    if (ui->moving) {
        move_input(ui, pressed, act);
        animate(ui, dt);
        return;
    }

    const int cat = ui->cat, lvl = ui->level[cat];
    const ui_list *list = &ui->lists[cat][lvl];
    int *sel = &ui->sel[cat][lvl];
    const int adjust = list->adjustable && list->count > 0;

    if (cat == UI_CAT_NOW) {
        int volume = ui->volume;
        const int step = ui->style.volume_step > 0 ? ui->style.volume_step : 5;
        if (act & UI_BTN_UP) volume += step;
        if (act & UI_BTN_DOWN) volume -= step;
        volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
        if (volume != ui->volume) {
            ui->volume = volume;
            ui->volume_popup_left = 2.0f;
            emit(ui, UI_EV_VOLUME, volume);
        }
    } else {
        if (act & UI_BTN_UP) --*sel;
        if (act & UI_BTN_DOWN) ++*sel;
        if (*sel >= list->count) *sel = list->count - 1;
        if (*sel < 0) *sel = 0;
    }
    if ((pressed & UI_BTN_CROSS) && adjust) emit(ui, UI_EV_ADJUST, 1);
    else if ((pressed & UI_BTN_CROSS) && cat != UI_CAT_NOW && list->count > 0) emit(ui, UI_EV_OPEN, 0);
    if ((pressed & UI_BTN_CROSS) && cat == UI_CAT_NOW) emit(ui, UI_EV_REPEAT, 0);
    if ((pressed & UI_BTN_CIRCLE) && lvl > 0) {
        emit(ui, UI_EV_BACK, 0);
        ui->level[cat] = 0;
    }
    if (pressed & UI_BTN_SQUARE) emit(ui, cat == UI_CAT_SEARCH ? UI_EV_SEARCH : UI_EV_PAUSE, 0);
    if (pressed & UI_BTN_TRIANGLE) {
        emit(ui, cat == UI_CAT_NOW ? UI_EV_SHUFFLE : UI_EV_OPTIONS, 0);
        /* The host answers UI_EV_OPTIONS with ui_menu_open for this row. */
        ui->menu.category = cat;
        ui->menu.level = lvl;
        ui->menu.index = *sel;
    }
    if (pressed & UI_BTN_SELECT) {
        if (list->movable && list->count > 0) {
            /* Queue and Settings > Categories keep their existing SELECT behaviour. */
            ui->moving = 1;
        } else if (cat == UI_CAT_NOW) {
            if (ui->quick_return_valid && ui->quick_return_cat >= 0 &&
                ui->quick_return_cat < UI_CATS) {
                const int back = ui->quick_return_cat;
                /* Preserve the actual cursor as fallback; the host will then
                 * focus the playing song when it belongs to that list. */
                if (ui->level[back] == ui->quick_return_level) {
                    const int level = ui->quick_return_level;
                    const ui_list *back_list = &ui->lists[back][level];
                    if (back_list->count > 0) {
                        int index = ui->quick_return_sel;
                        if (index >= back_list->count) index = back_list->count - 1;
                        if (index < 0) index = 0;
                        ui->sel[back][level] = index;
                        ui->scroll[back][level] = (float)index;
                    }
                }
                ui->cat = back;
                ui->quick_return_valid = 0;
                emit(ui, UI_EV_QUICK_RETURN, 0);
            }
        } else if (ui->now.active && cat != UI_CAT_SETTINGS) {
            ui->quick_return_cat = cat;
            ui->quick_return_level = lvl;
            ui->quick_return_sel = *sel;
            ui->quick_return_valid = 1;
            ui->cat = UI_CAT_NOW;
        }
    }
    if (pressed & UI_BTN_START) emit(ui, UI_EV_QUIT, 0);

    /* L/R: a tap changes track and holding seeks, or only one of the two. */
    const int lr_mode = ui->style.lr_mode;
    if (lr_mode == UI_LR_SKIP) {
        if (pressed & (UI_BTN_L | UI_BTN_R))
            emit(ui, (pressed & UI_BTN_R) ? UI_EV_NEXT : UI_EV_PREV, 0);
    } else {
        const float hold = lr_mode == UI_LR_SEEK ? 0.0f : SEEK_HOLD;
        if (pressed & (UI_BTN_L | UI_BTN_R)) {
            ui->lr_held = 0.0f;
            ui->lr_seek_at = hold;
        }
        if (buttons & (UI_BTN_L | UI_BTN_R)) {
            if (!(pressed & (UI_BTN_L | UI_BTN_R))) ui->lr_held += dt;
            if (ui->lr_held >= ui->lr_seek_at) {
                emit(ui, UI_EV_SEEK, (buttons & UI_BTN_R) ? 1 : -1);
                ui->lr_seek_at += 0.25f;
            }
        }
        if ((released & (UI_BTN_L | UI_BTN_R)) && ui->lr_held < SEEK_HOLD && lr_mode == UI_LR_BOTH)
            emit(ui, (released & UI_BTN_R) ? UI_EV_NEXT : UI_EV_PREV, 0);
        else if (released & (UI_BTN_L | UI_BTN_R))
            emit(ui, UI_EV_SEEK, 0);    /* end of a seek: jump to the previewed time */
    }

    if (adjust) {
        /* ←/→ change the value instead of the category; ○ leaves first. */
        if (act & UI_BTN_LEFT) emit(ui, UI_EV_ADJUST, -1);
        if (act & UI_BTN_RIGHT) emit(ui, UI_EV_ADJUST, 1);
    } else {
        const int slot = cat_slot(ui, ui->cat);
        if ((act & UI_BTN_LEFT) && slot > 0) ui->cat = ui->cat_order[slot - 1];
        if ((act & UI_BTN_RIGHT) && slot + 1 < ui->cat_count) ui->cat = ui->cat_order[slot + 1];
    }
    animate(ui, dt);
}

static void animate(ui_state *ui, float dt)
{
    ui->cat_pos = approach(ui->cat_pos, (float)cat_slot(ui, ui->cat), anim_rate(ui, 14.0f), dt);
    ui->menu_pos = approach(ui->menu_pos, ui->menu.open ? 1.0f : 0.0f, anim_rate(ui, 18.0f), dt);
    if (ui->toast_left > 0) ui->toast_left -= dt;
    if (ui->volume_popup_left > 0) ui->volume_popup_left -= dt;
    const float fade = 1.0f - expf(-anim_rate(ui, 6.0f) * dt);
    ui_theme *th = &ui->theme;
    const ui_theme *to = &ui->theme_target;
    memcpy(th->name, to->name, sizeof th->name);
    th->bg = ease_color(th->bg, to->bg, fade);
    th->surface = ease_color(th->surface, to->surface, fade);
    th->text = ease_color(th->text, to->text, fade);
    th->dim = ease_color(th->dim, to->dim, fade);
    th->accent = ease_color(th->accent, to->accent, fade);
    th->highlight = ease_color(th->highlight, to->highlight, fade);
    th->progress = ease_color(th->progress, to->progress, fade);
    th->player_bar = ease_color(th->player_bar, to->player_bar, fade);
    th->icons = ease_color(th->icons, to->icons, fade);
    for (int c = 0; c < UI_CATS; ++c) {
        ui->level_pos[c] = approach(ui->level_pos[c], (float)ui->level[c], anim_rate(ui, 14.0f), dt);
        for (int l = 0; l < 2; ++l)
            ui->scroll[c][l] = approach(ui->scroll[c][l], (float)ui->sel[c][l], anim_rate(ui, 16.0f), dt);
    }
}

/* Archive mode is deliberately a distinct renderer, not a denser version
 * of the XMB rows.  The existing directional/category controls are unchanged. */
static int archive_category(const ui_state *ui, int cat)
{
    return ui->style.density == UI_DENSITY_ARCHIVE &&
           (cat == UI_CAT_LIKED || cat == UI_CAT_PLAYLISTS ||
            cat == UI_CAT_MY_PLAYLISTS || cat == UI_CAT_RECENT);
}

/* ------------------------------------------------------------ list styles */

typedef struct list_style {
    float small, big;       /* row heights; also the cover sizes when covers is set */
    int title_small, title_big;
    int covers;
} list_style;

/* Rows for a density and text size; search results are a little tighter. */
static list_style style_for(const ui_state *ui, int search)
{
    static const list_style base[3][2] = {
        { { 28, 44, 13, 15, 1 }, { 24, 38, 12, 14, 1 } },     /* comfortable */
        { { 22, 34, 12, 14, 1 }, { 20, 32, 12, 13, 1 } },     /* compact */
        { { 20, 36, 13, 15, 0 }, { 18, 34, 12, 14, 0 } },     /* text only */
    };
    int d = ui->style.density;
    if (d == UI_DENSITY_ARCHIVE) d = UI_DENSITY_TEXT;
    if (d < 0 || d > 2) d = 0;
    list_style st = base[d][search ? 1 : 0];
    st.covers = st.covers && ui->style.list_covers &&
                ui->style.density != UI_DENSITY_ARCHIVE;
    if (ui->style.text_size == UI_TEXT_SMALL) {
        st.title_small -= 1;
        st.title_big -= 1;
    } else if (ui->style.text_size == UI_TEXT_LARGE) {
        st.title_small += 2;
        st.title_big += 2;
        st.small += 4;
        st.big += 4;
    }
    return st;
}

/* ------------------------------------------------------------ pieces */

static void hint(float *x, unsigned icon, const char *label, uint32_t color)
{
    font_icon(icon, 10, *x, 6, color);
    *x += 13;
    *x += font_draw(FONT_REGULAR, 10, *x, 3, color, ui_tr(label)) + 10;
}

static void draw_top(const ui_state *ui)
{
    const ui_theme *t = &ui->theme;
    float x = 14;
    int cat = ui->cat;
    const int lvl = ui->level[cat];
    /* With ○ as confirm the two icons trade places. */
    const unsigned ok = ui->style.swap_confirm ? ICON_CIRCLE : ICON_CROSS;
    const unsigned back = ui->style.swap_confirm ? ICON_CROSS : ICON_CIRCLE;
    if (ui->moving) {
        x += font_draw(FONT_REGULAR, 10, x, 3, t->dim,
                       ui_tr("\xE2\x86\x91\xE2\x86\x93 Move")) + 10;
        hint(&x, ok, "Done", t->dim);
        cat = -1;
    } else if (ui->style.hide_hints) {
        cat = -1;
    } else if (ui->lists[cat][lvl].adjustable) {
        x += font_draw(FONT_REGULAR, 10, x, 3, t->dim, "\xE2\x86\x90\xE2\x86\x92") + 3;
        hint(&x, ok, "Change", t->dim);
        hint(&x, back, "Back", t->dim);
        if (ui->lists[cat][lvl].movable)
            x += font_draw(FONT_REGULAR, 10, x, 3, t->dim, ui_tr("SELECT Move")) + 10;
        cat = -1;
    }
    switch (cat) {
    case -1:
        break;
    case UI_CAT_QUEUE:
        hint(&x, ok, "Play", t->dim);
        hint(&x, ICON_TRIANGLE, "Options", t->dim);
        x += font_draw(FONT_REGULAR, 10, x, 3, t->dim, ui_tr("SELECT Move")) + 10;
        break;
    case UI_CAT_SEARCH:
        hint(&x, ok, "Play", t->dim);
        hint(&x, ICON_SQUARE, "Search", t->dim);
        hint(&x, ICON_TRIANGLE, "Options", t->dim);
        break;
    case UI_CAT_NOW:
        hint(&x, ICON_SQUARE, ui->now.paused ? "Play" : "Pause", t->dim);
        hint(&x, ok, "Repeat", t->dim);
        hint(&x, ICON_TRIANGLE, "Shuffle", t->dim);
        x += font_draw(FONT_REGULAR, 10, x, 3, t->dim,
                       ui_tr("\xE2\x86\x91\xE2\x86\x93 Vol")) + 10;
        break;
    case UI_CAT_RECENT:
        hint(&x, ok, "Play", t->dim);
        hint(&x, ICON_TRIANGLE, "Options", t->dim);
        break;
    case UI_CAT_SETTINGS:
        hint(&x, ok, lvl == 0 ? "Open" : "Select", t->dim);
        if (lvl > 0) hint(&x, back, "Back", t->dim);
        break;
    case UI_CAT_PLAYLISTS:
    case UI_CAT_MY_PLAYLISTS:
        hint(&x, ok, lvl == 0 ? "Open" : "Play", t->dim);
        if (lvl > 0) hint(&x, back, "Back", t->dim);
        hint(&x, ICON_TRIANGLE, lvl == 0 ? "Pin" : "Options", t->dim);
        break;
    default:
        hint(&x, ok, "Play", t->dim);
        if (lvl > 0) hint(&x, back, "Back", t->dim);
        hint(&x, ICON_TRIANGLE, "Options", t->dim);
        break;
    }

    float right = SCREEN_W - 14;
    if (ui->clock[0]) {
        right -= font_width(FONT_BOLD, 10, ui->clock);
        font_draw(FONT_BOLD, 10, right, 3, t->text, ui->clock);
        right -= 8;
    }
    /* Windows-style inline volume display: icon, bar, percentage.
     * No pill or background; aligned with the clock in the top bar. */
    if (ui->volume_popup_left > 0.0f) {
        const float alpha = clampf(ui->volume_popup_left / 0.3f, 0.0f, 1.0f);
        char percentage[8];
        snprintf(percentage, sizeof percentage, "%d%%", ui->volume);
        const float text_w = font_width(FONT_BOLD, 10, percentage);
        /* Reserve the widest percentage so the icon and bar never shift. */
        const float percentage_w = font_width(FONT_BOLD, 10, "100%");
        const float bar_w = 70.0f;
        const float gap = 9.0f;
        const float icon_w = 12.0f;
        const float volume_x = right - (icon_w + gap + bar_w + gap + percentage_w);
        const float bar_x = volume_x + icon_w + gap;
        font_icon(ui->volume > 0 ? ICON_VOLUME : ICON_VOLUME_MUTE,
                  12, volume_x, 5.0f, color_fade(t->dim, alpha));
        draw_round_rect(bar_x, 10.0f, bar_w, 4.0f, 2.0f,
                        color_fade(t->dim, alpha * 0.5f));
        if (ui->volume > 0)
            draw_round_rect(bar_x, 10.0f, bar_w * (float)ui->volume / 100.0f,
                            4.0f, 2.0f, color_fade(0xFF1DB954u, alpha));
        /* Right-align within the fixed slot; 100% fills it completely. */
        font_draw(FONT_BOLD, 10, bar_x + bar_w + gap + percentage_w - text_w, 3.0f,
                  color_fade(t->text, alpha), percentage);
    }
}

/* The original XMB header enlarged the selected icon enough to obscure
 * nearby tabs. The compact scrolling row keeps EVERY real category name and
 * category order, with one small accent pill for the selected item. Existing
 * Left/Right navigation and animated cat_pos drive its horizontal scrolling. */
static void draw_categories(const ui_state *ui)
{
    if (ui->cat_count <= 0) return;
    const ui_theme *t = &ui->theme;
    const int focus = cat_slot(ui, ui->cat);
    float widths[UI_CATS], positions[UI_CATS];
    float used = 0.0f;
    for (int i = 0; i < ui->cat_count; ++i) {
        const char *label = ui_tr(cat_names[ui->cat_order[i]]);
        widths[i] = clampf(font_width(FONT_BOLD, 10, label) + 35.0f,
                           53.0f, 168.0f);
        positions[i] = used;
        used += widths[i] + NAV_GAP;
    }
    used -= NAV_GAP;

    const float viewport = SCREEN_W - 2.0f * NAV_SIDE;
    const float max_scroll = fmaxf(0.0f, used - viewport);
    /* Interpolate using the EXISTING category slide animation, not an extra
     * stored scroll variable: the selected pill glides smoothly into view. */
    const float focus_pos = clampf(ui->cat_pos, 0.0f, (float)(ui->cat_count - 1));
    const int left = (int)focus_pos;
    const int right = left + 1 < ui->cat_count ? left + 1 : left;
    const float frac = focus_pos - (float)left;
    const float center_a = positions[left] + widths[left] * 0.5f;
    const float center_b = positions[right] + widths[right] * 0.5f;
    const float center = center_a + (center_b - center_a) * frac;
    const float scroll = clampf(center - viewport * 0.5f, 0.0f, max_scroll);

    r_clip((int)NAV_SIDE, NAV_Y - 2, (int)viewport, NAV_H + 4);
    for (int i = 0; i < ui->cat_count; ++i) {
        const int cat = ui->cat_order[i];
        const int active = i == focus;
        const float x = NAV_SIDE + positions[i] - scroll;
        const float w = widths[i];
        if (x + w < NAV_SIDE || x > SCREEN_W - NAV_SIDE) continue;
        if (active)
            draw_round_rect(x, NAV_Y, w, NAV_H, 9, t->accent);
        font_icon(cat_icons[cat], 14, x + 9, NAV_Y + 6,
                  active ? t->bg : t->icons);
        font_draw_fit(active ? FONT_BOLD : FONT_REGULAR, active ? 10 : 9,
                      x + 29, NAV_Y + 7, active ? t->bg : t->dim,
                      ui_tr(cat_names[cat]), w - 33);
    }
    r_clip(0, 0, 0, 0);
}

static void draw_cover(r_tex *tex, uint32_t color, int circle, float x, float y, float size,
                       float alpha, int note)
{
    if (tex) {
        int w, h;
        r_tex_size(tex, &w, &h);
        r_tex_draw(tex, 0, 0, (float)w, (float)h, x, y, size, size, color_fade(0xFFFFFFFFu, alpha));
        return;
    }
    draw_round_rect(x, y, size, size, circle ? size / 2 : (size >= 40 ? 6 : 4), color_fade(color, alpha));
    if (note && size >= 30) {
        int icon = (int)(size * 0.4f);
        font_icon(ICON_MUSIC, icon, x + (size - icon) / 2, y + (size - icon) / 2,
                  color_fade(0xBFFFFFFFu, alpha));
    }
}

static void draw_list(const ui_state *ui, const ui_list *list, float scroll, float x, float top,
                      float bottom, const list_style *st, float alpha, int moving_row)
{
    const ui_theme *t = &ui->theme;
    if (alpha <= 0.01f) return;
    if (list->header[0]) {
        font_draw_fit(FONT_BOLD, 11, x, top - 2, color_fade(t->dim, alpha), list->header,
                      SCREEN_W - x - 20);
        top += 16;
    }
    if (list->count == 0) {
        font_draw(FONT_REGULAR, 12, x, top + 6, color_fade(t->dim, alpha),
                  ui_tr(list->loading ? "Loading\xE2\x80\xA6" : "Nothing here yet"));
        return;
    }
    const float small_h = st->small + 6, big_h = st->big + 6;
    r_clip((int)x - 12, (int)top, SCREEN_W - (int)x + 12, (int)(bottom - top));
    /* The selected row sits one row down once there is a row above it, so
     * the previous item stays visible (dimmed). */
    const float focus = top + small_h * clampf(scroll, 0.0f, 1.0f);
    int first = (int)floorf(scroll) - 2;
    if (first < 0) first = 0;
    for (int i = first; i < list->count; ++i) {
        float d = (float)i - scroll;
        float y = focus + d * small_h + (big_h - small_h) * clampf(d, 0.0f, 1.0f);
        if (y > bottom) break;
        float s = clampf(1.0f - fabsf(d), 0.0f, 1.0f);
        float a = d >= 0 ? 1.0f - fminf(0.55f, 0.3f * d)
                : d >= -1 ? 1.0f + 0.55f * d : clampf(0.45f * (2.0f + d), 0.0f, 1.0f);
        a *= alpha;
        if (a <= 0.01f) continue;
        const ui_row *row = &list->rows[i];
        float size = st->small + (st->big - st->small) * s;
        float indent = (1.0f - s) * 8.0f;
        float cx = x + indent;
        if (i == moving_row) {
            draw_round_rect(cx - 6, y - 3, SCREEN_W - cx - 8, size + 6, 8,
                            color_fade(t->accent, 0.25f * a));
            font_draw(FONT_BOLD, 12, SCREEN_W - 32, y + (size - 16) / 2, color_fade(t->accent, a),
                      "\xE2\x86\x91\xE2\x86\x93");
        }
        float tx = cx;
        if (row->icon && !list->plain) {
            draw_round_rect(cx, y, size, size, size >= 40 ? 8.0f : 5.0f, color_fade(row->color, a));
            const int icon = (int)(size * 0.5f);
            font_icon(row->icon, icon, cx + (size - icon) / 2, y + (size - icon) / 2,
                      color_fade(0xFFFFFFFFu, a));
            tx += size + 10;
        } else if (st->covers && !list->plain) {
            draw_cover(row->cover, row->color, row->round, cx, y, size, a, s > 0.5f);
            tx += size + 10;
        } else if (row->playing) {
            /* Without covers, a bar marks the playing row. */
            draw_round_rect(cx - 8, y + size * 0.2f, 3, size * 0.6f, 1.5f, color_fade(t->accent, a));
        }
        const float max_w = SCREEN_W - tx - 16;
        uint32_t title_color = row->playing ? t->accent : s > 0.5f ? t->highlight : t->text;
        if (s > 0.5f) {
            float th = font_line_height(FONT_XBOLD, st->title_big);
            float sh = row->subtitle[0] ? font_line_height(FONT_REGULAR, 11) : 0;
            float ty = y + (size - th - sh) / 2;
            font_draw_fit(FONT_XBOLD, st->title_big, tx, ty, color_fade(title_color, a), row->title,
                          max_w);
            if (sh > 0)
                font_draw_fit(FONT_REGULAR, 11, tx, ty + th, color_fade(t->dim, a), row->subtitle,
                              max_w);
        } else {
            float th = font_line_height(FONT_REGULAR, st->title_small);
            font_draw_fit(FONT_REGULAR, st->title_small, tx, y + (size - th) / 2,
                          color_fade(title_color, a), row->title, max_w);
        }
    }
    r_clip(0, 0, 0, 0);
}

/* 20 entries/page: 1..10 left, 11..20 right. Direction keys and
 * automatic 20-item paging are unchanged. The selected row's details used
 * to occupy a duplicate footer; its index/count now lives in the header
 * while the sole Now Playing information sits in the mini-player. */
static void draw_archive(const ui_state *ui, int cat, float bottom, float alpha, float slide)
{
    const ui_theme *t = &ui->theme;
    const int level = ui->level[cat];
    const ui_list *list = &ui->lists[cat][level];
    /* All archive lists use one heading; the saved 24px footer is returned
     * to the grid, giving each of its ten rows more vertical breathing room. */
    const float top = 98.0f;
    float rh = (bottom - top - 1.0f) / 10.0f;
    if (rh > 14.0f) rh = 14.0f;
    if (alpha < 0.01f) return;

    const char *heading = list->header[0] ? list->header : ui_tr(cat_names[cat]);
    if (list->count <= 0) {
        font_draw_fit(FONT_BOLD, 10, 16 + slide, 82, color_fade(t->text, alpha),
                      heading, SCREEN_W - 30);
        font_draw(FONT_REGULAR, 12, 20 + slide, top + 8, color_fade(t->dim, alpha),
                  ui_tr(list->loading ? "Loading\xE2\x80\xA6" : "Nothing here yet"));
        return;
    }

    int selected = ui->sel[cat][level];
    if (selected < 0) selected = 0;
    if (selected >= list->count) selected = list->count - 1;
    const int total = ui->archive_total > list->count ? ui->archive_total : list->count;
    const int is_playlist_catalogue = (cat == UI_CAT_PLAYLISTS || cat == UI_CAT_MY_PLAYLISTS)
                                       && level == 0;
    char meta[64];
    snprintf(meta, sizeof meta,
             is_playlist_catalogue ? (ui_language ? "%d liste · %d/%d" : "%d lists · %d/%d")
                                   : (ui_language ? "%d şarkı · %d/%d" : "%d songs · %d/%d"),
             total, selected + 1, total);
    const float meta_w = font_width(FONT_REGULAR, 9, meta);
    float heading_w = SCREEN_W - meta_w - 40.0f;
    if (heading_w < 80.0f) heading_w = 80.0f;
    font_draw_fit(FONT_BOLD, 10, 16 + slide, 82, color_fade(t->text, alpha),
                  heading, heading_w);
    font_draw(FONT_REGULAR, 9, SCREEN_W - 15 - meta_w + slide, 83,
              color_fade(t->dim, alpha), meta);

    const int page_start = (selected / 20) * 20;
    r_clip(10, (int)top - 1, SCREEN_W - 18, (int)(bottom - top));
    for (int cell = 0; cell < 20 && page_start + cell < list->count; ++cell) {
        const int idx = page_start + cell;
        const ui_row *r = &list->rows[idx];
        const int column = cell / 10, line = cell % 10;
        const float x = (column ? 244.0f : 15.0f) + slide;
        const float y = top + (float)line * rh;
        if (idx == selected) {
            draw_round_rect(x, y, 219, rh - 0.6f, 3,
                            color_fade(t->accent, alpha * 0.38f));
        }
        char ordinal[12];
        snprintf(ordinal, sizeof ordinal, "%d", idx + 1);
        const int row_font = font_line_height(FONT_REGULAR, 9) <= rh - 0.5f ? 9 : 8;
        const float text_y = y + (rh - font_line_height(FONT_REGULAR, row_font)) * 0.5f;
        font_draw(FONT_REGULAR, row_font, x + 5, text_y,
                  color_fade(t->dim, alpha), ordinal);
        if (r->playing) font_icon(ICON_PLAY, 9, x + 20, y + (rh - 9.0f) * 0.5f,
                                  color_fade(t->accent, alpha));
        font_draw_fit(FONT_REGULAR, row_font, x + 37, text_y,
                      color_fade(idx == selected ? t->text : r->playing ? t->accent : t->dim,
                                 alpha), r->title, 175);
    }
    r_clip(0, 0, 0, 0);
}

static void draw_levels(const ui_state *ui, int cat, float x, float top, float bottom,
                        const list_style *st, float alpha, float slide)
{
    float lp = ui->level_pos[cat];
    const int moving = ui->moving && cat == ui->cat ? ui->sel[cat][ui->level[cat]] : -1;
    draw_list(ui, &ui->lists[cat][0], ui->scroll[cat][0], x + slide - 60.0f * lp, top, bottom, st,
              alpha * (1.0f - lp), ui->level[cat] == 0 ? moving : -1);
    if (lp > 0.0f)
        draw_list(ui, &ui->lists[cat][1], ui->scroll[cat][1], x + slide + 60.0f * (1.0f - lp), top,
                  bottom, st, alpha * lp, ui->level[cat] == 1 ? moving : -1);
}

static void draw_search(const ui_state *ui, float bottom, float alpha, float slide)
{
    const ui_theme *t = &ui->theme;
    const float x = 30 + slide, y = LIST_TOP - 2, w = SCREEN_W - 54;
    draw_round_rect(x, y, w, 26, 13, color_fade(t->surface, alpha));
    font_icon(ICON_SEARCH, 13, x + 12, y + 7, color_fade(t->dim, alpha));
    const ui_list *results = &ui->lists[UI_CAT_SEARCH][0];
    if (ui->search_query[0]) {
        font_draw_fit(FONT_REGULAR, 12, x + 32, y + 5, color_fade(t->text, alpha), ui->search_query,
                      w - 110);
        char count[24];
        if (results->loading) snprintf(count, sizeof count, "%s", ui_tr("Searching…"));
        else if (ui_language) snprintf(count, sizeof count, "%d sonuç", results->count);
        else snprintf(count, sizeof count, "%d results", results->count);
        float cw = font_width(FONT_REGULAR, 10, count);
        font_draw(FONT_REGULAR, 10, x + w - 12 - cw, y + 7, color_fade(t->dim, alpha), count);
        const list_style st = style_for(ui, 1);
        draw_levels(ui, UI_CAT_SEARCH, 30 + slide, y + 34, bottom, &st, alpha, 0);
    } else {
        font_draw(FONT_REGULAR, 12, x + 32, y + 5, color_fade(t->dim, alpha),
                  ui->search_hint ? ui_tr(ui->search_hint) : ui_tr("Press \xE2\x96\xA1 to search Spotify"));
    }
}

static void draw_progress(const ui_state *ui, float x, float y, float w, float h, float alpha)
{
    const ui_theme *t = &ui->theme;
    float f = ui->now.dur_ms ? clampf((float)ui->now.pos_ms / (float)ui->now.dur_ms, 0, 1) : 0;
    r_rect(x, y, w, h, color_fade(color_mix(t->bg, t->dim, 0.25f), alpha));
    r_rect(x, y, w * f, h, color_fade(t->progress, alpha));
}

/* The seek bar with its knob and the two times under it. */
static void draw_seek_bar(const ui_state *ui, float x, float y, float w, float alpha)
{
    const ui_theme *t = &ui->theme;
    const ui_now *n = &ui->now;
    draw_round_rect(x, y, w, 4, 2, color_fade(color_mix(t->bg, t->dim, 0.25f), alpha));
    float f = n->dur_ms ? clampf((float)n->pos_ms / (float)n->dur_ms, 0, 1) : 0;
    draw_round_rect(x, y, w * f, 4, 2, color_fade(t->progress, alpha));
    draw_round_rect(x + w * f - 5, y - 3, 10, 10, 5,
                    color_fade(n->seeking ? t->accent : t->text, alpha));
    char pos[16], dur[16];
    format_time(n->pos_ms, pos, sizeof pos);
    format_time(n->dur_ms, dur, sizeof dur);
    font_draw(FONT_REGULAR, 10, x, y + 8, color_fade(t->dim, alpha), pos);
    font_draw(FONT_REGULAR, 10, x + w - font_width(FONT_REGULAR, 10, dur), y + 8,
              color_fade(t->dim, alpha), dur);
}

/* Compact classic-player controls: the centre action is emphasized
 * without enlarging the category navigation. All PSP buttons and event
 * handlers retain their established mappings. */
static void draw_controls(const ui_state *ui, float x, float cy, float alpha)
{
    const ui_theme *t = &ui->theme;
    const ui_now *n = &ui->now;
    font_icon(ICON_SKIP_BACK, 20, x, cy - 10, color_fade(t->text, alpha));
    draw_round_rect(x + 34, cy - 20, 40, 40, 20, color_fade(t->accent, alpha));
    font_icon(n->paused ? ICON_PLAY : ICON_PAUSE, 17, x + 45, cy - 9,
              color_fade(t->bg, alpha));
    font_icon(ICON_SKIP_FORWARD, 20, x + 88, cy - 10, color_fade(t->text, alpha));
    font_icon(ICON_SHUFFLE, 17, x + 126, cy - 8,
              color_fade(n->shuffle ? t->accent : t->dim, alpha));
    font_icon(n->repeat == 2 ? ICON_REPEAT_ONE : ICON_REPEAT, 17, x + 161, cy - 8,
              color_fade(n->repeat ? t->accent : t->dim, alpha));
    /* Audio is adjusted with Up/Down, so this is a status glyph only. */
    font_icon(ui->volume > 0 ? ICON_VOLUME : ICON_VOLUME_MUTE, 17, x + 228,
              cy - 8, color_fade(t->dim, alpha));
}

static void draw_next(const ui_state *ui, float x, float y, float width, float alpha)
{
    const ui_now *n = &ui->now;
    if (!n->next[0] || width < 60.0f) return;
    const char *label = ui_tr("Next:");
    const float label_w = font_draw(FONT_BOLD, 10, x, y,
                                    color_fade(ui->theme.accent, alpha), label);
    font_draw_fit(FONT_REGULAR, 10, x + label_w + 6, y,
                  color_fade(ui->theme.text, alpha), n->next,
                  width - label_w - 8);
}

static void draw_now_centered(const ui_state *ui, float alpha, float slide)
{
    const ui_theme *t = &ui->theme;
    const ui_now *n = &ui->now;
    const float size = 104, cx = (SCREEN_W - size) / 2 + slide, cy = 86;
    draw_cover(n->cover, n->color, 0, cx, cy, size, alpha, 1);
    const float w = SCREEN_W - 80;
    float tw = fminf(font_width(FONT_XBOLD, 17, n->title), w);
    font_draw_fit(FONT_XBOLD, 17, (SCREEN_W - tw) / 2 + slide, cy + size + 4, color_fade(t->text, alpha),
                  n->title, w);
    const char *sub = n->loading ? ui_tr("Loading\xE2\x80\xA6") : n->artist;
    float sw = fminf(font_width(FONT_REGULAR, 12, sub), w);
    font_draw_fit(FONT_REGULAR, 12, (SCREEN_W - sw) / 2 + slide, cy + size + 26,
                  color_fade(color_mix(t->dim, t->text, 0.5f), alpha), sub, w);
    const float bar_x = 110 + slide, bar_w = SCREEN_W - 220, bar_y = 247;
    draw_round_rect(bar_x, bar_y, bar_w, 4, 2, color_fade(color_mix(t->bg, t->dim, 0.25f), alpha));
    float f = n->dur_ms ? clampf((float)n->pos_ms / (float)n->dur_ms, 0, 1) : 0;
    draw_round_rect(bar_x, bar_y, bar_w * f, 4, 2, color_fade(t->progress, alpha));
    draw_round_rect(bar_x + bar_w * f - 5, bar_y - 3, 10, 10, 5,
                    color_fade(n->seeking ? t->accent : t->text, alpha));
    char pos[16], dur[16];
    format_time(n->pos_ms, pos, sizeof pos);
    format_time(n->dur_ms, dur, sizeof dur);
    font_draw(FONT_REGULAR, 10, bar_x - 10 - font_width(FONT_REGULAR, 10, pos), bar_y - 5,
              color_fade(t->dim, alpha), pos);
    font_draw(FONT_REGULAR, 10, bar_x + bar_w + 10, bar_y - 5, color_fade(t->dim, alpha), dur);
    /* State icons at the sides: play/pause left, shuffle and repeat right. */
    font_icon(n->paused ? ICON_PLAY : ICON_PAUSE, 14, 30 + slide, bar_y - 5, color_fade(t->text, alpha));
    font_icon(ICON_SHUFFLE, 14, SCREEN_W - 64 + slide, bar_y - 5,
              color_fade(n->shuffle ? t->accent : t->dim, alpha));
    font_icon(n->repeat == 2 ? ICON_REPEAT_ONE : ICON_REPEAT, 14, SCREEN_W - 42 + slide, bar_y - 5,
              color_fade(n->repeat ? t->accent : t->dim, alpha));
    if (n->remote) font_icon(ICON_CAST, 14, cx + size + 8, cy, color_fade(t->accent, alpha));
}

/* Faint spectrum bars along the bottom edge, under the Now Playing screen. */
static void draw_visualizer(const ui_state *ui, float alpha)
{
    const int bands = 16;
    const float gap = 3, w = (SCREEN_W - gap * (float)(bands + 1)) / (float)bands;
    for (int b = 0; b < bands; ++b) {
        const float h = 4.0f + 56.0f * clampf(ui->now.spectrum[b], 0.0f, 1.0f);
        draw_round_rect(gap + (float)b * (w + gap), SCREEN_H - h, w, h + 4, 3,
                        color_fade(ui->theme.accent, 0.22f * alpha));
    }
}

static void draw_now(const ui_state *ui, float alpha, float slide)
{
    const ui_theme *t = &ui->theme;
    const ui_now *n = &ui->now;
    if (n->active && ui->style.visualizer) draw_visualizer(ui, alpha);
    if (!n->active) {
        font_draw(FONT_BOLD, 15, 100 + slide, 120, color_fade(t->text, alpha), ui_tr("Nothing playing"));
        font_draw(FONT_REGULAR, 12, 100 + slide, 142, color_fade(t->dim, alpha),
                  ui_tr("Pick a song in Liked Songs, Playlists or Search."));
        return;
    }
    if (ui->style.now_layout == UI_NOW_CENTERED) {
        draw_now_centered(ui, alpha, slide);
        return;
    }
    const int text_only = ui->style.now_layout == UI_NOW_TEXT;
    const float cx = (text_only ? 0.0f : 19.0f) + slide;
    const float cy = 83.0f, size = text_only ? 0.0f : 156.0f;
    if (!text_only) draw_cover(n->cover, n->color, 0, cx, cy, size, alpha, 1);

    /* Keep room for the album art while giving Next: its own readable line. */
    const float x = (text_only ? 28.0f : 197.0f) + slide;
    const float w = SCREEN_W - 18.0f - x + slide;
    const int title = text_only ? 22 : 18;
    const int artist = text_only ? 15 : 13;
    const int album = text_only ? 12 : 11;
    font_draw_fit(FONT_XBOLD, title, x, 87, color_fade(t->text, alpha),
                  n->title, w);
    font_draw_fit(FONT_REGULAR, artist, x, 116,
                  color_fade(color_mix(t->dim, t->text, 0.5f), alpha),
                  n->artist, w);
    font_draw_fit(FONT_REGULAR, album, x, 138, color_fade(t->dim, alpha),
                  n->loading ? ui_tr("Loading\xE2\x80\xA6") : n->album, w);
    draw_next(ui, x, 167, w, alpha);

    draw_seek_bar(ui, x, 195, w, alpha);
    draw_controls(ui, x, 243, alpha);
    if (n->remote)
        font_icon(ICON_CAST, 14, x + w - 14, 85,
                  color_fade(t->accent, alpha));
}

/* Archive mode uses one compact, information-rich player. Reuse the
 * already downloaded Now Playing cover: archive list thumbnails remain off,
 * so this costs no additional cover requests and keeps the user's preference. */
static void draw_archive_mini(const ui_state *ui)
{
    const ui_theme *t = &ui->theme;
    const ui_now *n = &ui->now;
    const float y = SCREEN_H - ARCHIVE_MINI_H;

    r_rect(0, y, SCREEN_W, ARCHIVE_MINI_H, t->player_bar);
    r_rect(0, y, SCREEN_W, 1, color_mix(t->bg, t->dim, 0.30f));
    /* Keep this 44px strip even when idle so opening a song never shrinks
     * the 20-row archive. An idle message replaces fake track metadata. */
    if (!n->active) {
        font_icon(ICON_MUSIC, 17, 17, y + 13, t->dim);
        font_draw(FONT_BOLD, 11, 45, y + 13, t->dim, ui_tr("Nothing playing"));
        return;
    }
    font_icon(n->paused ? ICON_PLAY : ICON_PAUSE, 16, 11, y + 14, t->accent);
    draw_cover(n->cover, n->color, 0, 35, y + 5, 34, 1.0f, 0);

    const float text_x = 80.0f, text_w = 161.0f;
    font_draw_fit(FONT_BOLD, 11, text_x, y + 6, t->text, n->title, text_w);
    font_draw_fit(FONT_REGULAR, 10, text_x, y + 23, t->dim, n->artist, text_w);

    char pos[16], dur[16], span[48];
    format_time(n->pos_ms, pos, sizeof pos);
    format_time(n->dur_ms, dur, sizeof dur);
    snprintf(span, sizeof span, "%s / %s", pos, dur);
    if (!n->loading) {
        const float tw = font_width(FONT_REGULAR, 10, span);
        const float time_x = SCREEN_W - tw - 12.0f;
        const float bar_x = 252.0f;
        const float bar_w = time_x - bar_x - 12.0f;
        if (bar_w > 16.0f) draw_progress(ui, bar_x, y + 28, bar_w, 4, 1.0f);
        font_draw(FONT_REGULAR, 10, time_x, y + 25, t->dim, span);
    }
}

static void draw_mini(const ui_state *ui)
{
    if (archive_category(ui, ui->cat)) {
        draw_archive_mini(ui);
        return;
    }
    const ui_theme *t = &ui->theme;
    const ui_now *n = &ui->now;
    const float y = SCREEN_H - MINI_H;
    r_rect(0, y, SCREEN_W, MINI_H, t->player_bar);
    if (!n->active) {
        font_icon(ICON_MUSIC, 15, 12, y + 10, t->dim);
        font_draw(FONT_BOLD, 11, 37, y + 9, t->dim, ui_tr("Nothing playing"));
        return;
    }
    draw_progress(ui, 0, y, SCREEN_W, 2, 1.0f);
    if (ui->style.list_covers && ui->style.density != UI_DENSITY_ARCHIVE)
        draw_cover(n->cover, n->color, 0, 12, y + 7, 22, 1.0f, 0);

    char span[48], pos[16], dur[16];
    format_time(n->pos_ms, pos, sizeof pos);
    format_time(n->dur_ms, dur, sizeof dur);
    snprintf(span, sizeof span, "%s / %s", pos, dur);
    float right = SCREEN_W - 12 - 14;
    font_icon(n->paused ? ICON_PLAY : ICON_PAUSE, 14, right, y + 11, t->text);
    right -= 10 + font_width(FONT_REGULAR, 10, span);
    font_draw(FONT_REGULAR, 10, right, y + 10, t->dim, n->loading ? "" : span);

    float x = ui->style.list_covers && ui->style.density != UI_DENSITY_ARCHIVE ? 42.0f : 12.0f;
    float tw = font_draw_fit(FONT_BOLD, 12, x, y + 9, t->text, n->title, right - x - 80);
    font_draw_fit(FONT_REGULAR, 11, x + tw + 8, y + 10, t->dim, n->artist, right - (x + tw + 8) - 12);
}

/* ------------------------------------------------------------ frame */

void ui_prebake(const ui_state *ui)
{
    /* The shared tab strip uses small labels in EVERY list density. Bake
     * both faces before the first rendered frame to avoid mid-song stalls. */
    font_draw(FONT_REGULAR, 9, 0, 0, 0, "a");
    font_draw(FONT_BOLD, 10, 0, 0, 0, "a");
    /* Transparent draws bake an atlas without drawing anything. */
    for (int search = 0; search < 2; ++search) {
        const list_style st = style_for(ui, search);
        font_draw(FONT_REGULAR, st.title_small, 0, 0, 0, "a");
        font_draw(FONT_XBOLD, st.title_big, 0, 0, 0, "a");
    }
    if (ui->style.density == UI_DENSITY_ARCHIVE) {
        /* Archive adds 9px text and 10px bold; prepare before the first frame. */
        font_draw(FONT_REGULAR, 8, 0, 0, 0, "a");
        font_draw(FONT_REGULAR, 9, 0, 0, 0, "a");
        font_draw(FONT_REGULAR, 10, 0, 0, 0, "a");
        font_draw(FONT_BOLD, 10, 0, 0, 0, "a");
        font_icon(ICON_PLAY, 9, 0, 0, 0);
    }
    if (ui->style.now_layout == UI_NOW_CENTERED) font_draw(FONT_XBOLD, 17, 0, 0, 0, "a");
    if (ui->style.now_layout == UI_NOW_TEXT) {
        font_draw(FONT_XBOLD, 24, 0, 0, 0, "a");
        font_draw(FONT_REGULAR, 15, 0, 0, 0, "a");
    }
}

void ui_draw(const ui_state *ui)
{
    const ui_theme *t = &ui->theme;
    r_clip(0, 0, 0, 0);
    if (ui->style.backdrop && !(ui->style.density == UI_DENSITY_ARCHIVE &&
                                 ui->cat != UI_CAT_NOW && ui->style.archive_hide_blurred_cover)) {
        int w, h;
        r_tex_size(ui->style.backdrop, &w, &h);
        r_tex_draw(ui->style.backdrop, 0, 0, (float)w, (float)h, 0, 0, SCREEN_W, SCREEN_H, 0xFFFFFFFFu);
        r_rect(0, 0, SCREEN_W, SCREEN_H, color_fade(t->bg, clampf(ui->style.backdrop_dim, 0.0f, 1.0f)));
    } else {
        r_rect(0, 0, SCREEN_W, SCREEN_H, t->bg);
    }
    draw_top(ui);
    draw_categories(ui);

    /* Allocate the mini-player space in every browse state, regardless of
     * playback. Only Now Playing uses the full 272px canvas. */
    const int mini = ui->cat != UI_CAT_NOW;
    const float bottom = (float)(mini ? SCREEN_H - (archive_category(ui, ui->cat) ? ARCHIVE_MINI_H : MINI_H) : SCREEN_H);
    /* The new category's content slides in from the side it came from. */
    const float lag = (float)cat_slot(ui, ui->cat) - ui->cat_pos;
    const float alpha = clampf(1.0f - fabsf(lag) * 1.6f, 0.0f, 1.0f);
    const float slide = lag * 40.0f;
    switch (ui->cat) {
    case UI_CAT_SEARCH:
        draw_search(ui, bottom, alpha, slide);
        break;
    case UI_CAT_NOW:
        draw_now(ui, alpha, slide);
        break;
    default: {
        if (archive_category(ui, ui->cat))
            draw_archive(ui, ui->cat, bottom, alpha, slide);
        else {
            const list_style st = style_for(ui, 0);
            draw_levels(ui, ui->cat, LIST_X, LIST_TOP, bottom, &st, alpha, slide);
        }
        break;
    }
    }
    if (mini) draw_mini(ui);

    if (ui->toast_left > 0 && ui->toast[0]) {
        const float a = clampf(ui->toast_left / 0.3f, 0.0f, 1.0f);
        /* Whole pixels, so the pill's pieces meet without a seam. */
        const float w = floorf(font_width(FONT_BOLD, 12, ui->toast) + 28);
        const float x = floorf((SCREEN_W - w) / 2), y = bottom - 34;
        draw_round_rect(x, y, w, 26, 13, color_fade(t->text, a));
        font_draw(FONT_BOLD, 12, x + 14, y + 5, color_fade(t->bg, a), ui->toast);
    }

    const float mp = ui->menu_pos;
    if (mp > 0.01f) {
        const ui_menu *m = &ui->menu;
        r_rect(0, 0, SCREEN_W, SCREEN_H, color_fade(0xFF000000u, 0.55f * mp));
        const float head = m->title[0] ? 26.0f : 0.0f;
        const float w = 230, h = (float)m->count * 26 + 16 + head;
        const float x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 + (1.0f - mp) * 16;
        draw_round_rect(x, y, w, h, 12, color_fade(t->surface, mp));
        if (head > 0)
            font_draw_fit(FONT_BOLD, 13, x + 16, y + 10, color_fade(t->text, mp), m->title, w - 32);
        for (int i = 0; i < m->count; ++i) {
            const float iy = y + 8 + head + (float)i * 26;
            const int on = i == m->sel;
            if (on) draw_round_rect(x + 6, iy, w - 12, 24, 8, color_fade(t->accent, mp));
            font_draw_fit(on ? FONT_BOLD : FONT_REGULAR, 13, x + 16, iy + 4,
                          color_fade(on ? t->bg : t->text, mp), m->items[i], w - 32);
        }
    }
}
