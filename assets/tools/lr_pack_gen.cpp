#include <iostream>
#include <fstream>
#include <vector>
#include <queue>
#include <string>
#include <algorithm>
#include <cstdlib>
#include <ctime>

using namespace std;

const int COLS = 30;
const int ROWS = 17;

enum Tile : unsigned char {
    EMPTY  = 0,
    BRICK  = 1,
    SOLID  = 2,
    LADDER = 3,
    BAR    = 4,
    PLAYER = 5,
    GUARD  = 6,
    GOLD   = 7,
    ESCAPE = 8,
    TRAP   = 9
};

struct Config {
    int numLevels  = 10;
    int baseGold   = 10;
    int baseGuards = 3;
    string outFile = "levels.bin";
    unsigned int seed = 0;
    bool hasSeed   = false;
};

void PrintHelp(const char* prog) {
    cout << "Generator poziomow Lode Runner (30x17, format BIN OS/2)\n\n"
         << "Uzycie:\n"
         << "  " << prog << " [opcje]\n\n"
         << "Opcje:\n"
         << "  -n <liczba>   Ilosc plansz do wygenerowania (domyslnie: 10)\n"
         << "  -g <liczba>   Poczatkowa ilosc zlota (domyslnie: 10)\n"
         << "  -e <liczba>   Poczatkowa ilosc straznikow (domyslnie: 3)\n"
         << "  -o <plik>     Nazwa pliku wyjsciowego (domyslnie: levels.bin)\n"
         << "  -s <ziarno>   Ziarno generatora losowego (opcjonalnie)\n"
         << "  -h, --help    Wyswietla te pomoc\n\n"
         << "Uruchomienie bez argumentow uruchamia tryb interaktywny.\n";
}

int AskDefault(const string& prompt, int defVal) {
    cout << prompt << " [" << defVal << "]: ";
    string line;
    if (!getline(cin, line) || line.empty()) return defVal;
    try {
        int v = stoi(line);
        return (v > 0) ? v : defVal;
    } catch (...) {
        return defVal;
    }
}

string AskDefaultStr(const string& prompt, const string& defVal) {
    cout << prompt << " [" << defVal << "]: ";
    string line;
    if (!getline(cin, line) || line.empty()) return defVal;
    return line;
}

void PrintPreview(const vector<vector<Tile>>& g) {
    const char sym[] = " #@H-&0$SX";
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            cout << sym[g.at(r).at(c)];
        }
        cout << "\n";
    }
}
bool IsPassable(Tile t) {
    return (t != BRICK && t != SOLID);
}

bool IsClimbable(Tile t) {
    return (t == LADDER || t == ESCAPE);
}

bool IsSupport(Tile t) {
    return (t == BRICK || t == SOLID ||
            t == LADDER || t == ESCAPE);
}

vector<vector<bool>> GetReachableMap(const vector<vector<Tile>>& g,
                                     int startR, int startC) {
    vector<vector<bool>> vis(ROWS, vector<bool>(COLS, false));
    queue<pair<int, int>> q;

    vis.at(startR).at(startC) = true;
    q.push({startR, startC});

    auto push = [&](int r, int c) {
        if (r >= 0 && r < ROWS && c >= 0 && c < COLS &&
            !vis.at(r).at(c) && IsPassable(g.at(r).at(c))) {
            vis.at(r).at(c) = true;
            q.push({r, c});
        }
    };

    while (!q.empty()) {
        int r = q.front().first;
        int c = q.front().second;
        q.pop();

        Tile cur = g.at(r).at(c);
        bool supported = IsClimbable(cur) || (cur == BAR) ||
            (r + 1 < ROWS && IsSupport(g.at(r + 1).at(c)));

        if (!supported) {
            if (r + 1 < ROWS && IsPassable(g.at(r + 1).at(c))) {
                push(r + 1, c);
            }
            continue;
        }

        push(r, c - 1);
        push(r, c + 1);

        if (IsClimbable(cur)) {
            push(r - 1, c);
        }
        if (r + 1 < ROWS && IsPassable(g.at(r + 1).at(c))) {
            push(r + 1, c);
        }
        if (r + 1 < ROWS) {
            if (c - 1 >= 0 && IsPassable(g.at(r).at(c - 1)) &&
                g.at(r + 1).at(c - 1) == BRICK) {
                push(r + 1, c - 1);
            }
            if (c + 1 < COLS && IsPassable(g.at(r).at(c + 1)) &&
                g.at(r + 1).at(c + 1) == BRICK) {
                push(r + 1, c + 1);
            }
        }
    }
    return vis;
}

