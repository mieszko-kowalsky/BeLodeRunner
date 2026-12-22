#include "game.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <Directory.h>
#include <Entry.h>
#include <FilePanel.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Size.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <TranslationUtils.h>
#include <View.h>
#include <Window.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <vector>

static BBitmap *EdTint(const BBitmap *src, uint8 r, uint8 g, uint8 b) {
    if (!src) return nullptr;
    BRect bounds = src->Bounds();
    int w = bounds.IntegerWidth() + 1;
    int h = bounds.IntegerHeight() + 1;

    BBitmap *src32 = new BBitmap(bounds, B_RGBA32, true);
    BView *cv = new BView(bounds, "cv", B_FOLLOW_NONE, 0);
    src32->Lock();
    src32->AddChild(cv);
    cv->SetHighColor(0, 0, 0, 255);
    cv->FillRect(bounds);
    cv->DrawBitmap(src, BPoint(0, 0));
    cv->Sync();
    src32->RemoveChild(cv);
    src32->Unlock();
    delete cv;

    BBitmap *dst = new BBitmap(bounds, B_RGBA32);
    const uint8 *sb = (const uint8 *)src32->Bits();
    int32 sbpr = src32->BytesPerRow();
    uint8 *db = (uint8 *)dst->Bits();
    int32 dbpr = dst->BytesPerRow();
    for (int y = 0; y < h; y++) {
        const uint8 *sr = sb + y * sbpr;
        uint8 *dr = db + y * dbpr;
        for (int x = 0; x < w; x++) {
            if (sr[x * 4 + 2] > 10 || sr[x * 4 + 1] > 10 || sr[x * 4] > 10) {
                dr[x * 4 + 0] = b;
                dr[x * 4 + 1] = g;
                dr[x * 4 + 2] = r;
                dr[x * 4 + 3] = 255;
            } else {
                dr[x * 4 + 0] = dr[x * 4 + 1] = dr[x * 4 + 2] = dr[x * 4 + 3] = 0;
            }
        }
    }
    delete src32;
    return dst;
}

static bool FileExists(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool CopyFileBin(const char *srcPath, const char *dstPath) {
    FILE *in = std::fopen(srcPath, "rb");
    if (!in) return false;
    FILE *out = std::fopen(dstPath, "wb");
    if (!out) { std::fclose(in); return false; }
    uint8 buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0)
        std::fwrite(buf, 1, n, out);
    std::fclose(in);
    std::fclose(out);
    return true;
}

class EdCanvas : public BView {
public:
    uint8 grid[MAP_W][MAP_H];
    uint8 currentTile;
    BBitmap *cache[7];
    BBitmap *cacheLadder, *cacheRope, *cacheGold;
    BBitmap *buf;
    BView *bview;

    static BBitmap *LoadTinted(int idx, uint8 r, uint8 g, uint8 b) {
        char rel[64];
        std::snprintf(rel, sizeof(rel), "tiles/tile_%02d.bmp", idx);
        BBitmap *raw = BTranslationUtils::GetBitmap(get_asset_path(rel));
        if (!raw) return nullptr;
        BBitmap *out = EdTint(raw, r, g, b);
        delete raw;
        return out;
    }

    EdCanvas(BRect r)
        : BView(r, "ed_canvas", B_FOLLOW_NONE, B_WILL_DRAW),
          currentTile(TILE_BRICK), buf(nullptr), bview(nullptr) {
        SetViewColor(B_TRANSPARENT_COLOR);
        std::memset(grid, TILE_EMPTY, sizeof(grid));
        cache[0] = LoadTinted(0, 255, 0, 0);     // brick
        cache[1] = LoadTinted(1, 255, 0, 0);     // solid
        cache[2] = LoadTinted(2, 0, 140, 70);    // exit ladder
        cache[3] = LoadTinted(0, 255, 130, 0);   // trap brick
        cache[4] = LoadTinted(9, 0, 255, 0);     // player stand
        cache[5] = LoadTinted(5, 0, 255, 255);   // guard stand
        cache[6] = LoadTinted(18, 0, 255, 0);    // player ladder
        cacheLadder = LoadTinted(2, 255, 255, 255);
        cacheRope = LoadTinted(3, 255, 255, 255);
        cacheGold = LoadTinted(4, 255, 255, 0);
        cacheGuardLadder = LoadTinted(18, 0, 255, 255);
        cachePlayerRope = LoadTinted(13, 0, 255, 0);
        cacheGuardRope = LoadTinted(13, 0, 255, 255);
        buf = new BBitmap(Bounds(), B_RGB32, true);
        bview = new BView(buf->Bounds(), "ed_bv", B_FOLLOW_NONE, 0);
        buf->Lock();
        buf->AddChild(bview);
        buf->Unlock();
    }

