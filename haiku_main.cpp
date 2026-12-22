#include "game.h"

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Directory.h>
#include <Entry.h>
#include <MediaDefs.h>
#include <SimpleGameSound.h>
#include <FilePanel.h>
#include <Font.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Path.h>
#include <String.h>
#include <TextControl.h>
#include <TranslationUtils.h>
#include <View.h>
#include <Window.h>

void OpenHaikuLevelEditor(BPoint pos, int startLevel, const char *activePack, BMessenger target);

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

static const char *APP_SIG = "application/x-vnd.loderunner2";

static const char *SOUND_FILES[NUM_SOUNDS] = {
    "sounds/start.wav",     "sounds/ladder.wav",
    "sounds/gold.wav",      "sounds/dig.wav",
    "sounds/dead.wav",      "sounds/fall.wav",
    "sounds/down.wav",      "sounds/trap.wav",
    "sounds/bump.wav",      "sounds/reborn.wav",
    "sounds/catch.wav",     "sounds/drop_gold.wav",
    "sounds/endgame1.wav",  "sounds/endgame2.wav",
    "sounds/endgame3.wav"
};

static BSimpleGameSound *g_sounds[NUM_SOUNDS];
static bool g_soundEnabled = true;

static BSimpleGameSound *LoadWavToRam(const char *path) {
    FILE *f = std::fopen(path, "rb");
    if (!f) return nullptr;
    std::fseek(f, 0, SEEK_END);
    long fsz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (fsz < 44) { std::fclose(f); return nullptr; }
    std::vector<uint8> raw((size_t)fsz);
    if (std::fread(raw.data(), 1, (size_t)fsz, f) != (size_t)fsz) {
        std::fclose(f);
        return nullptr;
    }
    std::fclose(f);
    if (std::memcmp(raw.data(), "RIFF", 4) != 0 || std::memcmp(raw.data() + 8, "WAVE", 4) != 0)
        return nullptr;

    uint16 channels = 1, bits = 8;
    uint32 rate = 22050;
    const uint8 *pcm = nullptr;
    uint32 pcmLen = 0;
    size_t pos = 12;
    while (pos + 8 <= raw.size()) {
        uint32 csz = (uint32)raw[pos + 4] | ((uint32)raw[pos + 5] << 8) |
                     ((uint32)raw[pos + 6] << 16) | ((uint32)raw[pos + 7] << 24);
        if (std::memcmp(raw.data() + pos, "fmt ", 4) == 0 && pos + 24 <= raw.size()) {
            channels = (uint16)raw[pos + 10] | ((uint16)raw[pos + 11] << 8);
            rate = (uint32)raw[pos + 12] | ((uint32)raw[pos + 13] << 8) |
                   ((uint32)raw[pos + 14] << 16) | ((uint32)raw[pos + 15] << 24);
            bits = (uint16)raw[pos + 22] | ((uint16)raw[pos + 23] << 8);
        } else if (std::memcmp(raw.data() + pos, "data", 4) == 0) {
            pcm = raw.data() + pos + 8;
            pcmLen = (pos + 8 + csz <= raw.size()) ? csz : (uint32)(raw.size() - pos - 8);
            break;
        }
        pos += 8 + csz + (csz & 1);
    }
    if (!pcm || pcmLen == 0) return nullptr;

    gs_audio_format fmt = {};
    fmt.frame_rate = (float)rate;
    fmt.channel_count = channels;
    fmt.format = (bits == 16) ? gs_audio_format::B_GS_S16 : gs_audio_format::B_GS_U8;
    fmt.byte_order = B_MEDIA_LITTLE_ENDIAN;
    size_t frameSize = (size_t)channels * (bits / 8);
    if (frameSize == 0) return nullptr;
    fmt.buffer_size = 1024;
    BSimpleGameSound *snd = new BSimpleGameSound(pcm, pcmLen / frameSize, &fmt);
    if (snd->InitCheck() != B_OK) {
        delete snd;
        return nullptr;
    }
    return snd;
}

static bigtime_t g_lastCatchTime = 0;

extern "C" void play_sfx(int sfx_id) {
    if (!g_soundEnabled) return;
    if ((unsigned int)sfx_id >= NUM_SOUNDS || !g_sounds[sfx_id]) return;
    if (sfx_id == SFX_FALL) {
        if (!g_sounds[sfx_id]->IsPlaying())
            g_sounds[sfx_id]->StartPlaying();
    } else if (sfx_id == SFX_CATCH) {
        bigtime_t now = system_time();
        if (now - g_lastCatchTime >= 120000) {
            g_lastCatchTime = now;
            g_sounds[sfx_id]->StopPlaying();
            g_sounds[sfx_id]->StartPlaying();
        }
    } else {
        if (sfx_id == SFX_DOWN && g_sounds[SFX_FALL])
            g_sounds[SFX_FALL]->StopPlaying();
        g_sounds[sfx_id]->StopPlaying();
        g_sounds[sfx_id]->StartPlaying();
    }
}

struct HighScoreEntry {
    char name[32];
    int level;
    int score;
};

enum {
    MSG_TICK = 'tick', MSG_EDITOR = 'edit', MSG_NEW_GAME = 'newg', MSG_SAVE = 'save',
    MSG_LOAD = 'load', MSG_GOTO_DLG = 'gotd', MSG_GOTO_APPLY = 'gota',
    MSG_PACK_SELECT = 'pcks', MSG_PACK_BROWSE = 'pckb', MSG_PACK_CHOSEN = 'pckc',
    MSG_SUICIDE = 'suic', MSG_HIGHSCORES = 'hisc', MSG_HS_SUBMIT = 'hssb',
    MSG_PAUSE = 'paus', MSG_SOUND = 'sndt', MSG_SPEED = 'spds', MSG_AI_MODE = 'aimd',
    MSG_SCALE = 'scls', MSG_HELP = 'help', MSG_ABOUT = 'abou'
};

enum {
    TINT_RED = 0, TINT_WHITE, TINT_YELLOW, TINT_ORANGE,
    TINT_GREEN, TINT_CYAN, TINT_BLUE, TINT_COUNT
};