// Dobiera miejsca na pulapki proporcjonalnie do ukladu platform
void PlaceAdaptiveTraps(vector<vector<Tile>>& g, double diff) {
    vector<pair<int, int>> candidates;
    int brickTotal = 0;

    for (int r : {3, 6, 9, 13}) {
        for (int c = 1; c < COLS - 1; c++) {
            if (g.at(r).at(c) == BRICK) {
                brickTotal++;
                bool clearAbove = (g.at(r - 1).at(c) == EMPTY);
                bool clearBelow = (g.at(r + 1).at(c) == EMPTY);
                if (clearAbove && clearBelow) {
                    candidates.push_back({r, c});
                }
            }
        }
    }

    if (candidates.empty() || brickTotal == 0) return;

    double ratio = 0.04 + diff * 0.11; // od 4% do 15% cegiel platform
    int targetTraps = static_cast<int>(brickTotal * ratio);
    targetTraps = min(targetTraps, static_cast<int>(candidates.size()));

    random_shuffle(candidates.begin(), candidates.end());

    int placed = 0;
    for (auto& p : candidates) {
        if (placed >= targetTraps) break;
        int r = p.first;
        int c = p.second;
        // Nie stawiamy dwoch pulapek bezposrednio obok siebie
        if (g.at(r).at(c - 1) == TRAP || g.at(r).at(c + 1) == TRAP) {
            continue;
        }
        g.at(r).at(c) = TRAP;
        placed++;
    }
}
vector<vector<Tile>> BuildLevel(int baseGold, int baseGuards,
                                int levelIdx, int totalLevels) {
    double diff = (totalLevels > 1)
        ? static_cast<double>(levelIdx) / (totalLevels - 1)
        : 0.0;

    int wantedGold   = baseGold + (levelIdx * 2) / 3;
    int wantedGuards = min(8, baseGuards + levelIdx / 3);
    int solidPct     = 4 + static_cast<int>(diff * 14);
    int safeDist     = max(4, 8 - static_cast<int>(diff * 4));

    for (int attempt = 0; attempt < 2000; attempt++) {
        vector<vector<Tile>> g(ROWS, vector<Tile>(COLS, EMPTY));

        // Dolna podloga zawsze z cegiel do kopania
        for (int c = 0; c < COLS; c++) {
            g.at(ROWS - 1).at(c) = BRICK;
        }

        // Platformy na poziomach y = 3, 6, 9, 13
        int floors[] = {3, 6, 9, 13};
        for (int f : floors) {
            int c = 0;
            while (c < COLS) {
                int len = 4 + rand() % 7;
                for (int k = 0; k < len && c < COLS; k++, c++) {
                    g.at(f).at(c) =
                        (rand() % 100 < solidPct) ? SOLID : BRICK;
                }
                c += 1 + rand() % 3;
            }
        }

        // Drabiny laczace pietra
        int allFloors[] = {3, 6, 9, 13, 16};
        for (int i = 0; i < 4; i++) {
            int topY = allFloors[i];
            int botY = allFloors[i + 1];
            int ladders = (diff < 0.4) ? 3
                        : ((diff < 0.8) ? 2 : 1 + rand() % 2);
            int placed = 0;
            for (int t = 0; t < 50 && placed < ladders; t++) {
                int col = 1 + rand() % (COLS - 2);
                if (g.at(topY).at(col) == LADDER ||
                    g.at(topY).at(col - 1) == LADDER ||
                    g.at(topY).at(col + 1) == LADDER) continue;

                for (int y = topY; y < botY; y++) {
                    g.at(y).at(col) = LADDER;
                }
                if (botY < ROWS - 1) g.at(botY).at(col) = BRICK;
                placed++;
            }
        }

        if (attempt >= 1000) {
            int safeCol = 3 + rand() % (COLS - 6);
            for (int y = 3; y < ROWS - 1; y++) {
                g.at(y).at(safeCol) = LADDER;
            }
        }

        // Drazki poziome (-)
        for (int y : {2, 5, 8, 12}) {
            int startC = 2 + rand() % (COLS - 10);
            int len = 4 + rand() % 6;
            for (int c = startC; c < startC + len && c < COLS; c++) {
                if (g.at(y).at(c) == EMPTY &&
                    g.at(y + 1).at(c) == EMPTY) {
                    g.at(y).at(c) = BAR;
                }
            }
        }

        // Ukryta drabina wyjsciowa (S) na samej gorze
        int exitCol = 2 + rand() % (COLS - 4);
        if (g.at(3).at(exitCol) == LADDER ||
            g.at(3).at(exitCol - 1) == LADDER ||
            g.at(3).at(exitCol + 1) == LADDER) continue;

        for (int y = 0; y < 3; y++) {
            g.at(y).at(exitCol) = ESCAPE;
        }
        g.at(3).at(exitCol)     = BRICK;
        g.at(3).at(exitCol - 1) = BRICK;

        // Przerwa przy lewej krawedzi (zapobiega sygnaturze czcionki TeX)
        g.at(13).at(0) = EMPTY;
        g.at(13).at(1) = EMPTY;

        // Dopasowanie liczby pulapek do wygenerowanych platform
        PlaceAdaptiveTraps(g, diff);

        // Wyszukanie stabilnych pol na platformach
        vector<pair<int, int>> allSpots;
        for (int r = 1; r < ROWS - 1; r++) {
            for (int c = 0; c < COLS; c++) {
                if (g.at(r).at(c) == EMPTY &&
                    IsSupport(g.at(r + 1).at(c))) {
                    allSpots.push_back({r, c});
                }
            }
        }
        if (allSpots.empty()) continue;

        auto pPos = allSpots.at(rand() % allSpots.size());
        auto vis = GetReachableMap(g, pPos.first, pPos.second);

        if (!vis.at(0).at(exitCol)) continue;

        vector<pair<int, int>> spots;
        for (auto& s : allSpots) {
            if (s != pPos && vis.at(s.first).at(s.second)) {
                spots.push_back(s);
            }
        }

        // Dopasowanie liczby straznikow do wielkosci osiagalnych platform
        int maxItems = static_cast<int>(spots.size());
        int layoutCap = max(1, maxItems / 16);
        int curGuards = min({wantedGuards, layoutCap, 8});
        int curGold   = min(wantedGold, maxItems - curGuards);
        if (curGold < 1) continue;

        g.at(pPos.first).at(pPos.second) = PLAYER;

        // Rozkladanie straznikow z preferencja roznych pieter
        vector<int> usedRows;
        for (int i = 0; i < curGuards; i++) {
            int bestIdx = -1;
            for (int t = 0; t < 200 && !spots.empty(); t++) {
                int idx = rand() % spots.size();
                auto p = spots.at(idx);
                int dist = abs(p.first - pPos.first) +
                           abs(p.second - pPos.second);
                if (dist < safeDist) continue;
                bestIdx = idx;
                bool rowTaken = find(usedRows.begin(), usedRows.end(),
                                     p.first) != usedRows.end();
                if (!rowTaken) break;
            }
            if (bestIdx < 0) bestIdx = rand() % spots.size();
            auto gPos = spots.at(bestIdx);
            spots.erase(spots.begin() + bestIdx);
            usedRows.push_back(gPos.first);
            g.at(gPos.first).at(gPos.second) = GUARD;
        }

        for (int i = 0; i < curGold; i++) {
            int idx = rand() % spots.size();
            auto zPos = spots.at(idx);
            spots.erase(spots.begin() + idx);
            g.at(zPos.first).at(zPos.second) = GOLD;
        }

        return g;
    }

    vector<vector<Tile>> fallback(ROWS, vector<Tile>(COLS, EMPTY));
    for (int c = 0; c < COLS; c++) fallback.at(ROWS - 1).at(c) = BRICK;
    for (int y = 0; y < ROWS - 1; y++) fallback.at(y).at(15) = ESCAPE;
    fallback.at(ROWS - 2).at(2)  = PLAYER;
    fallback.at(ROWS - 2).at(22) = GUARD;
    fallback.at(ROWS - 2).at(10) = GOLD;
    return fallback;
}

