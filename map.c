#include "game.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stdlib.h>

static const char *get_save_file_path(const char *filename);
static char custom_levels_path[512] = "";

void set_custom_levels_file(const char *path) {
    if (path && path[0] != '\0') {
        snprintf(custom_levels_path, sizeof(custom_levels_path), "%s", path);
    } else {
        custom_levels_path[0] = '\0';
    }
}

bool load_level(GameState *gs, int level_num) {
    FILE *f = NULL;
    if (custom_levels_path[0] != '\0') {
        f = fopen(custom_levels_path, "rb");
    } else {
        f = fopen(get_save_file_path("levels.bin"), "rb");
        if (!f) {
            f = fopen(get_asset_path("levels/levels.bin"), "rb");
        }
    }
    if (!f) return false;
    
    uint8_t raw[256];
    if (fseek(f, (level_num - 1) * 256, SEEK_SET) != 0 || fread(raw, 1, 256, f) != 256) {
        fclose(f); return false;
    }
    fclose(f);

    gs->gold_remaining = gs->enemy_count = 0;
    gs->exit_revealed = false;
    memset(gs->holes, 0, sizeof(gs->holes));

    for (int col = 0; col < 15; col++) {
        for (int y = 0; y < MAP_H; y++) {
            uint8_t b = raw[col * MAP_H + y];
            int sy = (MAP_H - 1) - y;
            gs->map[col * 2][sy] = b >> 4;
            gs->map[col * 2 + 1][sy] = b & 0x0F;
        }
    }

    for (int x = 0; x < MAP_W; x++) {
        for (int y = 0; y < MAP_H; y++) {
            uint8_t t = gs->map[x][y];
            if (t == TILE_PLAYER_START || t == TILE_PLAYER_ON_LADDER || t == TILE_PLAYER_ON_ROPE) {
                gs->player = (Entity){x, y, DIR_NONE, DIR_RIGHT, 0, 0, 0, 0, 0, true, false, false};
                if (t == TILE_PLAYER_ON_LADDER) gs->map[x][y] = TILE_LADDER;
                else if (t == TILE_PLAYER_ON_ROPE) gs->map[x][y] = TILE_ROPE;
                else gs->map[x][y] = TILE_EMPTY;
            } else if ((t == TILE_ENEMY_START || t == TILE_ENEMY_ON_LADDER || t == TILE_ENEMY_ON_ROPE) &&
                       gs->enemy_count < MAX_ENEMIES) {
                gs->enemies[gs->enemy_count++] = (Entity){x, y, DIR_NONE, DIR_LEFT, 0, 0, 0, 0, 0, true, false, false};
                if (t == TILE_ENEMY_ON_LADDER) gs->map[x][y] = TILE_LADDER;
                else if (t == TILE_ENEMY_ON_ROPE) gs->map[x][y] = TILE_ROPE;
                else gs->map[x][y] = TILE_EMPTY;
            } else if (t == TILE_GOLD) {
                gs->gold_remaining++;
            }
        }
    }
    return true;
}

bool is_enemy_at(GameState *gs, int x, int y, int self_idx) {
    for (int i = 0; i < gs->enemy_count; i++) {
        if (i == self_idx || !gs->enemies[i].active) continue;
        Entity *e = &gs->enemies[i];
        if (e->x == x && e->y == y) return true;
        if (e->dir == DIR_LEFT && e->x - 1 == x && e->y == y) return true;
        if (e->dir == DIR_RIGHT && e->x + 1 == x && e->y == y) return true;
        if (e->dir == DIR_UP && e->x == x && e->y - 1 == y) return true;
        if (e->dir == DIR_DOWN && e->x == x && e->y + 1 == y) return true;
        /* Rezerwacja pola nad dziurą, gdy strażnik zaraz z niej wyskoczy */
        if (e->trap_timer > 0 && e->trap_timer <= 8 && e->x == x && e->y - 1 == y) return true;
    }
    return false;
}


bool can_move(GameState *gs, int x, int y, int dir) {
    if (dir == DIR_LEFT && x > 0) {
        uint8_t t = gs->map[x - 1][y];
        return t != TILE_BRICK && t != TILE_SOLID && t != TILE_TRAP_BRICK;
    }
    if (dir == DIR_RIGHT && x < MAP_W - 1) {
        uint8_t t = gs->map[x + 1][y];
        return t != TILE_BRICK && t != TILE_SOLID && t != TILE_TRAP_BRICK;
    }
    if (dir == DIR_UP && y > 0 && gs->map[x][y] == TILE_LADDER) {
        uint8_t t = gs->map[x][y - 1];
        return t != TILE_BRICK && t != TILE_SOLID && t != TILE_TRAP_BRICK;
    }
    if (dir == DIR_DOWN && y < MAP_H - 1) {
        uint8_t t = gs->map[x][y + 1];
        if (t == TILE_BRICK || t == TILE_SOLID) return false;
        if (t == TILE_DUG_HOLE) return !has_trapped_enemy(gs, x, y + 1);
        return !is_enemy_at(gs, x, y + 1, -1);
    }
    return false;
}