static BBitmap *MakeTintedBitmap(const BBitmap *src, uint8 r, uint8 g, uint8 b) {
    if (!src) return nullptr;
    BRect bounds = src->Bounds();
    int w = bounds.IntegerWidth() + 1;
    int h = bounds.IntegerHeight() + 1;

    BBitmap *src32 = new BBitmap(bounds, B_RGBA32, true);
    BView *convView = new BView(bounds, "conv", B_FOLLOW_NONE, 0);
    src32->Lock();
    src32->AddChild(convView);
    convView->SetHighColor(0, 0, 0, 255);
    convView->FillRect(bounds);
    convView->DrawBitmap(src, BPoint(0, 0));
    convView->Sync();
    src32->RemoveChild(convView);
    src32->Unlock();
    delete convView;

    BBitmap *dst = new BBitmap(bounds, B_RGBA32);
    const uint8 *sbits = (const uint8 *)src32->Bits();
    int32 sbpr = src32->BytesPerRow();
    uint8 *dbits = (uint8 *)dst->Bits();
    int32 dbpr = dst->BytesPerRow();

    for (int y = 0; y < h; y++) {
        const uint8 *srow = sbits + y * sbpr;
        uint8 *drow = dbits + y * dbpr;
        for (int x = 0; x < w; x++) {
            uint8 sb = srow[x * 4 + 0];
            uint8 sg = srow[x * 4 + 1];
            uint8 sr = srow[x * 4 + 2];
            if (sr > 10 || sg > 10 || sb > 10) {
                drow[x * 4 + 0] = b;
                drow[x * 4 + 1] = g;
                drow[x * 4 + 2] = r;
                drow[x * 4 + 3] = 255;
            } else {
                drow[x * 4 + 0] = drow[x * 4 + 1] = drow[x * 4 + 2] = drow[x * 4 + 3] = 0;
            }
        }
    }
    delete src32;
    return dst;
}

static int GetEntityTile(const GameState *gs, const Entity *ent, int enemyIdx = -1) {
    if (ent->trap_timer > 0)
        return (ent->trap_timer <= 8) ? (18 + (ent->trap_timer % 4)) : 17;
    if (ent->dig_timer > 0)
        return (ent->dig_dir == DIR_DIG_RIGHT) ? 35 : 36;
    uint8 curr = gs->map[ent->x][ent->y];
    if (ent->dir == DIR_UP || (ent->dir == DIR_DOWN && curr == TILE_LADDER))
        return 18 + (ent->sub_step % 4);
    if ((ent->dir == DIR_DOWN && curr != TILE_LADDER) ||
        (ent->dir == DIR_NONE && is_falling((GameState *)gs, ent->x, ent->y, enemyIdx)))
        return 17;
    if (curr == TILE_ROPE)
        return 13 + (ent->sub_step % 4);
    return (ent->last_dir == DIR_LEFT) ? (5 + ent->sub_step % 4) : (9 + ent->sub_step % 4);
}

static BPoint GetEntityPos(const Entity *ent, int scale) {
    int dx = 0, dy = 0;
    int sx = (TILE_W * scale) / 4, sy = (TILE_H * scale) / 4;
    if (ent->dir == DIR_LEFT) dx = -ent->sub_step * sx;
    else if (ent->dir == DIR_RIGHT) dx = ent->sub_step * sx;
    else if (ent->dir == DIR_UP) dy = -ent->sub_step * sy;
    else if (ent->dir == DIR_DOWN) dy = ent->sub_step * sy;
    if (ent->trap_timer > 0) {
        if (ent->trap_timer <= 8)
            dy = -((9 - ent->trap_timer) * TILE_H * scale) / 8;
        else if (ent->trap_timer <= 10)
            dx = (ent->trap_timer % 2 == 0) ? -scale : scale;
    }
    return BPoint(ent->x * TILE_W * scale + dx, ent->y * TILE_H * scale + dy);
}

static void StyleTextControlForTheme(BTextControl *tc) {
    tc->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    tc->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
    tc->SetHighUIColor(B_PANEL_TEXT_COLOR);
    BTextView *tv = tc->TextView();
    if (tv) {
        tv->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
        tv->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
        rgb_color fg = ui_color(B_DOCUMENT_TEXT_COLOR);
        tv->SetFontAndColor(0, tv->TextLength(), be_plain_font, B_FONT_ALL, &fg);
        tv->SetFontAndColor(be_plain_font, B_FONT_ALL, &fg);
    }
}

class PromptWindow : public BWindow {
public:
    PromptWindow(BRect frame, const char *title, const char *label,
                 const char *initial, BMessenger target, uint32 what,
                 int extraScore = 0, int extraLevel = 0)
        : BWindow(BRect(frame.left, frame.top, frame.left + 320, frame.top + 108),
                  title, B_TITLED_WINDOW,
                  B_NOT_RESIZABLE | B_NOT_ZOOMABLE),
          fTarget(target), fWhat(what), fScore(extraScore), fLevel(extraLevel) {
        BView *bg = new BView(Bounds(), "bg", B_FOLLOW_ALL, B_WILL_DRAW);
        bg->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
        AddChild(bg);
        fInput = new BTextControl(BRect(18, 18, 302, 46), "input", label, initial, nullptr);
        fInput->SetDivider(58);
        StyleTextControlForTheme(fInput);
        bg->AddChild(fInput);
        BButton *cancel = new BButton(BRect(126, 64, 210, 92), "cancel", "Cancel", new BMessage('cncl'));
        BButton *ok = new BButton(BRect(218, 64, 302, 92), "ok", "OK", new BMessage('ok__'));
        bg->AddChild(cancel);
        bg->AddChild(ok);
        SetDefaultButton(ok);
        fInput->MakeFocus(true);
    }
    void MessageReceived(BMessage *msg) override {
        if (msg->what == 'ok__') {
            BMessage out(fWhat);
            out.AddString("text", fInput->Text());
            out.AddInt32("score", fScore);
            out.AddInt32("level", fLevel);
            fTarget.SendMessage(&out);
            PostMessage(B_QUIT_REQUESTED);
            return;
        }
        if (msg->what == 'cncl') { PostMessage(B_QUIT_REQUESTED); return; }
        BWindow::MessageReceived(msg);
    }
private:
    BMessenger fTarget;
    uint32 fWhat;
    int fScore, fLevel;
    BTextControl *fInput;
};

static BBitmap *LoadAppIconBitmap() {
    const char *cands[3] = {
        "icons/loderunner2.png",
        "icons_png/pointer_11000_rle.png",
        "icons/loderunner2.bmp"
    };
    for (int i = 0; i < 3; i++) {
        BBitmap *b = BTranslationUtils::GetBitmap(get_asset_path(cands[i]));
        if (b && b->IsValid()) return b;
        delete b;
    }
    return nullptr;
}