    BBitmap *cacheGuardLadder, *cachePlayerRope, *cacheGuardRope;

    ~EdCanvas() override {
        for (int i = 0; i < 7; i++) delete cache[i];
        delete cacheLadder;
        delete cacheRope;
        delete cacheGold;
        delete cacheGuardLadder;
        delete cachePlayerRope;
        delete cacheGuardRope;
        delete buf;
    }

    void PlaceAt(BPoint pt, uint8 tileType) {
        int gx = (int)pt.x / (TILE_W * 2);
        int gy = (int)pt.y / (TILE_H * 2);
        if (gx < 0 || gx >= MAP_W || gy < 0 || gy >= MAP_H) return;

        uint8 ex = grid[gx][gy];
        uint8 ft = tileType;
        if ((tileType == TILE_PLAYER_START && ex == TILE_LADDER) ||
            (tileType == TILE_LADDER && (ex == TILE_PLAYER_START || ex == TILE_PLAYER_ON_LADDER)))
            ft = TILE_PLAYER_ON_LADDER;
        else if ((tileType == TILE_ENEMY_START && ex == TILE_LADDER) ||
                 (tileType == TILE_LADDER && (ex == TILE_ENEMY_START || ex == TILE_ENEMY_ON_LADDER)))
            ft = TILE_ENEMY_ON_LADDER;
        else if ((tileType == TILE_PLAYER_START && ex == TILE_ROPE) ||
                 (tileType == TILE_ROPE && (ex == TILE_PLAYER_START || ex == TILE_PLAYER_ON_ROPE)))
            ft = TILE_PLAYER_ON_ROPE;
        else if ((tileType == TILE_ENEMY_START && ex == TILE_ROPE) ||
                 (tileType == TILE_ROPE && (ex == TILE_ENEMY_START || ex == TILE_ENEMY_ON_ROPE)))
            ft = TILE_ENEMY_ON_ROPE;

        if (ft == TILE_PLAYER_START || ft == TILE_PLAYER_ON_LADDER || ft == TILE_PLAYER_ON_ROPE) {
            for (int x = 0; x < MAP_W; x++)
                for (int y = 0; y < MAP_H; y++) {
                    if (grid[x][y] == TILE_PLAYER_START) grid[x][y] = TILE_EMPTY;
                    else if (grid[x][y] == TILE_PLAYER_ON_LADDER) grid[x][y] = TILE_LADDER;
                    else if (grid[x][y] == TILE_PLAYER_ON_ROPE) grid[x][y] = TILE_ROPE;
                }
        }
        bool isNewE = (ft == TILE_ENEMY_START || ft == TILE_ENEMY_ON_LADDER || ft == TILE_ENEMY_ON_ROPE);
        bool wasE = (ex == TILE_ENEMY_START || ex == TILE_ENEMY_ON_LADDER || ex == TILE_ENEMY_ON_ROPE);
        if (isNewE && !wasE) {
            int cnt = 0;
            for (int x = 0; x < MAP_W; x++)
                for (int y = 0; y < MAP_H; y++) {
                    uint8 c = grid[x][y];
                    if (c == TILE_ENEMY_START || c == TILE_ENEMY_ON_LADDER || c == TILE_ENEMY_ON_ROPE) cnt++;
                }
            if (cnt >= MAX_ENEMIES) return;
        }
        grid[gx][gy] = ft;
        Invalidate();
    }

    void MouseDown(BPoint pt) override {
        uint32 btns = 0;
        if (Window() && Window()->CurrentMessage())
            Window()->CurrentMessage()->FindInt32("buttons", (int32 *)&btns);
        PlaceAt(pt, (btns & B_SECONDARY_MOUSE_BUTTON) ? TILE_EMPTY : currentTile);
    }

