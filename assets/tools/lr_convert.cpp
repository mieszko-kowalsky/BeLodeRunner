#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <algorithm>
#include <cctype>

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

enum FileFmt { FMT_BIN, FMT_JSON, FMT_ASCII };

Tile CharToTile(char ch) {
    switch (ch) {
        case ' ': case '.':           return EMPTY;
        case '#': case 'B': case 'b': return BRICK;
        case '@': case '%':           return SOLID;
        case 'H': case 'h':           return LADDER;
        case '-': case '~': case '_': return BAR;
        case '&': case 'P': case 'p': return PLAYER;
        case '0': case 'G': case 'g': return GUARD;
        case '$': case '*':           return GOLD;
        case 'S': case 's': case 'E': return ESCAPE;
        case 'X': case 'x': case '?': return TRAP;
        default:                      return EMPTY;
    }
}

char TileToChar(Tile t) {
    const char sym[] = " #@H-&0$SX";
    unsigned char idx = static_cast<unsigned char>(t);
    return (idx <= 9) ? sym[idx] : ' ';
}

bool HasExt(const string& name, const string& ext) {
    if (name.size() < ext.size()) return false;
    string tail = name.substr(name.size() - ext.size());
    for (char& c : tail) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    return tail == ext;
}

bool IsLevelLine(const string& s) {
    if (s.size() < 20 || s.size() > 32) return false;
    int valid = 0;
    for (char c : s) {
        if (string(" .#B@%H-~_&P0G$*SsEXx?").find(c) != string::npos) {
            valid++;
        }
    }
    return valid == static_cast<int>(s.size());
}

void PrintHelp(const char* progName) {
    cout << "Uniwersalny konwerter poziomow Lode Runner (BIN <-> JSON <-> ASCII)\n\n"
         << "Uzycie:\n"
         << "  " << progName << " <plik_wejsciowy> <plik_wyjsciowy>\n\n"
         << "Obslugiwane kierunki (rozpoznawane po rozszerzeniu):\n"
         << "  " << progName << " wejscie.json wyjscie.bin   (JSON  -> BIN)\n"
         << "  " << progName << " wejscie.txt  wyjscie.bin   (ASCII -> BIN)\n"
         << "  " << progName << " wejscie.bin  wyjscie.json  (BIN   -> JSON)\n"
         << "  " << progName << " wejscie.bin  wyjscie.txt   (BIN   -> ASCII)\n"
         << "  " << progName << " wejscie.json wyjscie.txt   (JSON  -> ASCII)\n"
         << "  " << progName << " wejscie.txt  wyjscie.json  (ASCII -> JSON)\n\n"
         << "Legenda znakow:\n"
         << "  ' ' puste pole     '#' cegla (kopalna)   '@' lity blok\n"
         << "  'H' drabina        '-' lina / drazek     '&' gracz\n"
         << "  '0' straznik       '$' zloto             'S' drabina wyjscia\n"
         << "  'X' zapadnia\n";
}
vector<vector<Tile>> NormalizeGrid(const vector<string>& raw) {
    vector<vector<Tile>> g(ROWS, vector<Tile>(COLS, EMPTY));
    int h = min(ROWS, static_cast<int>(raw.size()));
    if (h == 0) return g;

    int w = min(COLS, static_cast<int>(raw.at(0).size()));
    int colOffset = (COLS - w) / 2;

    bool hasBottomFloor = false;
    for (char c : raw.at(h - 1)) {
        Tile t = CharToTile(c);
        if (t == BRICK || t == SOLID) {
            hasBottomFloor = true;
            break;
        }
    }

    int rowOffset = (h == 16 && hasBottomFloor) ? 1 : 0;

    for (int r = 0; r < h && (r + rowOffset) < ROWS; r++) {
        for (int c = 0; c < static_cast<int>(raw.at(r).size()) &&
                        (c + colOffset) < COLS; c++) {
            g.at(r + rowOffset).at(c + colOffset) = CharToTile(raw.at(r).at(c));
        }
    }

    if (h == 16 && !hasBottomFloor) {
        for (int c = 0; c < COLS; c++) g.at(16).at(c) = BRICK;
    } else if (rowOffset == 1) {
        Tile edgeTile = g.at(16).at(colOffset);
        if (edgeTile == BRICK || edgeTile == SOLID) {
            for (int c = 0; c < colOffset; c++) g.at(16).at(c) = edgeTile;
            for (int c = colOffset + w; c < COLS; c++) g.at(16).at(c) = edgeTile;
        }
    }
    return g;
}

vector<vector<vector<Tile>>> ParseJsonLevels(const string& content) {
    vector<string> strings;
    bool inStr = false;
    string cur;

    for (size_t i = 0; i < content.size(); i++) {
        char c = content.at(i);
        if (!inStr) {
            if (c == '"') {
                inStr = true;
                cur.clear();
            }
        } else {
            if (c == '\\' && i + 1 < content.size()) {
                char nxt = content.at(++i);
                cur += (nxt == 't') ? ' ' : nxt;
            } else if (c == '"') {
                inStr = false;
                if (IsLevelLine(cur)) strings.push_back(cur);
            } else {
                cur += c;
            }
        }
    }

    vector<vector<vector<Tile>>> levels;
    int blockH = (strings.size() % 17 == 0 &&
                  strings.size() % 16 != 0) ? 17 : 16;

    for (size_t i = 0; i + blockH <= strings.size(); i += blockH) {
        vector<string> slice(strings.begin() + i,
                             strings.begin() + i + blockH);
        levels.push_back(NormalizeGrid(slice));
    }
    return levels;
}