class AboutWindow : public BWindow {
public:
    AboutWindow(BPoint o)
        : BWindow(BRect(o.x, o.y, o.x + 540, o.y + 244),
                  "About BeLodeRunner", B_TITLED_WINDOW,
                  B_NOT_RESIZABLE | B_NOT_ZOOMABLE) {
        BView *bg = new BView(Bounds(), "about_bg", B_FOLLOW_ALL, B_WILL_DRAW);
        bg->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
        AddChild(bg);
        BBitmap *icon = LoadAppIconBitmap();
        class AboutCanvas : public BView {
        public:
            BBitmap *fIcon;
            AboutCanvas(BRect r, BBitmap *ic)
                : BView(r, "ac", B_FOLLOW_ALL, B_WILL_DRAW), fIcon(ic) {
                SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
            }
            ~AboutCanvas() override { delete fIcon; }
            void Draw(BRect) override {
                BRect frame(18, 22, 86, 90);
                SetHighColor(0, 0, 0);
                FillRect(frame);
                if (fIcon) {
                    SetDrawingMode(B_OP_ALPHA);
                    DrawBitmap(fIcon, fIcon->Bounds(), frame.InsetByCopy(2, 2));
                    SetDrawingMode(B_OP_COPY);
                }
                SetHighUIColor(B_PANEL_TEXT_COLOR);
                SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
                BFont bold(be_bold_font);
                bold.SetSize(13);
                SetFont(&bold);
                DrawString("BeLodeRunner version 1.31", BPoint(106, 36));
                SetFont(be_plain_font);
                DrawString("Original CP/M version (C) 1990", BPoint(106, 62));
                DrawString("by S.A.Dolenko & A.A.Devyatov", BPoint(106, 80));
                DrawString("OS/2 version (C) 1999 by Max Alekseyev", BPoint(106, 104));
                DrawString("with the power of Virtual Pascal", BPoint(106, 122));
                DrawString("Haiku Native BeAPI Port", BPoint(106, 144));
                DrawString("Port by Mieszko Kowalsky <mieszko.kowalsky@gmail.com>", BPoint(106, 164));
            }
        };
        bg->AddChild(new AboutCanvas(BRect(0, 0, 540, 190), icon));
        BButton *ok = new BButton(BRect(230, 198, 310, 226), "ok", "OK", new BMessage(B_QUIT_REQUESTED));
        bg->AddChild(ok);
        SetDefaultButton(ok);
    }
};


class IconMenuItem : public BMenuItem {
public:
    IconMenuItem(const char *label, BMessage *msg, BBitmap *icon,
                 char shortcut = 0, uint32 modifiers = 0)
        : BMenuItem(label, msg, shortcut, modifiers), fIcon(icon) {}
    ~IconMenuItem() override { delete fIcon; }

    void GetContentSize(float *width, float *height) override {
        BMenuItem::GetContentSize(width, height);
        if (fIcon) {
            *width += 20;
            if (*height < 18) *height = 18;
        }
    }

    void DrawContent() override {
        BMenu *menu = Menu();
        BPoint loc = ContentLocation();
        if (fIcon && menu) {
            drawing_mode prev = menu->DrawingMode();
            menu->SetDrawingMode(B_OP_ALPHA);
            menu->DrawBitmap(fIcon, fIcon->Bounds(),
                             BRect(loc.x, loc.y + 1, loc.x + 15, loc.y + 15));
            menu->SetDrawingMode(prev);
            menu->MovePenTo(BPoint(loc.x + 20, loc.y));
        }
        BMenuItem::DrawContent();
    }

private:
    BBitmap *fIcon;
};

static BBitmap *MakeActionIcon(int kind) {
    if (kind == 10) {
        BBitmap *raw = LoadAppIconBitmap();
        if (raw) return raw;
    }
    BBitmap *bmp = new BBitmap(BRect(0, 0, 15, 15), B_RGBA32, true);
    BView *v = new BView(bmp->Bounds(), "ico", B_FOLLOW_NONE, 0);
    bmp->Lock();
    bmp->AddChild(v);
    v->SetDrawingMode(B_OP_COPY);
    v->SetHighColor(0, 0, 0, 0);
    v->FillRect(bmp->Bounds());
    v->SetDrawingMode(B_OP_OVER);

    switch (kind) {
        case 0: // New Game - zielony plus
            v->SetHighColor(30, 165, 55, 255);
            v->FillRect(BRect(6, 2, 9, 13));
            v->FillRect(BRect(2, 6, 13, 9));
            break;
        case 1: // Save - dyskietka
            v->SetHighColor(45, 95, 195, 255);
            v->FillRect(BRect(2, 2, 13, 13));
            v->SetHighColor(235, 235, 235, 255);
            v->FillRect(BRect(4, 2, 11, 6));
            v->FillRect(BRect(4, 9, 11, 13));
            break;
        case 2: // Load - folder
            v->SetHighColor(215, 165, 45, 255);
            v->FillRect(BRect(1, 3, 6, 5));
            v->FillRect(BRect(1, 5, 14, 13));
            break;
        case 3: // Goto Level - strzałka w prawo
            v->SetHighColor(45, 130, 210, 255);
            v->FillRect(BRect(2, 6, 9, 9));
            v->FillTriangle(BPoint(8, 3), BPoint(14, 7), BPoint(8, 12));
            break;
        case 4: // Level Editor - ołówek
            v->SetHighColor(225, 155, 35, 255);
            v->SetPenSize(3);
            v->StrokeLine(BPoint(3, 12), BPoint(11, 4));
            v->SetPenSize(1);
            v->SetHighColor(220, 80, 90, 255);
            v->FillRect(BRect(11, 2, 13, 4));
            v->SetHighColor(60, 60, 60, 255);
            v->FillRect(BRect(2, 12, 3, 13));
            break;
        case 5: // Suicide - czerwony X
            v->SetHighColor(205, 40, 40, 255);
            v->SetPenSize(2);
            v->StrokeLine(BPoint(3, 3), BPoint(12, 12));
            v->StrokeLine(BPoint(12, 3), BPoint(3, 12));
            v->SetPenSize(1);
            break;
        case 6: // HighScores - złoty puchar
            v->SetHighColor(225, 180, 25, 255);
            v->FillRect(BRect(4, 2, 11, 7));
            v->FillRect(BRect(6, 8, 9, 11));
            v->FillRect(BRect(4, 12, 11, 13));
            break;
        case 7: // Pause - dwie pionowe belki
            v->SetHighColor(55, 105, 190, 255);
            v->FillRect(BRect(3, 2, 6, 13));
            v->FillRect(BRect(9, 2, 12, 13));
            break;
        case 8: // Exit - drzwi wyjściowe
            v->SetHighColor(175, 55, 45, 255);
            v->StrokeRect(BRect(2, 2, 10, 13));
            v->SetPenSize(2);
            v->StrokeLine(BPoint(7, 8), BPoint(13, 8));
            v->SetPenSize(1);
            break;
        case 9: // Help - znak zapytania
            v->SetHighColor(40, 135, 195, 255);
            v->FillEllipse(BRect(1, 1, 14, 14));
            v->SetHighColor(255, 255, 255, 255);
            v->DrawString("?", BPoint(5, 12));
            break;
        case 11: // Sound - głośnik
            v->SetHighColor(60, 175, 95, 255);
            v->FillRect(BRect(2, 6, 5, 9));
            v->FillTriangle(BPoint(5, 6), BPoint(9, 2), BPoint(9, 13));
            v->StrokeLine(BPoint(11, 5), BPoint(13, 8));
            v->StrokeLine(BPoint(13, 8), BPoint(11, 11));
            break;
        case 12: // Game Speed - zegar / prędkość
            v->SetHighColor(230, 150, 40, 255);
            v->StrokeEllipse(BRect(2, 2, 13, 13));
            v->StrokeLine(BPoint(8, 8), BPoint(11, 5));
            v->StrokeLine(BPoint(8, 8), BPoint(8, 4));
            break;
        case 13: // Window Scale - powiększenie
            v->SetHighColor(80, 165, 225, 255);
            v->StrokeRect(BRect(2, 2, 13, 13));
            v->StrokeRect(BRect(5, 5, 13, 13));
            break;
        case 14: // Level Pack - stos warstw
            v->SetHighColor(215, 165, 50, 255);
            v->FillRect(BRect(2, 3, 13, 5));
            v->FillRect(BRect(2, 7, 13, 9));
            v->FillRect(BRect(2, 11, 13, 13));
            break;
        case 15: // Pakiet .bin
            v->SetHighColor(185, 145, 65, 255);
            v->FillRect(BRect(2, 3, 13, 12));
            v->SetHighColor(240, 220, 165, 255);
            v->FillRect(BRect(4, 6, 11, 7));
            break;
        case 16: // Krok prędkości
            v->SetHighColor(225, 165, 45, 255);
            v->FillTriangle(BPoint(4, 3), BPoint(12, 8), BPoint(4, 13));
            break;
        case 17: // Skala okna
            v->SetHighColor(95, 175, 230, 255);
            v->StrokeRect(BRect(2, 3, 13, 12));
            v->FillRect(BRect(5, 6, 10, 9));
            break;
        case 18: // Tryb AI
            v->SetHighColor(120, 195, 90, 255);
            v->FillRect(BRect(4, 4, 11, 11));
            v->StrokeLine(BPoint(2, 6), BPoint(4, 6));
            v->StrokeLine(BPoint(2, 9), BPoint(4, 9));
            v->StrokeLine(BPoint(11, 6), BPoint(13, 6));
            v->StrokeLine(BPoint(11, 9), BPoint(13, 9));
            break;
        default:
            break;
    }
    v->Sync();
    bmp->RemoveChild(v);
    bmp->Unlock();
    delete v;
    return bmp;
}