    void MouseMoved(BPoint pt, uint32, const BMessage *) override {
        uint32 btns = 0;
        GetMouse(&pt, &btns, false);
        if (btns & B_PRIMARY_MOUSE_BUTTON) PlaceAt(pt, currentTile);
        else if (btns & B_SECONDARY_MOUSE_BUTTON) PlaceAt(pt, TILE_EMPTY);
    }

    void Blit(BBitmap *bmp, BRect dst) {
        if (bmp) bview->DrawBitmap(bmp, bmp->Bounds(), dst);
    }

    void Draw(BRect) override {
        int tw = TILE_W * 2, th = TILE_H * 2;
        buf->Lock();
        bview->SetDrawingMode(B_OP_COPY);
        bview->SetHighColor(0, 0, 0);
        bview->FillRect(buf->Bounds());
        bview->SetDrawingMode(B_OP_ALPHA);
        for (int x = 0; x < MAP_W; x++) {
            for (int y = 0; y < MAP_H; y++) {
                uint8 t = grid[x][y];
                BRect d(x * tw, y * th, (x + 1) * tw - 1, (y + 1) * th - 1);
                if (t == TILE_BRICK) Blit(cache[0], d);
                else if (t == TILE_SOLID) Blit(cache[1], d);
                else if (t == TILE_LADDER) Blit(cacheLadder, d);
                else if (t == TILE_ROPE) Blit(cacheRope, d);
                else if (t == TILE_GOLD) Blit(cacheGold, d);
                else if (t == TILE_PLAYER_START) Blit(cache[4], d);
                else if (t == TILE_ENEMY_START) Blit(cache[5], d);
                else if (t == TILE_EXIT_LADDER) Blit(cache[2], d);
                else if (t == TILE_TRAP_BRICK) Blit(cache[3], d);
                else if (t == TILE_PLAYER_ON_LADDER) {
                    Blit(cacheLadder, d);
                    Blit(cache[6], d);
                } else if (t == TILE_ENEMY_ON_LADDER) {
                    Blit(cacheLadder, d);
                    Blit(cacheGuardLadder, d);
                } else if (t == TILE_PLAYER_ON_ROPE) {
                    Blit(cacheRope, d);
                    Blit(cachePlayerRope, d);
                } else if (t == TILE_ENEMY_ON_ROPE) {
                    Blit(cacheRope, d);
                    Blit(cacheGuardRope, d);
                }
            }
        }
        bview->SetDrawingMode(B_OP_COPY);
        bview->SetHighColor(45, 45, 45);
        for (int x = 0; x <= MAP_W; x++)
            bview->StrokeLine(BPoint(x * tw, 0), BPoint(x * tw, MAP_H * th));
        for (int y = 0; y <= MAP_H; y++)
            bview->StrokeLine(BPoint(0, y * th), BPoint(MAP_W * tw, y * th));
        bview->Sync();
        buf->Unlock();
        SetDrawingMode(B_OP_COPY);
        DrawBitmapAsync(buf, BPoint(0, 0));
        Flush();
    }
};




class HSepView : public BView {
public:
    HSepView(BRect r) : BView(r, "hsep", B_FOLLOW_NONE, B_WILL_DRAW) {
        SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    }
    void Draw(BRect) override {
        SetHighUIColor(B_SHADOW_COLOR);
        StrokeLine(BPoint(0, 0), BPoint(Bounds().right, 0));
        SetHighUIColor(B_SHINE_COLOR);
        StrokeLine(BPoint(0, 1), BPoint(Bounds().right, 1));
    }
};

class VSepView : public BView {
public:
    VSepView(BRect r) : BView(r, "vsep", B_FOLLOW_NONE, B_WILL_DRAW) {
        SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    }
    void Draw(BRect) override {
        float x = Bounds().Width() * 0.5f;
        SetHighUIColor(B_SHADOW_COLOR);
        StrokeLine(BPoint(x, 2), BPoint(x, Bounds().bottom - 2));
        SetHighUIColor(B_SHINE_COLOR);
        StrokeLine(BPoint(x + 1, 2), BPoint(x + 1, Bounds().bottom - 2));
    }
};

class EdPaletteView : public BView {
public:
    uint8 selected;
    BMessenger target;
    BBitmap *icons[10];
    uint8 types[10];
    const char *names[10];