vector<vector<vector<Tile>>> ParseAsciiLevels(const string& content) {
    vector<vector<vector<Tile>>> levels;
    vector<string> curBlock;
    istringstream iss(content);
    string line;

    while (getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (IsLevelLine(line)) {
            curBlock.push_back(line);
            if (curBlock.size() == 17) {
                levels.push_back(NormalizeGrid(curBlock));
                curBlock.clear();
            }
        } else {
            if (curBlock.size() >= 16) {
                levels.push_back(NormalizeGrid(curBlock));
            }
            curBlock.clear();
        }
    }
    if (curBlock.size() >= 16) {
        levels.push_back(NormalizeGrid(curBlock));
    }
    return levels;
}

vector<vector<vector<Tile>>> ReadBinLevels(const string& content) {
    vector<vector<vector<Tile>>> levels;
    size_t count = content.size() / 256;

    for (size_t idx = 0; idx < count; idx++) {
        size_t base = idx * 256;
        vector<vector<unsigned char>> buf(17, vector<unsigned char>(30, 0));

        for (int pairIdx = 0; pairIdx < 15; pairIdx++) {
            int colLeft  = pairIdx * 2;
            int colRight = pairIdx * 2 + 1;
            for (int r = 0; r < 17; r++) {
                unsigned char b = static_cast<unsigned char>(
                    content.at(base + pairIdx * 17 + r)
                );
                buf.at(r).at(colLeft)  = (b >> 4) & 0x0F;
                buf.at(r).at(colRight) = b & 0x0F;
            }
        }

        vector<vector<Tile>> g(ROWS, vector<Tile>(COLS, EMPTY));
        for (int r = 0; r < ROWS; r++) {
            int bufRow = 16 - r;
            for (int c = 0; c < COLS; c++) {
                unsigned char v = buf.at(bufRow).at(c);
                g.at(r).at(c) = (v <= 9) ? static_cast<Tile>(v) : EMPTY;
            }
        }
        levels.push_back(g);
    }
    return levels;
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

void WriteJsonLevels(ofstream& out,
                     const vector<vector<vector<Tile>>>& levels) {
    out << "[\n";
    for (size_t i = 0; i < levels.size(); i++) {
        out << "  [\n";
        for (int r = 0; r < ROWS; r++) {
            out << "    \"";
            for (int c = 0; c < COLS; c++) {
                out << TileToChar(levels.at(i).at(r).at(c));
            }
            out << "\"" << (r + 1 < ROWS ? "," : "") << "\n";
        }
        out << "  ]" << (i + 1 < levels.size() ? "," : "") << "\n";
    }
    out << "]\n";
}

void WriteAsciiLevels(ofstream& out,
                      const vector<vector<vector<Tile>>>& levels) {
    for (size_t i = 0; i < levels.size(); i++) {
        out << "; Level " << (i + 1) << "\n";
        for (int r = 0; r < ROWS; r++) {
            for (int c = 0; c < COLS; c++) {
                out << TileToChar(levels.at(i).at(r).at(c));
            }
            out << "\n";
        }
        if (i + 1 < levels.size()) out << "\n";
    }
}

FileFmt DetectInputFormat(const string& name, const string& content) {
    if (HasExt(name, ".bin"))  return FMT_BIN;
    if (HasExt(name, ".json")) return FMT_JSON;
    if (HasExt(name, ".txt") || HasExt(name, ".asc")) return FMT_ASCII;

    for (char c : content) {
        if (!isspace(static_cast<unsigned char>(c))) {
            if (c == '{' || c == '[') return FMT_JSON;
            break;
        }
    }
    if (!content.empty() && content.size() % 256 == 0) {
        for (unsigned char b : content) {
            if (b < 0x0A) return FMT_BIN;
        }
    }
    return FMT_ASCII;
}

FileFmt DetectOutputFormat(const string& name) {
    if (HasExt(name, ".bin"))  return FMT_BIN;
    if (HasExt(name, ".json")) return FMT_JSON;
    return FMT_ASCII;
}

int main(int argc, char* argv[]) {
    if (argc < 3 || string(*(argv + 1)) == "-h" ||
        string(*(argv + 1)) == "--help") {
        PrintHelp(*(argv + 0));
        return (argc < 2) ? 0 : 1;
    }

    string inFile  = *(argv + 1);
    string outFile = *(argv + 2);

    ifstream in(inFile.c_str(), ios::binary);
    if (!in) {
        cerr << "Blad: nie mozna otworzyc pliku " << inFile << "\n";
        return 1;
    }

    stringstream buffer;
    buffer << in.rdbuf();
    string content = buffer.str();
    in.close();

    FileFmt inFmt  = DetectInputFormat(inFile, content);
    FileFmt outFmt = DetectOutputFormat(outFile);

    vector<vector<vector<Tile>>> levels;
    if (inFmt == FMT_BIN)       levels = ReadBinLevels(content);
    else if (inFmt == FMT_JSON) levels = ParseJsonLevels(content);
    else                        levels = ParseAsciiLevels(content);

    if (levels.empty()) {
        cerr << "Blad: nie znaleziono poprawnych plansz w pliku "
             << inFile << "!\n";
        return 1;
    }

    ios::openmode mode = ios::trunc;
    if (outFmt == FMT_BIN) mode |= ios::binary;

    ofstream out(outFile.c_str(), mode);
    if (!out) {
        cerr << "Blad: nie mozna zapisac pliku " << outFile << "\n";
        return 1;
    }

    if (outFmt == FMT_BIN) {
        for (size_t i = 0; i < levels.size(); i++) {
            WriteLevelPacked(out, levels.at(i));
        }
    } else if (outFmt == FMT_JSON) {
        WriteJsonLevels(out, levels);
    } else {
        WriteAsciiLevels(out, levels);
    }

    out.close();
    cout << "Przekonwertowano " << levels.size()
         << " plansz (" << inFile << " -> " << outFile << ").\n";
    return 0;
}