class IconSubMenuItem : public BMenuItem {
public:
    IconSubMenuItem(BMenu *submenu, BBitmap *icon)
        : BMenuItem(submenu), fIcon(icon) {}
    ~IconSubMenuItem() override { delete fIcon; }

    void GetContentSize(float *width, float *height) override {
        BMenuItem::GetContentSize(width, height);
        if (fIcon) {
            *width += 20;
            if (*height < 18) *height = 18;
        }
    }

    void DrawContent() override {
        BMenu *menu = Menu();
        BPoint loc = ContentLocation();
        if (fIcon && menu) {
            drawing_mode prev = menu->DrawingMode();
            menu->SetDrawingMode(B_OP_ALPHA);
            menu->DrawBitmap(fIcon, fIcon->Bounds(),
                             BRect(loc.x, loc.y + 1, loc.x + 15, loc.y + 15));
            menu->SetDrawingMode(prev);
            menu->MovePenTo(BPoint(loc.x + 20, loc.y));
        }
        BMenuItem::DrawContent();
    }

private:
    BBitmap *fIcon;
};

class GameView : public BView {
public:
    GameState *gs;
    int scale;
    BBitmap *tinted[NUM_TILES][TINT_COUNT];
    BBitmap *buffer;
    BView *bufView;

    GameView(BRect frame, GameState *state)
        : BView(frame, "game_view", B_FOLLOW_NONE, B_WILL_DRAW),
          /* bez czyszczenia tła przed Draw() */
          gs(state), scale(SCALE), buffer(nullptr), bufView(nullptr) {
        std::memset(tinted, 0, sizeof(tinted));
        static const uint8 kRGB[TINT_COUNT][3] = {
            {255, 0, 0}, {255, 255, 255}, {255, 255, 0},
            {255, 165, 0}, {0, 255, 0}, {0, 255, 255}, {40, 110, 255}
        };
        for (int i = 0; i < NUM_TILES; i++) {
            char rel[64];
            std::snprintf(rel, sizeof(rel), "tiles/tile_%02d.bmp", i);
            BBitmap *raw = BTranslationUtils::GetBitmap(get_asset_path(rel));
            if (!raw) continue;
            for (int c = 0; c < TINT_COUNT; c++)
                tinted[i][c] = MakeTintedBitmap(raw, kRGB[c][0], kRGB[c][1], kRGB[c][2]);
            delete raw;
        }
        SetViewColor(B_TRANSPARENT_COLOR);
        SetLowColor(B_TRANSPARENT_COLOR);
        RebuildBuffer();
    }

    ~GameView() override {
        for (int i = 0; i < NUM_TILES; i++)
            for (int c = 0; c < TINT_COUNT; c++)
                delete tinted[i][c];
        delete buffer;
    }

    void RebuildBuffer() {
        delete buffer;
        float w = MAP_W * TILE_W * scale;
        float h = MAP_H * TILE_H * scale + HUD_H;
        ResizeTo(w - 1, h - 1);
        buffer = new BBitmap(BRect(0, 0, w - 1, h - 1), B_RGB32, true);
        bufView = new BView(buffer->Bounds(), "buf_view", B_FOLLOW_NONE, 0);
        buffer->Lock();
        buffer->AddChild(bufView);
        buffer->Unlock();
    }

    void DrawTile(int idx, int tint, float x, float y, float tw, float th) {
        if (idx < 0 || idx >= NUM_TILES || !tinted[idx][tint]) return;
        bufView->DrawBitmap(tinted[idx][tint], tinted[idx][tint]->Bounds(),
                            BRect(x, y, x + tw - 1, y + th - 1));
    }

