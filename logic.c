#include "game.h"
#include <stdlib.h>

/*
static bool is_tile_supported(GameState *gs, int x, int y) {
    if (y >= MAP_H - 1) return true;
    uint8_t c = gs->map[x][y];
    if (c == TILE_LADDER || c == TILE_ROPE) return true;
    uint8_t b = gs->map[x][y + 1];
    if (b == TILE_BRICK || b == TILE_SOLID || b == TILE_LADDER) return true;
    if (b == TILE_DUG_HOLE && has_trapped_enemy(gs, x, y + 1)) return true;
    return false;
} */

static bool is_tile_supported(GameState *gs, int x, int y) {
    if (y >= MAP_H - 1) return true;
    uint8_t c = gs->map[x][y];
    if (c == TILE_LADDER || c == TILE_ROPE) return true;
    uint8_t b = gs->map[x][y + 1];
    if (b == TILE_BRICK || b == TILE_SOLID || b == TILE_LADDER || b == TILE_DUG_HOLE) return true;
    return false;
}



static int g_ai_modern = 1;

void set_ai_mode(int modern) {
    g_ai_modern = modern ? 1 : 0;
}

int get_ai_mode(void) {
    return g_ai_modern;
}

static bool lr20_solid(GameState *gs, int x, int y) {
    if (x < 0 || x >= MAP_W || y >= MAP_H) return true;
    if (y < 0) return false;
    uint8_t t = gs->map[x][y];
    return (t == TILE_BRICK || t == TILE_SOLID || t == TILE_TRAP_BRICK);
}

static bool lr20_support(GameState *gs, int x, int y, int idx) {
    if (x < 0 || x >= MAP_W || y < 0 || y >= MAP_H) return false;
    uint8_t c = gs->map[x][y];
    if (c == TILE_LADDER || c == TILE_ROPE) return true;
    if (y + 1 >= MAP_H) return true;
    uint8_t b = gs->map[x][y + 1];
    return (b == TILE_BRICK || b == TILE_SOLID || b == TILE_LADDER ||
            b == TILE_DUG_HOLE || b == TILE_ROPE || b == TILE_GOLD ||
            is_enemy_at(gs, x, y + 1, idx));
}

static void lr20_rate(int y, int runner_y, int start_x, int x, int cur_path,
                      int *best_rating, int *best_path) {
    int cur_rating = 255;
    if (y == runner_y)
        cur_rating = abs(start_x - x);
    else if (y > runner_y)
        cur_rating = (y - runner_y) + 200;
    else
        cur_rating = (runner_y - y) + 100;

    if (cur_rating < *best_rating) {
        *best_rating = cur_rating;
        *best_path = cur_path;
    }
}

static bool lr20_side_support(GameState *gs, int nx, int y) {
    if (nx < 0 || nx >= MAP_W || y < 0 || y >= MAP_H) return false;
    uint8_t s = gs->map[nx][y];
    uint8_t b = (y + 1 < MAP_H) ? gs->map[nx][y + 1] : TILE_SOLID;
    return (lr20_solid(gs, nx, y + 1) || b == TILE_DUG_HOLE ||
            b == TILE_LADDER || s == TILE_ROPE);
}

static void lr20_scan_down(GameState *gs, int x, int start_x, int start_y,
                           int runner_y, int cur_path, bool just_escaped,
                           int *best_rating, int *best_path) {
    int y = start_y;
    if (just_escaped && y + 1 < MAP_H && gs->map[x][y + 1] == TILE_DUG_HOLE)
        return;

    while (y + 1 < MAP_H && !lr20_solid(gs, x, y + 1) &&
           gs->map[x][y] != TILE_DUG_HOLE) {
        if (gs->map[x][y] != TILE_EMPTY && y >= runner_y &&
            ((x > 1 && lr20_side_support(gs, x - 1, y)) ||
             (x < MAP_W - 2 && lr20_side_support(gs, x + 1, y)))) {
            break;
        }
        y++;
    }
    if (y > start_y)
        lr20_rate(y, runner_y, start_x, x, cur_path, best_rating, best_path);
}