    EdPaletteView(BRect r, BMessenger tgt)
        : BView(r, "ed_pal", B_FOLLOW_NONE, B_WILL_DRAW),
          selected(TILE_BRICK), target(tgt) {
        SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
        static const uint8 kTypes[10] = {
            TILE_EMPTY, TILE_BRICK, TILE_SOLID, TILE_LADDER, TILE_ROPE,
            TILE_GOLD, TILE_EXIT_LADDER, TILE_TRAP_BRICK, TILE_ENEMY_START, TILE_PLAYER_START
        };
        static const char *kNames[10] = {
            "Empty (Eraser)", "Brick", "Solid Concrete", "Ladder", "Rope",
            "Gold", "Hidden Exit Ladder", "Trap Brick", "Guard", "Player"
        };
        static const int kTileIdx[10] = { -1, 0, 1, 2, 3, 4, 2, 0, 5, 9 };
        static const uint8 kRGB[10][3] = {
            {0, 0, 0}, {255, 0, 0}, {255, 0, 0}, {255, 255, 255}, {255, 255, 255},
            {255, 255, 0}, {0, 180, 90}, {255, 130, 0}, {0, 255, 255}, {0, 255, 0}
        };
        for (int i = 0; i < 10; i++) {
            types[i] = kTypes[i];
            names[i] = kNames[i];
            icons[i] = nullptr;
            if (kTileIdx[i] >= 0) {
                char rel[64];
                std::snprintf(rel, sizeof(rel), "tiles/tile_%02d.bmp", kTileIdx[i]);
                BBitmap *raw = BTranslationUtils::GetBitmap(get_asset_path(rel));
                if (raw) {
                    icons[i] = EdTint(raw, kRGB[i][0], kRGB[i][1], kRGB[i][2]);
                    delete raw;
                }
            }
        }
    }

    ~EdPaletteView() override {
        for (int i = 0; i < 10; i++) delete icons[i];
    }

    void Draw(BRect) override {
        static const float kX[10] = { 0, 52, 96, 148, 192, 244, 296, 340, 392, 436 };
        for (int i = 0; i < 10; i++) {
            float x = kX[i];
            BRect slot(x, 0, x + 39.0f, 29.0f);
            SetDrawingMode(B_OP_COPY);
            SetHighColor(0, 0, 0);
            FillRect(slot);
            if (icons[i]) {
                SetDrawingMode(B_OP_ALPHA);
                DrawBitmap(icons[i], icons[i]->Bounds(),
                           BRect(slot.left + 4, slot.top + 3, slot.right - 4, slot.bottom - 3));
            } else {
                SetHighColor(95, 95, 95);
                StrokeLine(BPoint(slot.left + 9, slot.top + 6), BPoint(slot.right - 9, slot.bottom - 6));
                StrokeLine(BPoint(slot.right - 9, slot.top + 6), BPoint(slot.left + 9, slot.bottom - 6));
            }
            SetDrawingMode(B_OP_COPY);
            if (types[i] == selected) {
                SetHighColor(255, 225, 0);
                SetPenSize(2);
                StrokeRect(slot.InsetByCopy(1, 1));
                SetPenSize(1);
            } else {
                SetHighColor(115, 115, 115);
                StrokeRect(slot);
            }
        }
    }

    void MouseDown(BPoint pt) override {
        static const float kX[10] = { 0, 52, 96, 148, 192, 244, 296, 340, 392, 436 };
        int idx = -1;
        for (int i = 0; i < 10; i++) {
            if (pt.x >= kX[i] && pt.x <= kX[i] + 39.0f) { idx = i; break; }
        }
        if (idx < 0) return;
        selected = types[idx];
        BMessage m('etil');
        m.AddInt32("tile", types[idx]);
        m.AddString("label", names[idx]);
        target.SendMessage(&m);
        Invalidate();
    }
};

enum {
    ED_PACK = 'epck', ED_NEWPACK = 'enpk', ED_NEWPACK_OK = 'enpo',
    ED_PREV = 'eprv', ED_NEXT = 'enxt', ED_LOAD = 'elod', ED_CLEAR = 'eclr', ED_SAVE = 'esav',
    ED_PLAY = 'eply', ED_TILE = 'etil'
};