    void Draw(BRect) override {
        if (!buffer) return;
        int tw = TILE_W * scale, th = TILE_H * scale;
        int boardW = MAP_W * tw, boardH = MAP_H * th;

        buffer->Lock();
        bufView->SetDrawingMode(B_OP_COPY);
        bufView->SetHighColor(0, 0, 0);
        bufView->FillRect(BRect(0, 0, boardW - 1, boardH - 1));

        bufView->SetDrawingMode(B_OP_ALPHA);
        for (int x = 0; x < MAP_W; x++) {
            for (int y = 0; y < MAP_H; y++) {
                uint8 t = gs->map[x][y];
                int idx = -1, tint = TINT_WHITE;
                if (t == TILE_BRICK || t == TILE_TRAP_BRICK || t == TILE_SOLID) {
                    idx = (t == TILE_SOLID) ? 1 : 0; tint = TINT_RED;
                } else if (t == TILE_LADDER || t == TILE_ROPE) {
                    idx = (t == TILE_LADDER) ? 2 : 3;
                } else if (t == TILE_GOLD) {
                    idx = 4; tint = TINT_YELLOW;
                }
                if (idx >= 0) DrawTile(idx, tint, x * tw, y * th, tw, th);
            }
        }

        for (int i = 0; i < MAX_HOLES; i++) {
            if (gs->holes[i].active && gs->holes[i].timer < 24) {
                int st = 31 - (gs->holes[i].timer / 4);
                if (st >= 26 && st <= 31)
                    DrawTile(st, TINT_RED, gs->holes[i].x * tw, gs->holes[i].y * th, tw, th);
            }
        }

        if (gs->player.dig_timer > 0) {
            int tx = gs->player.x + (gs->player.dig_dir == DIR_DIG_LEFT ? -1 : 1);
            int ty = gs->player.y;
            int sm = 32 + (gs->player.dig_timer * 3) / 9;
            DrawTile(sm, (gs->player.dig_timer > 4) ? TINT_YELLOW : TINT_ORANGE, tx * tw, ty * th, tw, th);
            int ds = 26 + (gs->player.dig_timer * 6) / 9;
            if (ds <= 31) DrawTile(ds, TINT_RED, tx * tw, (ty + 1) * th, tw, th);
        }

        BPoint ppos = GetEntityPos(&gs->player, scale);
        DrawTile(GetEntityTile(gs, &gs->player, -1), TINT_GREEN, ppos.x, ppos.y, tw, th);

        for (int i = 0; i < gs->enemy_count; i++) {
            Entity *e = &gs->enemies[i];
            if (!e->active) continue;
            BPoint epos = GetEntityPos(e, scale);
            DrawTile(GetEntityTile(gs, e, i), e->has_gold ? TINT_BLUE : TINT_CYAN, epos.x, epos.y, tw, th);
        }

        bufView->SetDrawingMode(B_OP_COPY);
        bufView->SetHighUIColor(B_PANEL_BACKGROUND_COLOR);
        bufView->FillRect(BRect(0, boardH, boardW - 1, boardH + HUD_H - 1));
        bufView->SetHighUIColor(B_SHADOW_COLOR);
        bufView->StrokeLine(BPoint(0, boardH), BPoint(boardW - 1, boardH));
        bufView->SetHighUIColor(B_SHINE_COLOR);
        bufView->StrokeLine(BPoint(0, boardH + 1), BPoint(boardW - 1, boardH + 1));
        bufView->SetHighUIColor(B_PANEL_TEXT_COLOR);
        bufView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
        BFont mono(be_fixed_font);
        mono.SetSize(12);
        mono.SetFace(B_BOLD_FACE);
        bufView->SetFont(&mono);
        char hud[128];
        std::snprintf(hud, sizeof(hud), "Level: %03d      Men: %03d      Score: %07d",
                      gs->level, gs->lives, gs->score);
        bufView->DrawString(hud, BPoint(20, boardH + 19));

        bufView->Sync();
        buffer->Unlock();
        SetDrawingMode(B_OP_COPY);
        DrawBitmapAsync(buffer, BPoint(0, 0));
        Flush();
    }
};

class GameWindow : public BWindow {
public:
    GameState gs;
    BMenuBar *menuBar;
    BMenu *packMenu;
    BMenuItem *pauseItem, *soundItem;
    GameView *gameView;
    BMessageRunner *runner;
    BFilePanel *openPanel;
    int speedMs, pendingInput;
    bool paused, heldLeft, heldRight, heldUp, heldDown;
    BString activePackPath;
    HighScoreEntry highScores[10];

    GameWindow()
        : BWindow(BRect(80, 60, 80 + MAP_W * TILE_W * SCALE, 60 + MAP_H * TILE_H * SCALE + HUD_H + 24),
                  "BeLodeRunner", B_TITLED_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE),
          runner(nullptr), openPanel(nullptr), speedMs(55),
          pendingInput(DIR_NONE), paused(false),
          heldLeft(false), heldRight(false), heldUp(false), heldDown(false) {
        std::memset(&gs, 0, sizeof(gs));
        gs.lives = 5;
        int initScale = SCALE, initAi = 1;
        LoadOptions(initScale, initAi);
        LoadHighScores();
        load_progress(&gs);
        if (!load_level(&gs, gs.level)) {
            gs.level = 1;
            gs.score = 0;
            load_level(&gs, 1);
        }
        float menuH = 22;
        gameView = new GameView(BRect(0, menuH, 10, menuH + 10), &gs);
        if (initScale != SCALE) {
            gameView->scale = initScale;
            gameView->RebuildBuffer();
        }
        BuildMenus();
        menuH = menuBar->Bounds().Height() + 1;
        gameView->MoveTo(0, menuH);
        AddChild(gameView);
        ResizeTo(gameView->Bounds().Width(), menuH + gameView->Bounds().Height());
        StartTimer(speedMs);
    }

    ~GameWindow() override { delete runner; delete openPanel; }

    void StartTimer(int ms) {
        speedMs = ms;
        delete runner;
        runner = new BMessageRunner(BMessenger(this), new BMessage(MSG_TICK), (bigtime_t)ms * 1000);
    }


    void LoadOptions(int &initScale, int &initAi) {
        initScale = SCALE;
        initAi = 1;
        g_soundEnabled = true;
        speedMs = 55;

        char path[640];
        std::snprintf(path, sizeof(path), "%s/options.cfg", get_user_data_dir());
        FILE *f = std::fopen(path, "r");
        if (!f) {
            set_ai_mode(initAi);
            return;
        }
        char line[128];
        while (std::fgets(line, sizeof(line), f)) {
            int val = 0;
            if (std::sscanf(line, "sound=%d", &val) == 1)
                g_soundEnabled = (val != 0);
            else if (std::sscanf(line, "speed=%d", &val) == 1 && val >= 10 && val <= 200)
                speedMs = val;
            else if (std::sscanf(line, "scale=%d", &val) == 1 && val >= 2 && val <= 4)
                initScale = val;
            else if (std::sscanf(line, "ai_modern=%d", &val) == 1)
                initAi = (val != 0) ? 1 : 0;
        }
        std::fclose(f);
        set_ai_mode(initAi);
    }