static void lr20_scan_up(GameState *gs, int x, int start_x, int start_y,
                         int runner_y, int cur_path,
                         int *best_rating, int *best_path) {
    int y = start_y;
    while (y > 0 && gs->map[x][y] == TILE_LADDER && !lr20_solid(gs, x, y - 1)) {
        y--;
        if (y <= runner_y &&
            ((x > 0 && lr20_side_support(gs, x - 1, y)) ||
             (x + 1 < MAP_W && lr20_side_support(gs, x + 1, y)))) {
            break;
        }
    }
    if (y < start_y)
        lr20_rate(y, runner_y, start_x, x, cur_path, best_rating, best_path);
}

static int compute_enemy_dir_classic(GameState *gs, Entity *e, int idx) {
    if (e->trap_timer > 0) return DIR_NONE;
    if (is_falling(gs, e->x, e->y, idx)) return DIR_DOWN;

    int start_x = e->x;
    int y = e->y;
    int px = gs->player.x;
    int py = gs->player.y;
    if (gs->map[px][py] == TILE_DUG_HOLE && py > 0)
        py--;
    bool just_escaped = (e->respawn_timer > 0);

    if (y == py && !is_falling(gs, px, py, -1)) {
        int step = (start_x < px) ? 1 : -1;
        int x = start_x;
        while (x != px) {
            if (lr20_support(gs, x, y, idx) && !lr20_solid(gs, x + step, y))
                x += step;
            else
                break;
        }
        if (x == px) {
            if (start_x < px) return DIR_RIGHT;
            if (start_x > px) return DIR_LEFT;
        }
    }

    int best_path = DIR_NONE;
    int best_rating = 255;

    int x = start_x;
    while (x > 0) {
        if (lr20_solid(gs, x - 1, y)) break;
        if (lr20_support(gs, x - 1, y, idx)) {
            x--;
        } else {
            x--;
            break;
        }
    }
    int left_end = x;

    x = start_x;
    while (x < MAP_W - 1) {
        if (lr20_solid(gs, x + 1, y)) break;
        if (lr20_support(gs, x + 1, y, idx)) {
            x++;
        } else {
            x++;
            break;
        }
    }
    int right_end = x;

    if (y + 1 < MAP_H && !lr20_solid(gs, start_x, y + 1))
        lr20_scan_down(gs, start_x, start_x, y, py, DIR_DOWN, just_escaped, &best_rating, &best_path);
    if (gs->map[start_x][y] == TILE_LADDER)
        lr20_scan_up(gs, start_x, start_x, y, py, DIR_UP, &best_rating, &best_path);

    int cur_path = DIR_LEFT;
    x = left_end;
    while (true) {
        if (x == start_x) {
            if (cur_path == DIR_LEFT && right_end != start_x) {
                cur_path = DIR_RIGHT;
                x = right_end;
            } else {
                break;
            }
        }
        if (y + 1 < MAP_H && !lr20_solid(gs, x, y + 1))
            lr20_scan_down(gs, x, start_x, y, py, cur_path, just_escaped, &best_rating, &best_path);
        if (gs->map[x][y] == TILE_LADDER)
            lr20_scan_up(gs, x, start_x, y, py, cur_path, &best_rating, &best_path);

        x += (cur_path == DIR_LEFT) ? 1 : -1;
    }

    if (best_path != DIR_NONE)
        return best_path;

    /* Na zamkniętej półce (bez drabiny i bez zrzutu) patroluj w stronę gracza zamiast stać */
    int d1 = (e->last_dir == DIR_LEFT || e->last_dir == DIR_RIGHT)
             ? e->last_dir
             : ((px < start_x) ? DIR_LEFT : DIR_RIGHT);
    int d2 = (d1 == DIR_LEFT) ? DIR_RIGHT : DIR_LEFT;
    int dirs[2] = {d1, d2};
    for (int k = 0; k < 2; k++) {
        int d = dirs[k];
        int nx = start_x + (d == DIR_LEFT ? -1 : 1);
        if (can_move(gs, start_x, y, d) && !is_enemy_at(gs, nx, y, idx))
            return d;
    }
    return DIR_NONE;
}