class EditorWindow : public BWindow {
public:
    EditorWindow(BPoint pos, int startLevel, const char *activePack, BMessenger gameTarget)
        : BWindow(BRect(pos.x, pos.y, pos.x + MAP_W * TILE_W * 2 + 24, pos.y + MAP_H * TILE_H * 2 + 142),
                  "BeLodeRunner - Level Editor", B_TITLED_WINDOW,
                  B_NOT_RESIZABLE | B_NOT_ZOOMABLE),
          fGameTarget(gameTarget),
          fPackName(activePack && activePack[0] ? BPath(activePack).Leaf() : "levels.bin") {
        BView *bg = new BView(Bounds(), "ed_bg", B_FOLLOW_ALL, B_WILL_DRAW);
        bg->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
        AddChild(bg);

        fPackMenu = new BPopUpMenu(fPackName.String(), true, true);
        RebuildPackPopup();
        BMenuField *packField = new BMenuField(BRect(12, 10, 214, 34), "pf", "Pack:", fPackMenu, true);
        packField->SetDivider(36);
        packField->MenuBar()->ResizeTo(164, 22);
        bg->AddChild(packField);

        bg->AddChild(new BButton(BRect(220, 8, 316, 34), "np", "New Pack...", new BMessage(ED_NEWPACK)));

        bg->AddChild(new BButton(BRect(320, 8, 344, 34), "pv", "<", new BMessage(ED_PREV)));
        char lbuf[16];
        std::snprintf(lbuf, sizeof(lbuf), "%d", startLevel);
        fLevelCtrl = new BTextControl(BRect(346, 10, 404, 34), "lvl", "Lvl:", lbuf, nullptr);
        fLevelCtrl->SetDivider(26);
        fLevelCtrl->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
        fLevelCtrl->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
        fLevelCtrl->SetHighUIColor(B_PANEL_TEXT_COLOR);
        if (fLevelCtrl->TextView()) {
            fLevelCtrl->TextView()->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
            rgb_color dfg = ui_color(B_DOCUMENT_TEXT_COLOR);
            fLevelCtrl->TextView()->SetFontAndColor(be_plain_font, B_FONT_ALL, &dfg);
        }
        bg->AddChild(fLevelCtrl);
        bg->AddChild(new BButton(BRect(406, 8, 432, 34), "nx", ">", new BMessage(ED_NEXT)));
        bg->AddChild(new BButton(BRect(438, 8, 492, 34), "ld", "Load", new BMessage(ED_LOAD)));

        bg->AddChild(new BButton(BRect(506, 8, 562, 34), "cl", "Clear", new BMessage(ED_CLEAR)));
        bg->AddChild(new BButton(BRect(568, 8, 626, 34), "sv", "Save", new BMessage(ED_SAVE)));
        bg->AddChild(new BButton(BRect(632, 8, 770, 34), "pl", "Save & Test Play", new BMessage(ED_PLAY)));

        bg->AddChild(new EdPaletteView(BRect(12, 50, 496, 80), BMessenger(this)));

        fCanvas = new EdCanvas(BRect(12, 96, 12 + MAP_W * TILE_W * 2 - 1, 96 + MAP_H * TILE_H * 2 - 1));
        bg->AddChild(fCanvas);

        fStatus = new BStringView(BRect(12, 102 + MAP_H * TILE_H * 2, Bounds().Width() - 12, 126 + MAP_H * TILE_H * 2),
                                  "st", "LMB: Draw | RMB: Erase | Click Player/Guard on Ladder or Rope to combine");
        bg->AddChild(fStatus);

        LoadLevel(startLevel);
    }

    void AddUniqueBin(const char *dirPath, std::vector<BString> &out) {
        BDirectory dir(dirPath);
        if (dir.InitCheck() != B_OK) return;
        BEntry e;
        while (dir.GetNextEntry(&e) == B_OK) {
            if (!e.IsFile()) continue;
            BPath p;
            if (e.GetPath(&p) != B_OK) continue;
            BString leaf(p.Leaf());
            if (!leaf.IEndsWith(".bin")) continue;
            bool exists = false;
            for (size_t i = 0; i < out.size(); i++)
                if (out[i] == leaf) { exists = true; break; }
            if (!exists) out.push_back(leaf);
        }
    }

    void RebuildPackPopup() {
        while (fPackMenu->CountItems() > 0)
            delete fPackMenu->RemoveItem((int32)0);
        std::vector<BString> list;
        list.push_back(BString("levels.bin"));
        AddUniqueBin(get_asset_path("levels"), list);
        AddUniqueBin(get_user_data_dir(), list);
        for (size_t i = 0; i < list.size(); i++) {
            BMessage *m = new BMessage(ED_PACK);
            m->AddString("name", list[i]);
            BMenuItem *it = new BMenuItem(list[i].String(), m);
            if (list[i] == fPackName) it->SetMarked(true);
            fPackMenu->AddItem(it);
        }
    }