    void SaveOptions() {
        char path[640];
        std::snprintf(path, sizeof(path), "%s/options.cfg", get_user_data_dir());
        FILE *f = std::fopen(path, "w");
        if (!f) return;
        std::fprintf(f, "sound=%d\nspeed=%d\nscale=%d\nai_modern=%d\n",
                     g_soundEnabled ? 1 : 0, speedMs,
                     gameView ? gameView->scale : SCALE, get_ai_mode());
        std::fclose(f);
    }

    void BuildMenus() {
        menuBar = new BMenuBar(BRect(0, 0, Bounds().Width(), 1), "menu_bar");
        BMenu *gameMenu = new BMenu("Game");
        gameMenu->AddItem(new IconMenuItem("New Game", new BMessage(MSG_NEW_GAME), MakeActionIcon(0)));
        gameMenu->AddItem(new IconMenuItem("Save Progress", new BMessage(MSG_SAVE), MakeActionIcon(1)));
        gameMenu->AddItem(new IconMenuItem("Load Progress", new BMessage(MSG_LOAD), MakeActionIcon(2)));
        gameMenu->AddItem(new IconMenuItem("Goto Level...", new BMessage(MSG_GOTO_DLG), MakeActionIcon(3)));
        packMenu = new BMenu("Level Pack");
        RebuildPackMenu();
        gameMenu->AddItem(new IconSubMenuItem(packMenu, MakeActionIcon(14)));
        gameMenu->AddItem(new IconMenuItem("Level Editor...", new BMessage(MSG_EDITOR), MakeActionIcon(4)));
        gameMenu->AddItem(new IconMenuItem("Suicide", new BMessage(MSG_SUICIDE), MakeActionIcon(5), 'S'));
        gameMenu->AddSeparatorItem();
        gameMenu->AddItem(new IconMenuItem("HighScores", new BMessage(MSG_HIGHSCORES), MakeActionIcon(6)));
        pauseItem = new IconMenuItem("Pause", new BMessage(MSG_PAUSE), MakeActionIcon(7), 'P');
        gameMenu->AddItem(pauseItem);
        gameMenu->AddSeparatorItem();
        gameMenu->AddItem(new IconMenuItem("Exit", new BMessage(B_QUIT_REQUESTED), MakeActionIcon(8)));
        menuBar->AddItem(gameMenu);

        BMenu *optMenu = new BMenu("Options");
        soundItem = new IconMenuItem("Sound", new BMessage(MSG_SOUND), MakeActionIcon(11));
        soundItem->SetMarked(g_soundEnabled);
        optMenu->AddItem(soundItem);

        BMenu *spdMenu = new BMenu("Game Speed");
        spdMenu->SetRadioMode(true);
        struct { const char *name; int ms; } speeds[4] = {
            {"Slow", 72}, {"Normal", 55}, {"Fast", 46}, {"Warp", 32}
        };
        for (int i = 0; i < 4; i++) {
            BMessage *m = new BMessage(MSG_SPEED);
            m->AddInt32("ms", speeds[i].ms);
            BMenuItem *it = new IconMenuItem(speeds[i].name, m, MakeActionIcon(16));
            if (speeds[i].ms == speedMs) it->SetMarked(true);
            spdMenu->AddItem(it);
        }
        optMenu->AddItem(new IconSubMenuItem(spdMenu, MakeActionIcon(12)));

        BMenu *sclMenu = new BMenu("Window Scale");
        sclMenu->SetRadioMode(true);
        struct { const char *name; int sc; } scales[3] = {
            {"1:1", 2}, {"3:2", 3}, {"2:1", 4}
        };
        for (int i = 0; i < 3; i++) {
            BMessage *m = new BMessage(MSG_SCALE);
            m->AddInt32("scale", scales[i].sc);
            BMenuItem *it = new IconMenuItem(scales[i].name, m, MakeActionIcon(17));
            if (scales[i].sc == (gameView ? gameView->scale : SCALE)) it->SetMarked(true);
            sclMenu->AddItem(it);
        }
        optMenu->AddItem(new IconSubMenuItem(sclMenu, MakeActionIcon(13)));
        BMenu *aiMenu = new BMenu("Guard AI");
        aiMenu->SetRadioMode(true);
        struct { const char *name; int modern; } aiModes[2] = {
            {"Classic", 0}, {"Modern", 1}
        };
        for (int i = 0; i < 2; i++) {
            BMessage *m = new BMessage(MSG_AI_MODE);
            m->AddInt32("modern", aiModes[i].modern);
            BMenuItem *it = new IconMenuItem(aiModes[i].name, m, MakeActionIcon(18));
            if (aiModes[i].modern == get_ai_mode()) it->SetMarked(true);
            aiMenu->AddItem(it);
        }
        optMenu->AddItem(new IconSubMenuItem(aiMenu, MakeActionIcon(18)));
        menuBar->AddItem(optMenu);

        BMenu *helpMenu = new BMenu("Help");
        helpMenu->AddItem(new IconMenuItem("Help...", new BMessage(MSG_HELP), MakeActionIcon(9)));
        helpMenu->AddItem(new IconMenuItem("About...", new BMessage(MSG_ABOUT), MakeActionIcon(10)));
        menuBar->AddItem(helpMenu);
        AddChild(menuBar);
    }

    void ScanBinDir(const char *dirPath, bool isUser,
                    std::vector<BString> &names,
                    std::vector<BString> &paths,
                    std::vector<bool> &overrides) {
        BDirectory dir(dirPath);
        if (dir.InitCheck() != B_OK) return;
        BEntry entry;
        while (dir.GetNextEntry(&entry) == B_OK) {
            if (!entry.IsFile()) continue;
            BPath p;
            if (entry.GetPath(&p) != B_OK) continue;
            BString leaf(p.Leaf());
            if (!leaf.IEndsWith(".bin")) continue;
            bool found = false;
            for (size_t i = 0; i < names.size(); i++) {
                if (names[i] == leaf) {
                    paths[i] = p.Path();
                    overrides[i] = isUser;
                    found = true;
                    break;
                }
            }
            if (!found) {
                names.push_back(leaf);
                paths.push_back(BString(p.Path()));
                overrides.push_back(isUser);
            }
        }
    }