void WriteLevelPacked(ofstream& out, const vector<vector<Tile>>& g) {
    vector<vector<unsigned char>> buf(17, vector<unsigned char>(30, 0));
    for (int r = 0; r < ROWS; r++) {
        int bufRow = 16 - r;
        for (int c = 0; c < COLS; c++) {
            buf.at(bufRow).at(c) = g.at(r).at(c) & 0x0F;
        }
    }
    for (int pairIdx = 0; pairIdx < 15; pairIdx++) {
        int colLeft  = pairIdx * 2;
        int colRight = pairIdx * 2 + 1;
        for (int r = 0; r < 17; r++) {
            unsigned char high = (buf.at(r).at(colLeft) & 0x0F) << 4;
            unsigned char low  = buf.at(r).at(colRight) & 0x0F;
            out.put(static_cast<char>(high | low));
        }
    }
    out.put(static_cast<char>(0xFF));
}

int main(int argc, char* argv[]) {
    Config cfg;

    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            string arg = *(argv + i);
            if (arg == "-h" || arg == "--help") {
                PrintHelp(*(argv + 0));
                return 0;
            } else if (arg == "-n" && i + 1 < argc) {
                cfg.numLevels = max(1, atoi(*(argv + (++i))));
            } else if (arg == "-g" && i + 1 < argc) {
                cfg.baseGold = max(1, atoi(*(argv + (++i))));
            } else if (arg == "-e" && i + 1 < argc) {
                cfg.baseGuards = max(1, atoi(*(argv + (++i))));
            } else if (arg == "-o" && i + 1 < argc) {
                cfg.outFile = *(argv + (++i));
            } else if (arg == "-s" && i + 1 < argc) {
                cfg.seed = static_cast<unsigned int>(
                    strtoul(*(argv + (++i)), nullptr, 10));
                cfg.hasSeed = true;
            } else {
                cerr << "Nieznana opcja: " << arg << "\n";
                PrintHelp(*(argv + 0));
                return 1;
            }
        }
    } else {
        cfg.numLevels  = AskDefault("Ilosc plansz", 10);
        cfg.baseGold   = AskDefault("Poczatkowa ilosc zlota", 10);
        cfg.baseGuards = AskDefault("Poczatkowa ilosc straznikow", 3);
        cfg.outFile    = AskDefaultStr("Nazwa pliku wyjsciowego", "levels.bin");
    }

    if (cfg.outFile.size() < 4 ||
        cfg.outFile.substr(cfg.outFile.size() - 4) != ".bin") {
        cfg.outFile += ".bin";
    }

    if (!cfg.hasSeed) {
        cfg.seed = static_cast<unsigned int>(time(nullptr));
    }
    srand(cfg.seed);

    ofstream out(cfg.outFile.c_str(), ios::binary | ios::trunc);
    if (!out) {
        cerr << "Nie mozna utworzyc pliku: " << cfg.outFile << "\n";
        return 1;
    }

    for (int i = 0; i < cfg.numLevels; i++) {
        auto lvl = BuildLevel(cfg.baseGold, cfg.baseGuards,
                              i, cfg.numLevels);
        WriteLevelPacked(out, lvl);
        if (i == 0 || i == cfg.numLevels - 1) {
            cout << "\nPodglad planszy nr " << (i + 1) << ":\n";
            PrintPreview(lvl);
        }
    }

    out.close();
    cout << "\nZapisano " << cfg.numLevels << " plansz ("
         << cfg.numLevels * 256 << " bajtow) do: " << cfg.outFile
         << " [seed: " << cfg.seed << "]\n";
    return 0;
}