    int CurrentLevelNum() const {
        int lv = std::atoi(fLevelCtrl->Text());
        if (lv < 1) lv = 1;
        if (lv > 999) lv = 999;
        return lv;
    }

    BString UserPackPath() const {
        BString p(get_user_data_dir());
        p << "/" << fPackName;
        return p;
    }

    BString SysPackPath() const {
        BString rel("levels/");
        rel << fPackName;
        return BString(get_asset_path(rel.String()));
    }

    void LoadLevel(int lv) {
        BString up = UserPackPath();
        BString sp = SysPackPath();
        bool isUser = FileExists(up.String());
        const char *path = isUser ? up.String() : sp.String();

        uint8 raw[256];
        bool ok = false;
        FILE *f = std::fopen(path, "rb");
        if (f) {
            if (std::fseek(f, (lv - 1) * 256L, SEEK_SET) == 0 && std::fread(raw, 1, 256, f) == 256) {
                for (int i = 0; i < 256; i++)
                    if (raw[i] != 0) { ok = true; break; }
            }
            std::fclose(f);
        }
        if (!ok) {
            std::memset(fCanvas->grid, TILE_EMPTY, sizeof(fCanvas->grid));
            fCanvas->Invalidate();
            fStatus->SetText("Empty level slot (ready to draw).");
            return;
        }
        for (int col = 0; col < 15; col++) {
            for (int y = 0; y < MAP_H; y++) {
                uint8 b = raw[col * MAP_H + y];
                int sy = (MAP_H - 1) - y;
                fCanvas->grid[col * 2][sy] = b >> 4;
                fCanvas->grid[col * 2 + 1][sy] = b & 0x0F;
            }
        }
        fCanvas->Invalidate();
        BString st;
        st.SetToFormat("Loaded Level %d from %s (%s)", lv, fPackName.String(), isUser ? "user copy" : "global");
        fStatus->SetText(st.String());
    }

    bool SaveLevel(int lv) {
        int pcnt = 0;
        for (int x = 0; x < MAP_W; x++)
            for (int y = 0; y < MAP_H; y++) {
                uint8 c = fCanvas->grid[x][y];
                if (c == TILE_PLAYER_START || c == TILE_PLAYER_ON_LADDER || c == TILE_PLAYER_ON_ROPE)
                    pcnt++;
            }
        if (pcnt != 1) {
            (new BAlert("Validation", "Level must contain exactly 1 Player start position!", "OK"))->Go(nullptr);
            return false;
        }
        BString up = UserPackPath();
        if (!FileExists(up.String()) && FileExists(SysPackPath().String()))
            CopyFileBin(SysPackPath().String(), up.String());

        FILE *f = std::fopen(up.String(), "r+b");
        if (!f) f = std::fopen(up.String(), "w+b");
        if (!f) return false;

        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        long need = (lv - 1) * 256L;
        uint8 zero[256] = {0};
        while (sz < need) {
            std::fwrite(zero, 1, 256, f);
            sz += 256;
        }
        uint8 raw[256] = {0};
        for (int col = 0; col < 15; col++) {
            for (int y = 0; y < MAP_H; y++) {
                int sy = (MAP_H - 1) - y;
                raw[col * MAP_H + y] = ((fCanvas->grid[col * 2][sy] & 0x0F) << 4) |
                                       (fCanvas->grid[col * 2 + 1][sy] & 0x0F);
            }
        }
        std::fseek(f, need, SEEK_SET);
        std::fwrite(raw, 1, 256, f);
        std::fclose(f);

        BString st;
        st.SetToFormat("Saved Level %d into %s", lv, fPackName.String());
        fStatus->SetText(st.String());
        return true;
    }