bool has_trapped_enemy(GameState *gs, int x, int y) {
    for (int i = 0; i < gs->enemy_count; i++) {
        if (gs->enemies[i].active && gs->enemies[i].trap_timer > 0 &&
            gs->enemies[i].x == x && gs->enemies[i].y == y) {
            return true;
        }
    }
    return false;
}

bool is_falling(GameState *gs, int x, int y, int self_idx) {
    if (y >= MAP_H - 1) return false;
    uint8_t c = gs->map[x][y], b = gs->map[x][y + 1];
    if (c == TILE_LADDER || c == TILE_ROPE) return false;
    if (b == TILE_BRICK || b == TILE_SOLID || b == TILE_LADDER) return false;
    if (b == TILE_DUG_HOLE) {
        return !has_trapped_enemy(gs, x, y + 1);
    }
    if (self_idx == -1) return true;
    return !is_enemy_at(gs, x, y + 1, self_idx);
}




void dig_hole(GameState *gs, int dir) {
    gs->player.last_dir = (dir == DIR_DIG_LEFT) ? DIR_LEFT : DIR_RIGHT;
    int tx = gs->player.x + (dir == DIR_DIG_LEFT ? -1 : 1);
    int ty = gs->player.y + 1;
    if (tx < 0 || MAP_W <= tx || MAP_H <= ty) return;

    uint8_t above = gs->map[tx][ty - 1];
    bool blocked_above = (above == TILE_BRICK || above == TILE_SOLID ||
                          above == TILE_TRAP_BRICK || above == TILE_LADDER);

    if (gs->map[tx][ty] == TILE_BRICK && !blocked_above) {
        gs->map[tx][ty] = TILE_DUG_HOLE;
        gs->player.dig_timer = 8;
        gs->player.dig_dir = dir;
        for (int i = 0; MAX_HOLES > i; i++) {
            if (!gs->holes[i].active) {
                gs->holes[i] = (DugHole){tx, ty, 260, true};
                break;
            }
        }
        play_sfx(SFX_DIG);
    }
}


const char *get_user_data_dir(void) {
    static char dir[512];
    static char legacy[512];
    const char *home = getenv("HOME");
    const char *base = (home && home[0] != '\0') ? home : "/boot/home";
    snprintf(dir, sizeof(dir), "%s/config/settings/BeLodeRunner", base);
    snprintf(legacy, sizeof(legacy), "%s/config/settings/loderunner2", base);
    struct stat st;
    if (stat(dir, &st) != 0 && stat(legacy, &st) == 0 && S_ISDIR(st.st_mode)) {
        rename(legacy, dir);
    }
    mkdir(dir, 0755);
    return dir;
}

static const char *get_save_file_path(const char *filename) {
    static char path[640];
    snprintf(path, sizeof(path), "%s/%s", get_user_data_dir(), filename);
    return path;
}

void save_progress(const GameState *gs) {
    FILE *f = fopen(get_save_file_path("savegame.dat"), "wb");
    if (!f) return;
    int data[2] = {gs->level, gs->score};
    fwrite(data, sizeof(int), 2, f);
    fclose(f);
}

void load_progress(GameState *gs) {
    FILE *f = fopen(get_save_file_path("savegame.dat"), "rb");
    if (!f) {
        gs->level = 1;
        gs->score = 0;
        return;
    }
    int data[2] = {1, 0};
    if (fread(data, sizeof(int), 2, f) == 2 && data[0] >= 1) {
        gs->level = data[0];
        gs->score = data[1];
    } else {
        gs->level = 1;
        gs->score = 0;
    }
    fclose(f);
}


const char *get_asset_path(const char *rel_path) {
    static char buf[512];
    struct stat st;
    snprintf(buf, sizeof(buf), "assets/%s", rel_path);
    if (stat(buf, &st) == 0) return buf;
    snprintf(buf, sizeof(buf), "%s/%s", ASSETS_DIR, rel_path);
    return buf;
}