    void RebuildPackMenu() {
        while (packMenu->CountItems() > 0)
            delete packMenu->RemoveItem((int32)0);
        std::vector<BString> names, paths;
        std::vector<bool> overrides;
        ScanBinDir(get_asset_path("levels"), false, names, paths, overrides);
        ScanBinDir(get_user_data_dir(), true, names, paths, overrides);
        for (size_t i = 0; i < names.size(); i++) {
            BString label(names[i]);
            if (names[i] == "levels.bin")
                label << (overrides[i] ? " (Default - User Override)" : " (Default)");
            else if (overrides[i])
                label << " (User)";
            BMessage *m = new BMessage(MSG_PACK_SELECT);
            m->AddString("name", names[i]);
            m->AddString("path", paths[i]);
            BMenuItem *it = new IconMenuItem(label.String(), m, MakeActionIcon(15));
            it->SetMarked((names[i] == "levels.bin" && activePackPath.Length() == 0) ||
                          (activePackPath == paths[i]));
            packMenu->AddItem(it);
        }
        packMenu->AddSeparatorItem();
        packMenu->AddItem(new IconMenuItem("Browse .bin File...", new BMessage(MSG_PACK_BROWSE), MakeActionIcon(2)));
    }

    void MenusBeginning() override { RebuildPackMenu(); BWindow::MenusBeginning(); }