    void MessageReceived(BMessage *msg) override {
        switch (msg->what) {
            case ED_TILE: {
                int32 t = TILE_BRICK;
                if (msg->FindInt32("tile", &t) == B_OK) fCanvas->currentTile = (uint8)t;
                const char *lbl = nullptr;
                if (msg->FindString("label", &lbl) == B_OK && lbl) {
                    BString st;
                    st.SetToFormat("Selected tile: %s  (LMB: Draw | RMB: Erase)", lbl);
                    fStatus->SetText(st.String());
                }
                break;
            }
            case ED_PACK: {
                const char *nm = nullptr;
                if (msg->FindString("name", &nm) == B_OK && nm) {
                    fPackName = nm;
                    LoadLevel(CurrentLevelNum());
                }
                break;
            }
            case ED_NEWPACK: {
                BRect fr = Frame();
                BWindow *pw = new BWindow(BRect(fr.left + 80, fr.top + 80, fr.left + 360, fr.top + 168),
                                          "New Level Pack", B_TITLED_WINDOW,
                                          B_NOT_RESIZABLE | B_NOT_ZOOMABLE);
                BView *pbg = new BView(pw->Bounds(), "pbg", B_FOLLOW_ALL, B_WILL_DRAW);
                pbg->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
                pw->AddChild(pbg);
                BTextControl *tc = new BTextControl(BRect(12, 12, 268, 36), "nm", "File:", "custom.bin", nullptr);
                pbg->AddChild(tc);
                BMessage *okm = new BMessage(ED_NEWPACK_OK);
                okm->AddPointer("tc", tc);
                okm->AddPointer("win", pw);
                BButton *okb = new BButton(BRect(180, 48, 268, 74), "ok", "Create", okm, B_FOLLOW_NONE);
                okb->SetTarget(this);
                pbg->AddChild(okb);
                pw->Show();
                break;
            }
            case ED_NEWPACK_OK: {
                void *tcp = nullptr, *wp = nullptr;
                if (msg->FindPointer("tc", &tcp) == B_OK && msg->FindPointer("win", &wp) == B_OK) {
                    BWindow *pw = (BWindow *)wp;
                    BTextControl *tc = (BTextControl *)tcp;
                    BString nm;
                    if (pw->Lock()) {
                        nm = tc->Text();
                        pw->Unlock();
                        pw->PostMessage(B_QUIT_REQUESTED);
                    }
                    nm.Trim();
                    if (nm.Length() > 0) {
                        if (!nm.IEndsWith(".bin")) nm << ".bin";
                        fPackName = nm;
                        FILE *f = std::fopen(UserPackPath().String(), "ab");
                        if (f) std::fclose(f);
                        RebuildPackPopup();
                        fLevelCtrl->SetText("1");
                        std::memset(fCanvas->grid, TILE_EMPTY, sizeof(fCanvas->grid));
                        fCanvas->Invalidate();
                        fStatus->SetText("Created new pack.");
                    }
                }
                break;
            }
            case ED_PREV: {
                int lv = CurrentLevelNum();
                if (lv > 1) lv--;
                char b[16];
                std::snprintf(b, sizeof(b), "%d", lv);
                fLevelCtrl->SetText(b);
                LoadLevel(lv);
                break;
            }
            case ED_NEXT: {
                int lv = CurrentLevelNum();
                if (lv < 999) lv++;
                char b[16];
                std::snprintf(b, sizeof(b), "%d", lv);
                fLevelCtrl->SetText(b);
                LoadLevel(lv);
                break;
            }
            case ED_LOAD:
                LoadLevel(CurrentLevelNum());
                break;
            case ED_CLEAR:
                std::memset(fCanvas->grid, TILE_EMPTY, sizeof(fCanvas->grid));
                fCanvas->Invalidate();
                break;
            case ED_SAVE:
                SaveLevel(CurrentLevelNum());
                break;
            case ED_PLAY: {
                int lv = CurrentLevelNum();
                if (SaveLevel(lv)) {
                    BMessage play('edpl');
                    play.AddString("name", fPackName);
                    play.AddString("path", UserPackPath());
                    play.AddInt32("level", lv);
                    fGameTarget.SendMessage(&play);
                    PostMessage(B_QUIT_REQUESTED);
                }
                break;
            }
            default:
                BWindow::MessageReceived(msg);
                break;
        }
    }

private:
    BMessenger fGameTarget;
    BString fPackName;
    BPopUpMenu *fPackMenu;
    BTextControl *fLevelCtrl;
    EdCanvas *fCanvas;
    BStringView *fStatus;
};

void OpenHaikuLevelEditor(BPoint pos, int startLevel, const char *activePack, BMessenger target) {
    (new EditorWindow(pos, startLevel, activePack, target))->Show();
}