static int compute_enemy_dir(GameState *gs, Entity *e, int idx) {
    if (!g_ai_modern) return compute_enemy_dir_classic(gs, e, idx);
    if (e->trap_timer > 0) return DIR_NONE;
    if (is_falling(gs, e->x, e->y, idx)) return DIR_DOWN;

    int target_x = gs->player.x;
    int target_y = gs->player.y;
    bool player_in_hole = (gs->map[target_x][target_y] == TILE_DUG_HOLE);
    if (player_in_hole && target_y > 0) {
        target_y--;
    }

    if (e->x == target_x && e->y == target_y) return DIR_NONE;

    bool just_escaped = (e->respawn_timer > 0);

    /* Przeszukiwanie BFS po całej planszy (30x17) w celu znalezienia najkrótszej drogi */
    int qx[MAP_W * MAP_H];
    int qy[MAP_W * MAP_H];
    int first_dir[MAP_W][MAP_H];
    bool visited[MAP_W][MAP_H];

    for (int x = 0; x < MAP_W; x++) {
        for (int y = 0; y < MAP_H; y++) {
            visited[x][y] = false;
            first_dir[x][y] = DIR_NONE;
        }
    }

    int head = 0, tail = 0;
    qx[tail] = e->x;
    qy[tail] = e->y;
    visited[e->x][e->y] = true;
    tail++;

    int best_fallback_dir = DIR_NONE;
    int best_dist = 9999;

    const int dirs[4] = {DIR_LEFT, DIR_RIGHT, DIR_UP, DIR_DOWN};
    const int ddx[4]  = {-1, 1, 0, 0};
    const int ddy[4]  = {0, 0, -1, 1};

    while (head < tail) {
        int cx = qx[head];
        int cy = qy[head];
        head++;

        if (cx == target_x && cy == target_y) {
            return first_dir[cx][cy];
        }

        /* Zapamiętaj kierunek prowadzący najbliżej gracza, gdyby pełna droga była zablokowana */
        if (first_dir[cx][cy] != DIR_NONE) {
            int dist = abs(cx - target_x) + abs(cy - target_y) * 2;
            if (dist < best_dist) {
                best_dist = dist;
                best_fallback_dir = first_dir[cx][cy];
            }
        }

        /* Jeśli pole jest w powietrzu, jedyną fizyczną drogą jest spadanie w dół */
        if (!is_tile_supported(gs, cx, cy)) {
            int ny = cy + 1;
            if (ny < MAP_H && !visited[cx][ny]) {
                bool hole_trap = (just_escaped && gs->map[cx][ny] == TILE_DUG_HOLE &&
                                  !(player_in_hole && cx == gs->player.x && ny == gs->player.y));
                if (!hole_trap) {
                    visited[cx][ny] = true;
                    first_dir[cx][ny] = (first_dir[cx][cy] == DIR_NONE) ? DIR_DOWN : first_dir[cx][cy];
                    qx[tail] = cx;
                    qy[tail] = ny;
                    tail++;
                }
            }
            continue;
        }

        for (int k = 0; k < 4; k++) {
            int d = dirs[k];
            int nx = cx + ddx[k];
            int ny = cy + ddy[k];

            if (nx < 0 || nx >= MAP_W || ny < 0 || ny >= MAP_H || visited[nx][ny]) continue;
            if (!can_move(gs, cx, cy, d)) continue;

            /* Dla pierwszego kroku sprawdź kolizję z innymi strażnikami */
            if (cx == e->x && cy == e->y) {
                bool blocked = (d == DIR_DOWN && gs->map[nx][ny] == TILE_DUG_HOLE)
                               ? has_trapped_enemy(gs, nx, ny)
                               : is_enemy_at(gs, nx, ny, idx);
                if (blocked) continue;
            }

            /* Tuż po wyjściu z dziury omijaj wejście na otwarte dziury, aby nie wpaść ponownie */
            if (just_escaped) {
                bool is_player_hole = (player_in_hole && nx == gs->player.x &&
                                       (ny == gs->player.y || ny + 1 == gs->player.y));
                bool step_in_hole = (gs->map[nx][ny] == TILE_DUG_HOLE) ||
                                    (ny + 1 < MAP_H && gs->map[nx][ny + 1] == TILE_DUG_HOLE);
                if (step_in_hole && !is_player_hole) continue;
            }

            visited[nx][ny] = true;
            first_dir[nx][ny] = (first_dir[cx][cy] == DIR_NONE) ? d : first_dir[cx][cy];
            qx[tail] = nx;
            qy[tail] = ny;
            tail++;
        }
    }

    return best_fallback_dir;
}