    void LoadHighScores() {
        std::memset(highScores, 0, sizeof(highScores));
        char path[640];
        std::snprintf(path, sizeof(path), "%s/highscores.dat", get_user_data_dir());
        FILE *f = std::fopen(path, "rb");
        if (f && std::fread(highScores, sizeof(HighScoreEntry), 10, f) == 10) {
            std::fclose(f);
            for (int i = 0; i < 10; i++)
                highScores[i].name[sizeof(highScores[i].name) - 1] = '\0';
            return;
        }
        if (f) std::fclose(f);
        const int defLevels[10] = {10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
        const int defScores[10] = {10000, 5000, 3000, 2000, 1000, 500, 300, 200, 100, 50};
        for (int i = 0; i < 10; i++) {
            std::snprintf(highScores[i].name, sizeof(highScores[i].name), "LR%d", i + 1);
            highScores[i].level = defLevels[i];
            highScores[i].score = defScores[i];
        }
        SaveHighScores();
    }

    void SaveHighScores() {
        char path[640];
        std::snprintf(path, sizeof(path), "%s/highscores.dat", get_user_data_dir());
        FILE *f = std::fopen(path, "wb");
        if (!f) return;
        std::fwrite(highScores, sizeof(HighScoreEntry), 10, f);
        std::fclose(f);
    }

    void ShowHighScoresAlert() {
        BString body;
        for (int i = 0; i < 10; i++) {
            char line[96];
            std::snprintf(line, sizeof(line), "%2d. %-12s  Lvl %03d   %06d\n",
                          i + 1, highScores[i].name, highScores[i].level, highScores[i].score);
            body << line;
        }
        (new BAlert("Hall Of Fame", body.String(), "OK"))->Go(nullptr);
    }

    void DispatchMessage(BMessage *msg, BHandler *handler) override {
        if (msg->what == B_KEY_DOWN || msg->what == B_KEY_UP) {
            int32 repeat = 0;
            msg->FindInt32("be:key_repeat", &repeat);
            const char *bytes = nullptr;
            if (msg->FindString("bytes", &bytes) == B_OK && bytes && bytes[0] != '\0') {
                uint8 ch = (uint8)bytes[0];
                bool down = (msg->what == B_KEY_DOWN);
                if (ch == B_LEFT_ARROW) { heldLeft = down; if (down && repeat == 0) pendingInput = DIR_LEFT; return; }
                if (ch == B_RIGHT_ARROW) { heldRight = down; if (down && repeat == 0) pendingInput = DIR_RIGHT; return; }
                if (ch == B_UP_ARROW) { heldUp = down; if (down && repeat == 0) pendingInput = DIR_UP; return; }
                if (ch == B_DOWN_ARROW) { heldDown = down; if (down && repeat == 0) pendingInput = DIR_DOWN; return; }
                if (down && repeat == 0) {
                    if (ch == B_ESCAPE) { PostMessage(B_QUIT_REQUESTED); return; }
                    if (ch == 'z' || ch == 'Z') { pendingInput = DIR_DIG_LEFT; return; }
                    if (ch == 'x' || ch == 'X') { pendingInput = DIR_DIG_RIGHT; return; }
                    if (ch == 'p' || ch == 'P') { PostMessage(MSG_PAUSE); return; }
                    if (ch == 's' || ch == 'S') { PostMessage(MSG_SUICIDE); return; }
                    if (ch == 'r' || ch == 'R') { PostMessage(MSG_NEW_GAME); return; }
                }
            }
        }
        BWindow::DispatchMessage(msg, handler);
    }

    void MessageReceived(BMessage *msg) override {
        switch (msg->what) {
            case MSG_TICK: {
                if (paused) return;
                if (pendingInput == DIR_NONE) {
                    if (heldLeft) pendingInput = DIR_LEFT;
                    else if (heldRight) pendingInput = DIR_RIGHT;
                    else if (heldUp) pendingInput = DIR_UP;
                    else if (heldDown) pendingInput = DIR_DOWN;
                }
                int prevScore = gs.score, prevLevel = gs.level, prevLives = gs.lives;
                bool isDig = (pendingInput == DIR_DIG_LEFT || pendingInput == DIR_DIG_RIGHT);
                bool busy = (gs.player.dir != DIR_NONE);
                update_game(&gs, pendingInput);
                if (!(isDig && busy)) pendingInput = DIR_NONE;
                if (prevLives == 1 && gs.lives == 5 && gs.score == 0 && prevScore > highScores[9].score) {
                    paused = true;
                    pauseItem->SetMarked(true);
                    heldLeft = heldRight = heldUp = heldDown = false;
                    pendingInput = DIR_NONE;
                    BRect f = Frame();
                    (new PromptWindow(BRect(f.left + 80, f.top + 80, f.left + 360, f.top + 168),
                                      "New High Score!", "Name:", "Player",
                                      BMessenger(this), MSG_HS_SUBMIT, prevScore, prevLevel))->Show();
                }
                gameView->Invalidate();
                break;
            }

            case MSG_EDITOR: {
                paused = true;
                pauseItem->SetMarked(true);
                heldLeft = heldRight = heldUp = heldDown = false;
                pendingInput = DIR_NONE;
                BRect f = Frame();
                OpenHaikuLevelEditor(BPoint(f.left + 20, f.top + 20), gs.level,
                                     activePackPath.String(), BMessenger(this));
                break;
            }
            case 'edpl': {
                const char *nm = nullptr, *pth = nullptr;
                int32 lv = 1;
                if (msg->FindString("name", &nm) == B_OK &&
                    msg->FindString("path", &pth) == B_OK &&
                    msg->FindInt32("level", &lv) == B_OK) {
                    if (std::strcmp(nm, "levels.bin") == 0) {
                        activePackPath = "";
                        set_custom_levels_file(nullptr);
                    } else {
                        activePackPath = pth;
                        set_custom_levels_file(pth);
                    }
                    gs.level = lv;
                    load_level(&gs, gs.level);
                    gameView->Invalidate();
                }
                break;
            }
            case MSG_NEW_GAME:
                gs.level = 1; gs.score = 0; gs.lives = 5;
                save_progress(&gs); load_level(&gs, 1); gameView->Invalidate();
                break;
            case MSG_SAVE:
                save_progress(&gs);
                (new BAlert("Save", "Game progress saved!", "OK"))->Go(nullptr);
                break;
            case MSG_LOAD:
                load_progress(&gs); load_level(&gs, gs.level); gameView->Invalidate();
                break;
            case MSG_GOTO_DLG: {
                char initLvl[16];
                std::snprintf(initLvl, sizeof(initLvl), "%d", gs.level);
                BRect f = Frame();
                (new PromptWindow(BRect(f.left + 80, f.top + 80, f.left + 360, f.top + 168),
                                  "Go To Level...", "Level:", initLvl,
                                  BMessenger(this), MSG_GOTO_APPLY))->Show();
                break;
            }
            case MSG_GOTO_APPLY: {
                const char *txt = nullptr;
                if (msg->FindString("text", &txt) == B_OK && txt) {
                    int lvl = std::atoi(txt);
                    if (lvl >= 1 && lvl <= 999 && load_level(&gs, lvl)) {
                        gs.level = lvl; gameView->Invalidate();
                    }
                }
                break;
            }
            case MSG_PACK_SELECT: {
                const char *name = nullptr, *path = nullptr;
                if (msg->FindString("name", &name) == B_OK && msg->FindString("path", &path) == B_OK) {
                    if (std::strcmp(name, "levels.bin") == 0) {
                        activePackPath = ""; set_custom_levels_file(nullptr);
                    } else {
                        activePackPath = path; set_custom_levels_file(path);
                    }
                    gs.level = 1; load_level(&gs, 1); gameView->Invalidate();
                }
                break;
            }
            case MSG_PACK_BROWSE:
                if (!openPanel)
                    openPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this), nullptr,
                                               B_FILE_NODE, false, new BMessage(MSG_PACK_CHOSEN));
                openPanel->Show();
                break;
            case MSG_PACK_CHOSEN: {
                entry_ref ref;
                if (msg->FindRef("refs", &ref) == B_OK) {
                    BPath p(&ref);
                    if (p.InitCheck() == B_OK) {
                        activePackPath = p.Path(); set_custom_levels_file(p.Path());
                        gs.level = 1; load_level(&gs, 1); gameView->Invalidate();
                    }
                }
                break;
            }
            case MSG_SUICIDE:
                gs.lives--; play_sfx(SFX_DEAD);
                if (gs.lives <= 0) { gs.lives = 5; gs.score = 0; gs.level = 1; save_progress(&gs); }
                load_level(&gs, gs.level); gameView->Invalidate();
                break;
            case MSG_HIGHSCORES:
                ShowHighScoresAlert();
                break;
            case MSG_HS_SUBMIT: {
                const char *name = "Player";
                msg->FindString("text", &name);
                int32 sc = 0, lv = 1;
                msg->FindInt32("score", &sc); msg->FindInt32("level", &lv);
                HighScoreEntry entry = {};
                std::snprintf(entry.name, sizeof(entry.name), "%s", (name && name[0]) ? name : "Player");
                entry.score = sc; entry.level = lv;
                for (int i = 0; i < 10; i++) {
                    if (entry.score > highScores[i].score) {
                        for (int j = 9; j > i; j--) highScores[j] = highScores[j - 1];
                        highScores[i] = entry;
                        break;
                    }
                }
                SaveHighScores();
                paused = false; pauseItem->SetMarked(false);
                ShowHighScoresAlert();
                break;
            }
            case MSG_PAUSE:
                paused = !paused; pauseItem->SetMarked(paused);
                break;
            case MSG_SOUND:
                g_soundEnabled = !g_soundEnabled; soundItem->SetMarked(g_soundEnabled);
                SaveOptions();
                break;
            case MSG_AI_MODE: {
                int32 modern = 1;
                if (msg->FindInt32("modern", &modern) == B_OK) {
                    set_ai_mode(modern);
                    SaveOptions();
                }
                break;
            }
            case MSG_SPEED: {
                int32 ms = 55;
                if (msg->FindInt32("ms", &ms) == B_OK) { StartTimer(ms); SaveOptions(); }
                break;
            }
            case MSG_SCALE: {
                int32 sc = 3;
                if (msg->FindInt32("scale", &sc) == B_OK) {
                    gameView->scale = sc; gameView->RebuildBuffer();
                    float menuH = menuBar->Bounds().Height() + 1;
                    ResizeTo(gameView->Bounds().Width(), menuH + gameView->Bounds().Height());
                    gameView->Invalidate();
                    SaveOptions();
                }
                break;
            }
            case MSG_HELP:
                (new BAlert("Help",
                            "Arrows: Move / Climb\nZ / X: Dig Left / Right\nS: Suicide\nR: Reset Game\nP: Pause\nEsc: Exit",
                            "OK"))->Go(nullptr);
                break;
            case MSG_ABOUT: {
                BRect f = Frame();
                (new AboutWindow(BPoint(f.left + 60, f.top + 60)))->Show();
                break;
            }
            default:
                BWindow::MessageReceived(msg);
                break;
        }
    }

    bool QuitRequested() override {
        be_app->PostMessage(B_QUIT_REQUESTED);
        return true;
    }
};

class LodeRunnerApp : public BApplication {
public:
    LodeRunnerApp() : BApplication(APP_SIG) {
        std::srand((unsigned int)std::time(nullptr));
        for (int i = 0; i < NUM_SOUNDS; i++) {
            g_sounds[i] = LoadWavToRam(get_asset_path(SOUND_FILES[i]));
        }
        (new GameWindow())->Show();
    }
    ~LodeRunnerApp() override {
        for (int i = 0; i < NUM_SOUNDS; i++) { delete g_sounds[i]; g_sounds[i] = nullptr; }
    }
};

int main() {
    LodeRunnerApp app;
    app.Run();
    return 0;
}
