#ifndef GAME_H
#define GAME_H

#ifdef __cplusplus
extern "C" {
#endif

#ifndef ASSETS_DIR
#define ASSETS_DIR "assets"
#endif

#include <stdbool.h>
#include <stdint.h>

#define MAP_W 30
#define MAP_H 17
#define TILE_W 16
#define TILE_H 12
#define SCALE 3
#define HUD_H 28
#define MAX_ENEMIES 16
#define MAX_HOLES 32
#define NUM_TILES 37

enum {
    TILE_EMPTY = 0, TILE_BRICK = 1, TILE_SOLID = 2,
    TILE_LADDER = 3, TILE_ROPE = 4, TILE_PLAYER_START = 5,
    TILE_ENEMY_START = 6, TILE_GOLD = 7, TILE_EXIT_LADDER = 8,
    TILE_TRAP_BRICK = 9, TILE_DUG_HOLE = 10,
    TILE_PLAYER_ON_LADDER = 11, TILE_ENEMY_ON_LADDER = 12,
    TILE_PLAYER_ON_ROPE = 13, TILE_ENEMY_ON_ROPE = 14
};

enum {
    DIR_NONE = 0, DIR_LEFT = 1, DIR_RIGHT = 2,
    DIR_DOWN = 3, DIR_UP = 4, DIR_DIG_LEFT = 5, DIR_DIG_RIGHT = 6
};

enum {
    SFX_START = 0, SFX_LADDER, SFX_GOLD, SFX_DIG, SFX_DEAD,
    SFX_FALL, SFX_DOWN, SFX_TRAP, SFX_BUMP, SFX_REBORN,
    SFX_CATCH, SFX_DROP_GOLD, SFX_ENDGAME1, SFX_ENDGAME2, SFX_ENDGAME3,
    NUM_SOUNDS
};

typedef struct {
    int x, y, dir, last_dir, sub_step, trap_timer, respawn_timer;
    int dig_timer, dig_dir;
    bool active, was_falling, has_gold;
} Entity;

typedef struct {
    int x, y, timer;
    bool active;
} DugHole;

typedef struct {
    uint8_t map[MAP_W][MAP_H];
    Entity player, enemies[MAX_ENEMIES];
    int enemy_count, gold_remaining, level, lives, score;
    DugHole holes[MAX_HOLES];
    bool exit_revealed;
} GameState;

void play_sfx(int sfx_id);
bool load_level(GameState *gs, int level_num);
bool is_enemy_at(GameState *gs, int x, int y, int self_idx);
bool can_move(GameState *gs, int x, int y, int dir);
bool is_falling(GameState *gs, int x, int y, int self_idx);
void dig_hole(GameState *gs, int dir);
void update_game(GameState *gs, int input_dir);
void save_progress(const GameState *gs);
void load_progress(GameState *gs);
const char *get_asset_path(const char *rel_path);
const char *get_user_data_dir(void);
bool has_trapped_enemy(GameState *gs, int x, int y);
void set_custom_levels_file(const char *path);
void set_ai_mode(int modern);
int get_ai_mode(void);

#ifdef __cplusplus
}
#endif

#endif