static void apply_step(Entity *e) {
    if (e->dir == DIR_LEFT) e->x--;
    else if (e->dir == DIR_RIGHT) e->x++;
    else if (e->dir == DIR_UP) e->y--;
    else if (e->dir == DIR_DOWN) e->y++;
    e->sub_step = 0; e->dir = DIR_NONE;
}

static void respawn_enemy(GameState *gs, Entity *e, int idx) {
    for (int y = 0; 4 > y; y++) {
        for (int t = 0; 30 > t; t++) {
            int rx = rand() % MAP_W;
            if (gs->map[rx][y] == TILE_EMPTY && !is_enemy_at(gs, rx, y, idx) &&
                !(gs->player.x == rx && gs->player.y == y)) {
                e->x = rx; e->y = y; e->dir = DIR_NONE;
                e->sub_step = e->trap_timer = e->respawn_timer = 0;
                e->has_gold = false; e->active = true;
                play_sfx(SFX_REBORN);
                return;
            }
        }
    }
}

static bool is_physically_supported(GameState *gs, int x, int y) {
    if (y >= MAP_H - 1) return true;
    uint8_t c = gs->map[x][y];
    if (c == TILE_LADDER || c == TILE_ROPE) return true;
    uint8_t b = gs->map[x][y + 1];
    if (b == TILE_BRICK || b == TILE_SOLID || b == TILE_LADDER) return true;
    if (b == TILE_DUG_HOLE && has_trapped_enemy(gs, x, y + 1)) return true;
    return false;
}


void update_game(GameState *gs, int input_dir) {
    if (gs->player.dig_timer > 0) {
        gs->player.dig_timer--;
        input_dir = DIR_NONE;
    }
   
    if (gs->player.dir != DIR_NONE) {
        int step_inc = (input_dir == DIR_DIG_LEFT || input_dir == DIR_DIG_RIGHT) ? 2 : 1;
        gs->player.sub_step += step_inc;
        if (gs->player.sub_step >= 4) apply_step(&gs->player);
    }

    if (gs->player.dir == DIR_NONE) {
        int px = gs->player.x, py = gs->player.y;
        bool is_rope_drop = (gs->map[px][py] == TILE_ROPE && input_dir == DIR_DOWN && can_move(gs, px, py, DIR_DOWN));

        if (is_falling(gs, px, py, -1) || is_rope_drop) {
            if (!gs->player.was_falling) { play_sfx(SFX_FALL); gs->player.was_falling = true; }
            gs->player.dir = DIR_DOWN;
        } else {
            if (gs->player.was_falling) { play_sfx(SFX_DOWN); gs->player.was_falling = false; }
            if (input_dir == DIR_DIG_LEFT || input_dir == DIR_DIG_RIGHT) {
                dig_hole(gs, input_dir);
            } else if (input_dir != DIR_NONE) {
                /* Wspomaganie trafiania w drabinę przy wciskaniu GÓRA / DÓŁ */
                if (input_dir == DIR_UP && !can_move(gs, px, py, DIR_UP)) {
                    if (px > 0 && can_move(gs, px, py, DIR_LEFT) && can_move(gs, px - 1, py, DIR_UP)) {
                        input_dir = DIR_LEFT;
                    } else if (MAP_W > px + 1 && can_move(gs, px, py, DIR_RIGHT) && can_move(gs, px + 1, py, DIR_UP)) {
                        input_dir = DIR_RIGHT;
                    }
                } else if (input_dir == DIR_DOWN && !can_move(gs, px, py, DIR_DOWN)) {
                    if (px > 0 && can_move(gs, px, py, DIR_LEFT) && can_move(gs, px - 1, py, DIR_DOWN) &&
                        MAP_H > py + 1 && gs->map[px - 1][py + 1] == TILE_LADDER) {
                        input_dir = DIR_LEFT;
                    } else if (MAP_W > px + 1 && can_move(gs, px, py, DIR_RIGHT) && can_move(gs, px + 1, py, DIR_DOWN) &&
                               MAP_H > py + 1 && gs->map[px + 1][py + 1] == TILE_LADDER) {
                        input_dir = DIR_RIGHT;
                    }
                }

                if (can_move(gs, px, py, input_dir)) {
                    gs->player.dir = input_dir;
                    if (input_dir == DIR_LEFT || input_dir == DIR_RIGHT) gs->player.last_dir = input_dir;
                }
            }
        }
    }



    if (gs->player.sub_step == 0 && gs->map[gs->player.x][gs->player.y] == TILE_GOLD) {
        gs->map[gs->player.x][gs->player.y] = TILE_EMPTY;
        gs->gold_remaining--; gs->score += 250; play_sfx(SFX_GOLD);
        if (gs->gold_remaining == 0 && !gs->exit_revealed) {
            gs->exit_revealed = true; play_sfx(SFX_LADDER);
            for (int x = 0; MAP_W > x; x++)
                for (int y = 0; MAP_H > y; y++)
                    if (gs->map[x][y] == TILE_EXIT_LADDER) gs->map[x][y] = TILE_LADDER;
        }
    }

    if (gs->exit_revealed && gs->player.y == 0 && gs->player.sub_step == 0) {
        gs->level++; gs->score += 1000;
        play_sfx(SFX_ENDGAME1 + (rand() % 3));
        if (!load_level(gs, gs->level)) { gs->level = 1; load_level(gs, 1); }
        save_progress(gs);
        return;
    }

    static int etick = 0;
    if (++etick % 2 == 0) {
        for (int i = 0; gs->enemy_count > i; i++) {
            Entity *e = &gs->enemies[i];
            if (!e->active) {
                if (e->respawn_timer > 0 && --e->respawn_timer == 0) {
                    respawn_enemy(gs, e, i);
                }
                continue;
            }
            if (e->respawn_timer > 0) e->respawn_timer--;
            
            if (e->trap_timer > 0) {
                /* Jeśli dziura zasklepiła się zanim strażnik zdążył wyjść -> zakop go */
                if (gs->map[e->x][e->y] == TILE_BRICK) {
                    gs->score += 75;
                    play_sfx(SFX_TRAP);
                    e->active = false;
                    e->respawn_timer = 20;
                    continue;
                }
                /* Tuż przed rozpoczęciem podciągania (klatka 9) sprawdź, czy wyjście jest wolne */
                if (e->trap_timer == 9 && e->y > 0 && is_enemy_at(gs, e->x, e->y - 1, i)) {
                    continue;
                }
                if (--e->trap_timer == 0 && e->y > 0) {
                    e->y--;
                    e->sub_step = 0;
                    e->respawn_timer = 16;

                    /* Wybierz kierunek ucieczki w bok w stronę gracza, aby nie wpaść z powrotem */
                    int pref = (e->x >= gs->player.x) ? DIR_LEFT : DIR_RIGHT;
                    int alt  = (pref == DIR_LEFT) ? DIR_RIGHT : DIR_LEFT;
                    int dx_p = (pref == DIR_LEFT) ? -1 : 1;
                    int dx_a = (alt == DIR_LEFT) ? -1 : 1;

                    if (can_move(gs, e->x, e->y, pref) && !is_enemy_at(gs, e->x + dx_p, e->y, i)) {
                        e->dir = e->last_dir = pref;
                    } else if (can_move(gs, e->x, e->y, alt) && !is_enemy_at(gs, e->x + dx_a, e->y, i)) {
                        e->dir = e->last_dir = alt;
                    } else {
                        e->dir = DIR_NONE;
                    }
                }
                continue;
            }


            if (e->dir == DIR_NONE) {
                int ed = compute_enemy_dir(gs, e, i);
                bool down_blk = (e->y + 1 < MAP_H && gs->map[e->x][e->y + 1] == TILE_DUG_HOLE)
                                ? has_trapped_enemy(gs, e->x, e->y + 1)
                                : is_enemy_at(gs, e->x, e->y + 1, i);
                bool blk = (ed == DIR_LEFT && is_enemy_at(gs, e->x - 1, e->y, i)) ||
                           (ed == DIR_RIGHT && is_enemy_at(gs, e->x + 1, e->y, i)) ||
                           (ed == DIR_UP && is_enemy_at(gs, e->x, e->y - 1, i)) ||
                           (ed == DIR_DOWN && down_blk);
                if (ed != DIR_NONE && !blk) {
                    e->dir = ed;
                    if (ed == DIR_LEFT || ed == DIR_RIGHT) e->last_dir = ed;
                } else if (g_ai_modern && is_physically_supported(gs, e->x, e->y)) {
                    int alt_d = (e->last_dir == DIR_LEFT) ? DIR_LEFT : DIR_RIGHT;
                    int alt_step = (alt_d == DIR_LEFT) ? -1 : 1;
                    if (can_move(gs, e->x, e->y, alt_d) && !is_enemy_at(gs, e->x + alt_step, e->y, i)) {
                        e->dir = alt_d;
                    }
                }
            }


            bool moved = false;
            if (e->dir != DIR_NONE) {
                int nx = e->x + (e->dir == DIR_LEFT ? -1 : (e->dir == DIR_RIGHT ? 1 : 0));
                int ny = e->y + (e->dir == DIR_UP ? -1 : (e->dir == DIR_DOWN ? 1 : 0));
                bool target_occ = (e->dir == DIR_DOWN && gs->map[nx][ny] == TILE_DUG_HOLE)
                                  ? has_trapped_enemy(gs, nx, ny)
                                  : is_enemy_at(gs, nx, ny, i);
                if (target_occ || gs->map[nx][ny] == TILE_BRICK || gs->map[nx][ny] == TILE_SOLID) {
                    e->dir = DIR_NONE;
                    e->sub_step = 0;
                } else if (++e->sub_step >= 4) {
                    apply_step(e);
                    moved = true;
                }
            }


            if (moved) {
                if (!e->has_gold && gs->map[e->x][e->y] == TILE_GOLD) {
                    gs->map[e->x][e->y] = TILE_EMPTY; e->has_gold = true; play_sfx(SFX_CATCH);
                } else if (e->has_gold && gs->map[e->x][e->y] == TILE_EMPTY &&
                           MAP_H > e->y + 1 &&
                           (gs->map[e->x][e->y + 1] == TILE_BRICK || gs->map[e->x][e->y + 1] == TILE_SOLID) &&
                           (can_move(gs, e->x, e->y, DIR_LEFT) || can_move(gs, e->x, e->y, DIR_RIGHT))) {
                    int drop_chance = (gs->gold_remaining <= 2) ? 10 : 22;
                    if (rand() % drop_chance == 0) {
                        gs->map[e->x][e->y] = TILE_GOLD; e->has_gold = false; play_sfx(SFX_DROP_GOLD);
                    }
                }
                if (gs->map[e->x][e->y] == TILE_DUG_HOLE && e->trap_timer == 0) {
                    e->trap_timer = 30; gs->score += 75;
                    if (e->has_gold && e->y > 0 && gs->map[e->x][e->y - 1] == TILE_EMPTY) {
                        gs->map[e->x][e->y - 1] = TILE_GOLD; e->has_gold = false; play_sfx(SFX_DROP_GOLD);
                    }
                }
            }

        }
    }

        /* Twarde zabezpieczenie przed nałożeniem się dwóch strażników (poziomo i pionowo na drabinie) */
        for (int i = 0; gs->enemy_count > i; i++) {
            if (!gs->enemies[i].active) continue;
            for (int j = i + 1; gs->enemy_count > j; j++) {
                if (!gs->enemies[j].active) continue;
                if (gs->enemies[i].x == gs->enemies[j].x && gs->enemies[i].y == gs->enemies[j].y) {
                    int rx = gs->enemies[j].x, ry = gs->enemies[j].y;
                    if (rx > 0 && can_move(gs, rx, ry, DIR_LEFT) && !is_enemy_at(gs, rx - 1, ry, j)) {
                        gs->enemies[j].x--;
                    } else if (MAP_W > rx + 1 && can_move(gs, rx, ry, DIR_RIGHT) && !is_enemy_at(gs, rx + 1, ry, j)) {
                        gs->enemies[j].x++;
                    } else if (ry > 0 && can_move(gs, rx, ry, DIR_UP) && !is_enemy_at(gs, rx, ry - 1, j)) {
                        gs->enemies[j].y--;
                    } else if (MAP_H > ry + 1 && can_move(gs, rx, ry, DIR_DOWN) && !is_enemy_at(gs, rx, ry + 1, j)) {
                        gs->enemies[j].y++;
                    }
                    gs->enemies[j].dir = DIR_NONE;
                    gs->enemies[j].sub_step = 0;
                }
            }
        }

    for (int i = 0; MAX_HOLES > i; i++) {
        if (gs->holes[i].active && --gs->holes[i].timer <= 0) {
            int hx = gs->holes[i].x, hy = gs->holes[i].y;
            gs->map[hx][hy] = TILE_BRICK; gs->holes[i].active = false;
            if (gs->player.x == hx && gs->player.y == hy) {
                gs->lives--; play_sfx(SFX_DEAD); load_level(gs, gs->level); return;
            }
            for (int j = 0; gs->enemy_count > j; j++) {
                if (gs->enemies[j].active && gs->enemies[j].x == hx && gs->enemies[j].y == hy) {
                    gs->score += 75;
                    play_sfx(SFX_TRAP);
                    gs->enemies[j].active = false;
                    gs->enemies[j].respawn_timer = 20;
                }
            }
        }
    }

    int px4 = gs->player.x * 4 + (gs->player.dir == DIR_RIGHT ? gs->player.sub_step :
                                  (gs->player.dir == DIR_LEFT ? -gs->player.sub_step : 0));
    int py4 = gs->player.y * 4 + (gs->player.dir == DIR_DOWN ? gs->player.sub_step :
                                  (gs->player.dir == DIR_UP ? -gs->player.sub_step : 0));

    for (int i = 0; gs->enemy_count > i; i++) {
        Entity *e = &gs->enemies[i];
        if (!e->active || e->trap_timer > 8) continue;
        int ex4 = e->x * 4 + (e->dir == DIR_RIGHT ? e->sub_step :
                              (e->dir == DIR_LEFT ? -e->sub_step : 0));
        int ey4 = e->y * 4 + (e->dir == DIR_DOWN ? e->sub_step :
                              (e->dir == DIR_UP ? -e->sub_step : 0));
        if (e->trap_timer > 0)
            ey4 = e->y * 4 - (9 - e->trap_timer) / 2;
        if ((e->x == gs->player.x && e->y == gs->player.y) ||
            (abs(px4 - ex4) <= 2 && abs(py4 - ey4) <= 2)) {
            gs->lives--; play_sfx(SFX_DEAD);
            if (gs->lives <= 0) { gs->lives = 5; gs->score = 0; gs->level = 1; }
            load_level(gs, gs->level); return;
        }
    }
}
