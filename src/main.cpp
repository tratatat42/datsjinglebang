#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip> // std::get_time
#include <iostream>
#include <map>
#include <queue>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "third_party/argparse.hpp"
#include "third_party/httplib.h"
#include "third_party/json.hpp"
#include "third_party/pretty_print.hpp"
#include "third_party/rewind_viewer/rewind_viewer/colors.h"
#include "third_party/rewind_viewer/rewind_viewer/rewind_client.h"

using namespace std;
using namespace filesystem;
using namespace this_thread;
using namespace chrono;
using namespace httplib;
using namespace nlohmann;
using namespace argparse;
using namespace rewind_viewer;
using namespace rewind_viewer::colors;

#ifndef M_PI
double M_PI = acos(-1.0);
#endif

#define all(x) (x).begin(), (x).end()
#define rall(x) (x).rbegin(), (x).rend()
#define reunique(v) v.resize(unique(v.begin(), v.end()) - v.begin())
#define sz(v) ((int)(v).size())

#define vec1d(x) vector<x>
#define vec2d(x) vector<vec1d(x)>
#define vec3d(x) vector<vec2d(x)>
#define vec4d(x) vector<vec3d(x)>

#define ivec1d(x, n, v) vec1d(x)(n, v)
#define ivec2d(x, n, m, v) vec2d(x)(n, ivec1d(x, m, v))
#define ivec3d(x, n, m, k, v) vec3d(x)(n, ivec2d(x, m, k, v))
#define ivec4d(x, n, m, k, l, v) vec4d(x)(n, ivec3d(x, m, k, l, v))

#define nl "\n"

#define dbg(...) debug_out(__LINE__, #__VA_ARGS__, __VA_ARGS__)

typedef long double ld;
typedef long long ll;
typedef unsigned long long ull;
typedef pair<int, int> pii;

template <typename T> T sqr(T x) { return x * x; }
template <typename T> T abs(T x) { return x < 0 ? -x : x; }
template <typename T> T gcd(T a, T b) { return b ? gcd(b, a % b) : a; }
template <typename T> bool chmin(T &x, const T &y) {
  if (x > y) {
    x = y;
    return true;
  }
  return false;
}
template <typename T> bool chmax(T &x, const T &y) {
  if (x < y) {
    x = y;
    return true;
  }
  return false;
}

mt19937 rng(42);
mt19937_64 rngll(42);

const int INF = 1e9 + 42;
const int UNDEF = -1;
const int ANTS_LIMIT = 100;
const int ANTHILL_ATTACK = 20;
// const double EPS = 1e-9;

ostream &operator<<(ostream &os, const system_clock::time_point &tp) {
  auto tt = system_clock::to_time_t(tp);
  return os << put_time(gmtime(&tt), "%Y-%m-%d %H:%M:%S");
}

const double HEX_SIZE = 15; // Size of hexagon in pixels

vector<vector<pair<int, int>>> oddr_direction_differences = {
    // even row
    {{+1, 0}, {0, -1}, {-1, -1}, {-1, 0}, {-1, +1}, {0, +1}},
    // odd rows
    {{+1, 0}, {+1, -1}, {0, -1}, {-1, 0}, {0, +1}, {+1, +1}},
};

Client *client;

string read_auth_token(const string &file_path = "auth_token.txt") {
  ifstream fin(file_path);
  if (!fin) {
    throw runtime_error("Failed to open " + file_path);
  }
  string token;
  fin >> token;
  if (token.empty()) {
    throw runtime_error("Token is empty in " + file_path);
  }
  return token;
}

void setup_client(string server_host) {
  client = new Client(server_host);
  string token = read_auth_token();
  Headers headers = {
      {"Accept", "application/json"},
      {"Content-Type", "application/json"},
      {"X-Auth-Token", token},
  };
  client->set_default_headers(headers);
  client->set_follow_location(true);
}

void sleep_wait(system_clock::time_point next) {
  for (;;) {
    auto now = system_clock::now();
    auto delay = duration_cast<milliseconds>(next - now);
    cerr << "\r" << delay.count() << "ms";
    delay = min(delay, milliseconds(100));
    if (delay.count() <= 0) {
      break;
    }
    sleep_for(delay);
  }
  cerr << nl;
}

// Parse strings like "2025-07-12T14:30:00Z" (UTC) into a
// chrono::system_clock::time_point
static system_clock::time_point parse_iso_utc(const std::string &iso) {
  std::tm tm{};
  std::istringstream ss(iso);
  ss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
  if (ss.fail()) {
    throw std::runtime_error("Failed to parse ISO time: " + iso);
  }
#ifdef _WIN32
  time_t t = _mkgmtime(&tm); // Windows equivalent of timegm
#else
  time_t t = timegm(&tm); // POSIX
#endif
  return system_clock::from_time_t(t);
}

string register_player() {
  auto register_response = client->Post("/api/register");
  dbg(register_response->body);
  if (register_response->status != 200) {
    dbg(register_response->status);
  }
  auto register_data = json::parse(register_response->body);
  string round_name = register_data["realm"];

  double next_turn_in = register_data["nextTurn"];
  if (next_turn_in > 0) {
    cerr << "Next turn in " << next_turn_in << " seconds" << nl;
    auto next_turn_tp = system_clock::now() +
                        chrono::milliseconds(llround(next_turn_in * 1000));
    sleep_wait(next_turn_tp);
  }
  return round_name;
}

string wait_next_round() {
  /*
  {
    "eventId": "1",
    "now": "2021-01-01T00:00:00Z",
    "rounds": [
      {
        "duration": 60,
        "endAt": "2021-01-01T00:00:00Z",
        "name": "Round 1",
        "repeat": 1,
        "startAt": "2021-01-01T00:00:00Z",
        "status": "active"
      }
    ]
  }
  */
  auto rounds_response = client->Get("/api/rounds");
  auto rounds = json::parse(rounds_response->body);
  auto now = system_clock::now();
  bool found = false;
  auto nearest_start = now;
  string round_name = "unknown";
  for (auto &round : rounds["rounds"]) {
    // Cross‑platform parsing of ISO‑8601 UTC timestamps
    auto start_clock = parse_iso_utc(round["startAt"]);
    auto end_clock = parse_iso_utc(round["endAt"]);
    // if (start_clock + minutes(5) < now) {
    //     continue; // skip rounds that started more than 5 minutes ago
    // }
    if (end_clock < now) {
      continue;
    }
    if (!found || start_clock < nearest_start) {
      found = true;
      nearest_start = start_clock;
      round_name = round["name"];
    }
  }
  if (found) {
    dbg(round_name);
    cerr << "Waiting for next round: " << nearest_start << nl;
    sleep_wait(nearest_start);
    register_player();
  }
  return round_name;
}

struct Hex {
  int q = 0, r = 0;

  static Hex from_json(const json &j);

  Hex neighbor(int direction) const {
    int parity = r & 1;
    auto [dq, dr] = oddr_direction_differences[parity][direction];
    return Hex{q + dq, r + dr};
  }

  vector<Hex> neighbors() const {
    vector<Hex> result;
    for (int i = 0; i < 6; ++i) {
      result.push_back(neighbor(i));
    }
    return result;
  }

  // Return all hexes whose graph distance ≤ `distance`  (disk, includes self).
  // Uses axial/offset conversion for odd‑r layout.
  vector<Hex> neighbors(int distance) const {
    vector<Hex> result;
    if (distance < 0)
      return result;

    // Convert *this from odd‑r offset to axial q coordinate
    int row0 = r;
    int q_ax0 = q - ((row0 - (row0 & 1)) / 2);

    for (int dq = -distance; dq <= distance; ++dq) {
      int dr_min = max(-distance, -dq - distance);
      int dr_max = min(distance, -dq + distance);
      for (int dr = dr_min; dr <= dr_max; ++dr) {
        int q_ax = q_ax0 + dq;
        int r_ax = row0 + dr;

        // Convert back from axial (q_ax, r_ax) to odd‑r offset (col, row)
        int row = r_ax;
        int col = q_ax + ((row - (row & 1)) / 2);

        result.push_back(Hex{col, row});
      }
    }
    return result;
  }
};

const Hex UNDEF_HEX = Hex{-INF, INF};
Hex ZERO_HEX;
Hex spot;

Hex Hex::from_json(const json &j) {
  Hex h;
  if (j.is_null())
    return h;
  h.q = j.value("q", 0) - ZERO_HEX.q;
  h.r = j.value("r", 0) - ZERO_HEX.r;
  return h;
}

bool operator==(const Hex &a, const Hex &b) { return a.q == b.q && a.r == b.r; }

bool operator<(const Hex &a, const Hex &b) {
  return tie(a.q, a.r) < tie(b.q, b.r);
}

bool operator<=(const Hex &a, const Hex &b) {
  return tie(a.q, a.r) <= tie(b.q, b.r);
}

ostream &operator<<(ostream &os, const Hex &h) {
  return os << "Hex(" << h.q << ", " << h.r << ")";
}

enum FoodType { APPLE = 1, BREAD = 2, NECTAR = 3 };

struct Food {
  int amount = 0;
  int type = 0;

  static Food from_json(const json &j) {
    Food f;
    if (j.is_null())
      return f;
    f.amount = j.value("amount", 0);
    f.type = j.value("type", 0);
    return f;
  }
};

enum AntType { WORKER = 0, WARRIOR = 1, SCOUT = 2 };

class Ant {
public:
  Food food;
  int health = 0;
  string id;
  Hex lastAttack;
  string lastEnemyAnt;
  vector<Hex> lastMove;
  vector<Hex> move;
  Hex position;
  int type = 0;

  // Based on type
  int max_health = 0;
  int attack = 0;
  int food_capacity = 0;
  int view = 0;
  int speed = 0;

  static Ant from_json(const json &j) {
    Ant ant;
    ant.food = Food::from_json(j.value("food", json(nullptr)));
    ant.health = j.value("health", 0);
    ant.id = j.value("id", "");
    ant.lastAttack = Hex::from_json(j.value("lastAttack", json(nullptr)));
    ant.lastEnemyAnt = j.value("lastEnemyAnt", "");
    if (j.contains("lastMove") && j["lastMove"].is_array()) {
      for (const auto &move_json : j["lastMove"]) {
        ant.lastMove.push_back(Hex::from_json(move_json));
      }
    }
    if (j.contains("move") && j["move"].is_array()) {
      for (const auto &move_json : j["move"]) {
        ant.move.push_back(Hex::from_json(move_json));
      }
    }
    ant.position = Hex::from_json(j);
    ant.type = j.value("type", 0);

    switch (ant.type) {
    case WORKER:
      ant.max_health = 130;
      ant.attack = 30;
      ant.food_capacity = 8;
      ant.view = 1;
      ant.speed = 5;
      break;
    case WARRIOR:
      ant.max_health = 180;
      ant.attack = 70;
      ant.food_capacity = 2;
      ant.view = 1;
      ant.speed = 4;
      break;
    case SCOUT:
      ant.max_health = 80;
      ant.attack = 20;
      ant.food_capacity = 2;
      ant.view = 4;
      ant.speed = 7;
      break;
    }

    return ant;
  }

  int left_capacity() const { return food_capacity - food.amount; }

  uint32_t type_color() const {
    switch (type) {
    case WORKER:
      return brown::SaddleBrown;
    case WARRIOR:
      return red::Crimson;
    case SCOUT:
      return green::LimeGreen;
    default:
      return gray::Black;
    }
  }

  uint32_t hash_color() const {
    double alpha = hash_alpha();
    auto hash_color = heat_color(alpha, 0.0, 1.0);
    return hash_color;
  }

  int food_opacity() const { return 127 * food.amount / food_capacity + 128; }

  double hash_alpha() const {
    int ret = 0;
    int base = 421;
    int mod = 1000003;
    for (auto &c : id) {
      ret = (ret * base + c) % mod;
    }
    return ret / (double)mod;
  }
};

enum TileType {
  ANTHILL = 1,
  EMPTY = 2,
  DIRT = 3,
  ACID = 4,
  ROCK = 5,
};

struct Tile {
  Food food;
  int cost;
  int type;
  int hidden;
  bool my_anthill;
  int enemy_attack;
  int enemy_health;
  int under_attack;

  Tile() {
    food = Food{0, 0};
    cost = 1;
    type = EMPTY;
    hidden = 0;
    my_anthill = false;
  }

  bool blocked() const { return type == ROCK; }
};

struct Block {
  int types[3];
  set<int> turn_types[3];

  Block() { memset(types, 0, sizeof(types)); }

  int check(int x, int t) { return x == UNDEF || turn_types[x].count(t) == 0; }

  void block(int x, int t) {
    assert(turn_types[x].count(t) == 0);
    turn_types[x].insert(t);
  }

  void unblock(int x, int t) {
    assert(turn_types[x].count(t) > 0);
    turn_types[x].erase(t);
  }
};

Tile DEFAULT_TILE = Tile();
map<Hex, Tile> tiles;
map<Hex, Block> blocks;

const int MAXBUFF = 1000;

Tile *_fast_tiles[MAXBUFF][MAXBUFF];

Tile *get_fast_tile(const Hex &hex) {
  return _fast_tiles[hex.q + MAXBUFF / 2][hex.r + MAXBUFF / 2];
}

void set_fast_tile(const Hex &hex, Tile &tile) {
  _fast_tiles[hex.q + MAXBUFF / 2][hex.r + MAXBUFF / 2] = &tile;
}

struct TileDist {
  int n_moves;
  int n_actions;
  int damage;
  int speed;
  Hex parent;

  void add(const Tile &tile) {
    n_actions += tile.cost;
    if (n_actions > speed) {
      n_moves += 1;
      n_actions = tile.cost;
    }
    if (tile.type == ACID) {
      damage += 20;
    }
  }

  double dist() const {
    return n_moves + min(n_actions, speed - 1) / (double)speed;
  }
};

bool operator<(const TileDist &a, const TileDist &b) {
  return tie(a.damage, a.n_moves, a.n_actions) <
         tie(b.damage, b.n_moves, b.n_actions);
  // return tie(a.n_moves, a.n_actions, a.damage) < tie(b.n_moves, b.n_actions,
  // b.damage);
}

bool operator<=(const TileDist &a, const TileDist &b) {
  return tie(a.n_moves, a.n_actions, a.damage) <=
         tie(b.n_moves, b.n_actions, b.damage);
}

ostream &operator<<(ostream &os, const TileDist &d) {
  return os << "TileDist(" << d.n_moves << ", " << d.n_actions << ", "
            << d.damage << ", " << d.parent << ")";
}

typedef map<Hex, TileDist> Dists;
typedef pair<Hex, TileDist> DistPair;
typedef vector<DistPair> DistList;

struct Point {
  double x, y;
};

Point operator+(const Point &a, const Point &b) {
  return {a.x + b.x, a.y + b.y};
}

Point operator-(const Point &a, const Point &b) {
  return {a.x - b.x, a.y - b.y};
}

// Convert axial coordinates to pixel coordinates for pointy-topped hexagons
Point hex_to_pixel(const Hex &hex, double size) {
  // "odd‑r" horizontal offset layout for pointy‑topped hexes
  // Even rows are left‑aligned; odd rows are shifted right by half a hex.
  // See: https://www.redblobgames.com/grids/hex-grids/#offset
  double x = size * std::sqrt(3.0) * (hex.q + ((hex.r & 1) ? 0.5 : 0.0));
  double y = size * 1.5 * hex.r;
  return {x, y};
}

void draw_hex(RewindClient &rc, const Hex &hex, double size, uint32_t color,
              bool filled, double k_radius = 1.0) {
  Point center = hex_to_pixel(hex, size);
  std::vector<Point> corners;
  int n_angles = 6;
  for (int i = 0; i < n_angles; ++i) {
    double angle = 2 * M_PI / n_angles * i + M_PI / 2;
    corners.push_back({center.x + size * k_radius * cos(angle),
                       center.y + size * k_radius * sin(angle)});
  }

  corners.push_back(corners[0]);
  if (filled) {
    for (int i = 0; i < n_angles; ++i) {
      rc.triangle(center, corners[i], corners[i + 1], color, true);
    }
  }
  for (int i = 0; i < n_angles; ++i) {
    rc.line(corners[i], corners[i + 1], gray::Black);
  }
}

void draw_map(RewindClient &rc, const map<Hex, Tile> &tiles,
              const vector<Ant> &ants, const vector<Ant> &enemy_ants) {
  rc.set_layer(0);
  rc.set_layer_name(0, "Grid");
  for (const auto &[hex, tile] : tiles) {
    uint32_t color;
    switch (tile.type) {
    case ANTHILL:
      color = purple::MediumPurple;
      break;
    case DIRT:
      color = brown::BurlyWood;
      break;
    case ACID:
      color = green::GreenYellow;
      break;
    case ROCK:
      color = gray::DimGray;
      break;
    case EMPTY:
    default:
      color = gray::LightGray;
      break;
    }
    Point center = hex_to_pixel(hex, HEX_SIZE);
    int opacity = tile.hidden ? max(200 - tile.hidden * 10, 30) : 255;
    rc.set_opacity(opacity);
    double k_radius = 1;
    if (tile.enemy_attack || tile.enemy_health) {
      draw_hex(rc, hex, HEX_SIZE, red::Red, true, k_radius);
      k_radius *= 0.8;
    } else if (tile.under_attack) {
      draw_hex(rc, hex, HEX_SIZE, orange::DarkOrange, true, k_radius);
      k_radius *= 0.8;
    }
    draw_hex(rc, hex, HEX_SIZE, color, true, k_radius);
    // Semi‑transparent coordinates label at the top of the hex
    rc.set_opacity(120);
    Point label_pos = {center.x - HEX_SIZE * 0.4, center.y - HEX_SIZE * 0.8};
    rc.text(label_pos, HEX_SIZE / 4, gray::Black, "%d,%d", hex.q, hex.r);
    rc.set_opacity(255);
  }

  rc.set_layer(1);
  rc.set_layer_name(1, "Food");
  for (const auto &[hex, tile] : tiles) {
    if (!tile.food.amount) {
      continue;
    }
    Point center = hex_to_pixel(hex, HEX_SIZE);
    switch (tile.food.type) {
    case APPLE: {
      // Draw apple body
      double apple_radius = HEX_SIZE * 0.45;
      rc.set_opacity(180);
      rc.circle(center, apple_radius, red::Red, true);
      rc.set_opacity(255);
      // Draw apple highlight
      Point highlight = {center.x - apple_radius * 0.3,
                         center.y - apple_radius * 0.3};
      rc.circle(highlight, apple_radius * 0.25, white::White, true);
      // Draw apple outline
      rc.circle(center, apple_radius, brown::SaddleBrown, false);
      break;
    }
    case BREAD: {
      // Draw bread body (rounded rectangle)
      double bread_w = HEX_SIZE * 0.9;
      double bread_h = HEX_SIZE * 0.55;
      Point bread_pos = {center.x - bread_w / 2, center.y - bread_h / 2};
      rc.set_opacity(180);
      rc.rectangle(bread_pos, {bread_w, bread_h}, brown::BurlyWood, true);
      rc.set_opacity(255);
      // Draw crust (top arc)
      Point arc_center = {center.x, center.y - bread_h / 2 + bread_h * 0.18};
      rc.arc(arc_center, bread_w * 0.5, M_PI, 2 * M_PI, brown::SaddleBrown, 4);
      // Draw bottom crust (line)
      Point crust_left = {center.x - bread_w / 2,
                          center.y + bread_h / 2 - bread_h * 0.13};
      Point crust_right = {center.x + bread_w / 2,
                           center.y + bread_h / 2 - bread_h * 0.13};
      rc.line(crust_left, crust_right, brown::SaddleBrown);
      // Draw bread outline
      rc.rectangle(bread_pos, {bread_w, bread_h}, brown::SaddleBrown, false);
      break;
    }
    case NECTAR: {
      // Draw nectar as a glowing droplet
      double drop_radius = HEX_SIZE * 0.38;
      // Glow
      rc.set_opacity(60);
      rc.circle(center, drop_radius * 1.6, yellow::Gold, true);
      rc.set_opacity(180);
      // Main droplet: use a circle as a simple droplet
      rc.circle(center, drop_radius * 1.2, orange::Orange, true);
      rc.set_opacity(255);
      // Droplet highlight: small white circle
      Point highlight = {center.x - drop_radius * 0.3,
                         center.y - drop_radius * 0.5};
      rc.circle(highlight, drop_radius * 0.25, white::White, true);
      // Droplet outline
      rc.circle(center, drop_radius * 1.2, orange::DarkOrange, false);
      break;
    }
    }
    rc.set_opacity(255);
    rc.text(center, HEX_SIZE / 3, gray::Black, "%d", tile.food.amount);
  }

  rc.set_layer(2);
  rc.set_layer_name(2, "Ants");
  // Draw ants oriented by last move; support up to three ants per hex and
  // color‑code by role
  auto draw_ant = [&](const Ant &ant, const Point &center, double angle) {
    uint32_t color = ant.type_color();
    rc.set_opacity(ant.food_opacity());

    double seg = HEX_SIZE * 0.25; // base radius for body segments
    double r_head = seg * 0.8;
    double r_thorax = seg * 0.9;
    double r_abdomen = seg * 1.1;
    // orientation unit vector (points from previous cell toward current)
    double ux = cos(angle);
    double uy = sin(angle);

    Point head = {center.x + ux * seg * 0.9, center.y + uy * seg * 0.9};
    Point thorax = center;
    Point abdomen = {center.x - ux * seg * 1.1, center.y - uy * seg * 1.1};

    // body segments
    rc.circle(head, r_head, color, true);
    rc.circle(thorax, r_thorax, color, true);
    rc.circle(abdomen, r_abdomen, color, true);

    auto hash_color = ant.hash_color();
    auto k_radius = 0.2;
    rc.set_opacity(255);
    rc.circle(head, r_head * k_radius, hash_color, true);
    rc.circle(thorax, r_thorax * k_radius, hash_color, true);
    rc.circle(abdomen, r_abdomen * k_radius, hash_color, true);

    string msg = "";
    switch (ant.type) {
    case WORKER:
      msg = "WORKER";
      break;
    case WARRIOR:
      msg = "WARRIOR";
      break;
    case SCOUT:
      msg = "SCOUT";
      break;
    default:
      msg = "UNKNOWN";
      break;
    }
    msg += "\nID: " + ant.id;
    msg += "\nHealth: " + to_string(ant.health) +
           "\nFood: " + to_string(ant.food.amount) + " / " +
           to_string(ant.food_capacity);
    msg += "\nPosition: " + to_string(ant.position.q) + ", " +
           to_string(ant.position.r);
    if (!ant.lastMove.empty()) {
      auto last_hex = ant.lastMove[0];
      msg += "\nLast Move: " + to_string(last_hex.q) + ", " +
             to_string(last_hex.r);
    }
    rc.popup_round(abdomen, r_abdomen, msg.c_str());
  };

  for (const auto &ants_list : {ants, enemy_ants}) {
    map<Hex, vector<const Ant *>> ants_by_hex;
    for (const auto &ant : ants_list) {
      ants_by_hex[ant.position].push_back(&ant);
    }

    for (const auto &[hex, group] : ants_by_hex) {
      // offsets for up to three ants (center, top‑left, bottom‑right)
      const vector<Point> offsets = {
          {0.0, 0.0},
          {-HEX_SIZE * 0.35, -HEX_SIZE * 0.2},
          {HEX_SIZE * 0.35, HEX_SIZE * 0.2},
      };

      for (size_t i = 0; i < group.size() && i < offsets.size(); ++i) {
        const Ant *ant = group[i];
        Point base = hex_to_pixel(hex, HEX_SIZE);
        Point curr_pix = base + offsets[i];
        double angle = 0.0;
        draw_ant(*ant, curr_pix, angle);
      }
    }
  }
}

void draw_moves(RewindClient &rc, const vector<Ant> &ants,
                const map<string, DistList> &ant_moves) {
  rc.set_layer(3);
  rc.set_layer_name(3, "Moves");

  map<Hex, int> total_hex_counts;
  for (auto &ant : ants) {
    auto it = ant_moves.find(ant.id);
    if (it == ant_moves.end()) {
      continue;
    }
    const DistList &moves = it->second;
    if (moves.empty()) {
      continue;
    }
    total_hex_counts[ant.position] += 1;
    for (auto &[hex, dist] : moves) {
      total_hex_counts[hex] += 1;
    }
  }

  map<Hex, int> hex_counts;

  auto hex_to_shifted_pixel = [&](const Hex &hex) {
    auto hex_count = hex_counts[hex]++;
    double angle = 2 * M_PI * hex_count / total_hex_counts[hex];
    double radius = HEX_SIZE * 0.2;
    auto center = hex_to_pixel(hex, HEX_SIZE);
    return Point{center.x + radius * cos(angle),
                 center.y + radius * sin(angle)};
  };

  for (auto &ant : ants) {
    auto it = ant_moves.find(ant.id);
    if (it == ant_moves.end()) {
      continue;
    }
    const DistList &moves = it->second;
    if (moves.empty()) {
      continue;
    }

    Point start = hex_to_shifted_pixel(ant.position);
    for (auto &[hex, dist] : moves) {
      Point end = hex_to_shifted_pixel(hex);
      rc.line(start, end, ant.hash_color());
      start = end;
    }
  }
}

void init_loop() {
  tiles.clear();
  blocks.clear();
  memset(_fast_tiles, 0, sizeof(_fast_tiles));
}

int round_loop(ArgumentParser &parser) {
  init_loop();
  string server_host = parser.get("host", "https://games.datsteam.dev");
  setup_client(server_host);

  string round_name = parser.get("round", "");
  string round_turn = parser.get("turn", "1");
  int total_iter = stoi(parser.get("iter", "0"));
  bool run_locally = !round_name.empty();
  dbg(run_locally);

  if (round_name.empty()) {
    round_name = wait_next_round();
  }

  int rewind_port = stoi(parser.get("rewind_port", "9111"));
  RewindClient rc("127.0.0.1", rewind_port);

  auto round_folder = path("dumps") / round_name;
  if (!exists(round_folder)) {
    create_directories(round_folder);
  }

  auto save_json = [&](const json &data, const string filename) {
    auto turn_folder = round_folder / round_turn;
    if (!exists(turn_folder)) {
      create_directories(turn_folder);
    }
    auto output_file = turn_folder / filename;
    ofstream output_stream(output_file);
    output_stream << data.dump(2);
    output_stream.close();
  };

  auto load_json = [&](json &data, const string filename) {
    auto turn_folder = round_folder / round_turn;
    auto input_file = turn_folder / filename;
    if (!exists(input_file)) {
      throw runtime_error("File " + input_file.string() + " does not exist");
    }
    ifstream input_stream(input_file);
    data = json::parse(input_stream);
  };

  const string arena_file = "arena.json";
  const string logs_file = "logs.json";
  const string moves_file = "moves.json";
  const string result_file = "result.json";

  double total_moved_percent = 0;
  int n_moved_percent = 0;
  set<string> seen_ants;
  for (int iter = 0; iter < total_iter || total_iter == 0;
       ++iter, rc.end_frame()) {
    auto start_clock = system_clock::now();
    json arena_json;
    // json logs_json;
    if (run_locally) {
      assert(total_iter > 0);
      int int_round_turn = stoi(round_turn);
      round_turn = to_string(int_round_turn + 1);

      try {
        load_json(arena_json, arena_file);
        // load_json(logs_json, logs_file);
      } catch (const runtime_error &e) {
        cerr << "Error loading dump: " << e.what() << nl;
        continue;
      }
    } else {
      auto arena_response = client->Get("/api/arena");
      if (arena_response->status != 200) {
        dbg(arena_response->status, arena_response->body);
        return 0;
      }
      arena_json = json::parse(arena_response->body);
      round_turn = to_string(arena_json["turnNo"]);

      // auto logs_response = client->Get("/api/logs");
      // if (logs_response->status != 200) {
      //     dbg(logs_response->status, logs_response->body);
      //     return 0;
      // }
      // logs_json = json::parse(logs_response->body);

      save_json(arena_json, arena_file);
      // save_json(logs_json, logs_file);
    }
    dbg(round_turn, arena_json["score"]);

    rc.log_text("Round: %s", round_name.c_str());
    rc.log_text("Turn: %s", round_turn.c_str());
    rc.log_text("Score: %d", (int)arena_json["score"]);
    rc.log_text("Ants: %d", (int)arena_json["ants"].size());

    int n_missed = (int)(arena_json["turnNo"]) - (int)seen_ants.size();
    dbg(n_missed);
    rc.log_text("Missed ants: %d", n_missed);

    ZERO_HEX = {arena_json["spot"]["q"], arena_json["spot"]["r"]};
    ZERO_HEX.q = ZERO_HEX.q ^ (ZERO_HEX.q & 1); // Adjust q to be even
    ZERO_HEX.r = ZERO_HEX.r ^ (ZERO_HEX.r & 1); // Adjust r to be even

    spot = Hex::from_json(arena_json["spot"]);

    for (auto &[_, tile] : tiles) {
      tile.hidden += 1;
    }

    for (auto &tile_json : arena_json["map"]) {
      Hex hex = Hex::from_json(tile_json);
      auto &tile = tiles[hex];
      tile.cost = tile_json.value("cost", 0);
      tile.type = tile_json.value("type", 0);
      tile.food = Food();
      tile.hidden = 0;
      tile.enemy_attack = 0;
      tile.enemy_health = 0;
      tile.under_attack = 0;
    }

    for (auto &food_json : arena_json["food"]) {
      Hex hex = Hex::from_json(food_json);
      auto &tile = tiles[hex];
      tile.food = Food::from_json(food_json);
    }

    vector<Ant> ants;
    for (auto &ant_json : arena_json["ants"]) {
      auto ant = Ant::from_json(ant_json);
      seen_ants.insert(ant.id);
      ants.push_back(ant);
    }
    vector<Hex> anthills;
    for (auto &home_json : arena_json["home"]) {
      Hex hex = Hex::from_json(home_json);
      anthills.push_back(hex);
      auto &tile = tiles[hex];
      tile.my_anthill = true;
    }
    if (anthills.empty()) {
      cerr << "No anthills found!" << nl;
      continue;
    }

    vector<Ant> enemy_ants;
    for (auto &enemy_json : arena_json["enemies"]) {
      enemy_ants.push_back(Ant::from_json(enemy_json));
    }
    for (auto &enemy_ant : enemy_ants) {
      auto &tile = tiles[enemy_ant.position];
      tile.enemy_attack += enemy_ant.attack;
      tile.enemy_health += enemy_ant.health;
      for (auto &hex : enemy_ant.position.neighbors(1)) {
        auto &tile = tiles[hex];
        tile.under_attack += enemy_ant.attack;
      }
    }

    set<Hex> under_anthill;
    for (auto &[tile_hex, tile] : tiles) {
      if (tile.type != ANTHILL || tile.my_anthill) {
        continue;
      }
      for (auto &hex : tile_hex.neighbors(2)) {
        under_anthill.insert(hex);
      }
    }
    for (auto &hex : under_anthill) {
      auto &tile = tiles[hex];
      tile.under_attack += ANTHILL_ATTACK;
    }

    draw_map(rc, tiles, ants, enemy_ants);

    vector<Hex> foods;
    for (auto &[hex, tile] : tiles) {
      if (tile.food.amount && !tile.my_anthill) {
        foods.push_back(hex);
      }
    }

    blocks.clear();

    for (auto &[hex, tile] : tiles) {
      set_fast_tile(hex, tile);
    }

    auto run_bfs = [&](const Hex &start, const int &speed, const int &health,
                       int block_type) -> Dists {
      Dists dists;

      // priority_queue<pair<TileDist, Hex>, vector<pair<TileDist, Hex>>,
      // greater<pair<TileDist, Hex>>> h;
      queue<Hex> q[3];

      auto add = [&](const Hex &hex, const TileDist &d, int q_index) {
        auto p = dists.find(hex);
        if (p == dists.end()) {
          dists[hex] = d;
        } else if (p->second <= d) {
          return;
        } else {
          p->second = d;
        }
        q[q_index].push(hex);
        // h.push({d, hex});
      };

      TileDist start_dist;
      start_dist.n_moves = 0;
      start_dist.n_actions = 0;
      start_dist.damage = 0;
      start_dist.speed = speed;
      start_dist.parent = UNDEF_HEX;
      add(start, start_dist, 0);
      while (q[0].size() || q[1].size() || q[2].size()) {
        while (q[0].empty()) {
          q[0] = std::move(q[1]);
          q[1] = std::move(q[2]);
          q[2] = std::queue<Hex>();
        }

        auto hex = q[0].front();
        q[0].pop();
        auto &dist = dists[hex];

        for (auto &next_hex : hex.neighbors()) {
          if (next_hex == spot) {
            continue;
          }
          auto tile = get_fast_tile(next_hex);
          bool has_tile = tile != nullptr;
          if (!tile) {
            tile = &DEFAULT_TILE;
          }
          if (tile->blocked()) {
            continue;
          }
          auto next_dist = dist;
          next_dist.add(*tile);
          next_dist.parent = hex;
          next_dist.damage += tile->under_attack;
          if (next_dist.damage >= health) {
            continue;
          }
          if (!has_tile && dist.n_moves != next_dist.n_moves) {
            continue;
          }
          if (block_type != UNDEF) {
            auto it = blocks.find(next_hex);
            if (it != blocks.end() &&
                !it->second.check(block_type, next_dist.n_moves)) {
              continue;
            }
          }
          add(next_hex, next_dist, tile->cost);
        }
      }
      return dists;
    };

    auto ant_run_bfs = [&](const Ant &ant, int block_type) {
      return run_bfs(ant.position, ant.speed, ant.health, block_type);
    };

    map<int, Dists> dists_from_anthills;

    auto run_bfs_from_anthills = [&](int speed) -> Dists & {
      if (dists_from_anthills.count(speed)) {
        return dists_from_anthills[speed];
      }

      Dists dists;
      for (auto &anthill : anthills) {
        auto d = run_bfs(anthill, speed, INF, UNDEF);
        for (auto &[hex, dist] : d) {
          if (dists.count(hex) && dists[hex] <= dist) {
            continue;
          }
          dists[hex] = dist;
        }
      }
      return dists_from_anthills[speed] = dists;
    };

    vector<Dists> ants_dists;
    typedef tuple<double, int, int, int> FoodQueueItem;
    priority_queue<FoodQueueItem, vector<FoodQueueItem>, greater<FoodQueueItem>>
        food_queue;

    for (int ant_idx = 0; ant_idx < sz(ants); ant_idx += 1) {
      auto &ant = ants[ant_idx];
      auto dists = ant_run_bfs(ant, UNDEF);
      ants_dists.push_back(dists);
      const auto &return_dists = run_bfs_from_anthills(ant.speed);

      if (ant.left_capacity()) {
        for (int food_idx = 0; food_idx < sz(foods); food_idx += 1) {
          auto &hex = foods[food_idx];
          auto &tile = tiles[hex];
          auto &food = tile.food;
          if (ant.food.type && ant.food.type != food.type) {
            continue;
          }
          if (!dists.count(hex) || !return_dists.count(hex)) {
            continue;
          }
          auto return_dist = return_dists.at(hex);
          auto dist = dists.at(hex);
          if (dist.damage + return_dist.damage >= ant.health) {
            continue;
          }
          auto amount = min(food.amount, ant.left_capacity());
          auto norm_dist = (dist.dist() + return_dist.dist()) / amount;
          // FIXME ignore if dist more then dist from ant to anthill
          food_queue.push({norm_dist, dist.n_moves, ant_idx, food_idx});
        }
      }
    }

    map<int, Hex> ant_targets;
    vector<int> taken_foods(sz(foods), 0);

    map<Hex, Block> food_blocks;
    while (food_queue.size()) {
      auto [dist, n_moves, ant_idx, food_idx] = food_queue.top();
      food_queue.pop();
      if (ant_targets.count(ant_idx)) {
        continue;
      }
      auto &hex = foods[food_idx];
      int left_food = tiles[hex].food.amount - taken_foods[food_idx];
      if (left_food <= 0) {
        continue;
      }

      auto &ant = ants[ant_idx];
      if (!food_blocks[hex].check(ant.type, n_moves)) {
        continue;
      }
      food_blocks[hex].block(ant.type, n_moves);

      ant_targets[ant_idx] = hex;
      int taken_food = min(left_food, ant.left_capacity());
      taken_foods[food_idx] += taken_food;
    }

    for (auto ant_idx = 0; ant_idx < sz(ants); ant_idx += 1) {
      if (ant_targets.count(ant_idx)) {
        continue;
      }

      auto &ant = ants[ant_idx];
      auto &dists = ants_dists[ant_idx];
      if (ant.food.amount) {
        int anthill_dist = INF;
        for (auto &anthill : anthills) {
          if (anthill == spot && sz(ants) < ANTS_LIMIT * 0.95) {
            continue;
          }
          auto it = dists.find(anthill);
          if (it == dists.end()) {
            continue;
          }
          auto dist = it->second;
          if (chmin(anthill_dist, dist.n_moves)) {
            ant_targets[ant_idx] = anthill;
          }
        }
      } else {
        double best_score = -INF;
        for (auto &[hex, dist] : dists) {
          int hidden_counter = 0;
          for (auto &target : hex.neighbors(ant.view)) {
            auto it = tiles.find(target);
            hidden_counter += it == tiles.end() ? 1 : 0;
          }
          double hidden_score = hidden_counter / (dist.dist() + 1);
          if (chmax(best_score, hidden_score)) {
            ant_targets[ant_idx] = hex;
          }
        }
      }
    }

    vector<int> ants_order;
    for (auto &[ant_idx, _] : ant_targets) {
      ants_order.push_back(ant_idx);
    }

    {
      auto &return_dists = run_bfs_from_anthills(1);

      auto get_dist = [&](const Hex &hex) -> double {
        auto it = return_dists.find(hex);
        if (it == return_dists.end()) {
          return INF;
        }
        return it->second.dist();
      };

      sort(all(ants_order), [&](int a, int b) {
        auto a_target_dist = get_dist(ant_targets[a]);
        auto b_target_dist = get_dist(ant_targets[b]);
        if (abs(a_target_dist - b_target_dist) > EPS) {
          return a_target_dist > b_target_dist;
        }
        auto a_ant_dist = ants_dists[a].at(ants[a].position).dist();
        auto b_ant_dist = ants_dists[b].at(ants[b].position).dist();
        return a_ant_dist < b_ant_dist;
      });
    }

    auto recovery_way = [&](const Dists &dists, const Hex &target) {
      DistList way;
      auto x = target;
      for (;;) {
        const auto &dist = dists.at(x);
        if (dist.parent == UNDEF_HEX) {
          break;
        }
        way.push_back({x, dist});
        x = dist.parent;
      }
      reverse(way.begin(), way.end());
      return way;
    };

    for (auto &ant : ants) {
      blocks[ant.position].block(ant.type, 0);
    }

    map<string, DistList> ant_moves;
    auto moves_json = json::array();
    int n_skipped = 0;
    for (auto &ant_idx : ants_order) {
      auto &ant = ants[ant_idx];
      auto &target = ant_targets[ant_idx];

      DistList way;
      bool ok;
      {
        auto &ant_dists = ants_dists[ant_idx];
        ok = ant_dists.count(target);
        if (ok) {
          way = recovery_way(ants_dists[ant_idx], target);
          for (auto &[hex, dist] : way) {
            if (!blocks[hex].check(ant.type, dist.n_moves)) {
              ok = false;
              break;
            }
          }
        }
      }

      if (!ok) {
        auto dists = ant_run_bfs(ant, ant.type);
        if (!dists.count(target)) {
          n_skipped += 1;
          continue;
        }
        way = recovery_way(dists, target);
      }

      ant_moves[ant.id] = way;
      auto next_position = ant.position;

      auto way_json = json::array();
      for (auto &[hex, dist] : way) {
        if (dist.n_moves) {
          break;
        }
        next_position = hex;
        way_json.push_back(
            {{"q", hex.q + ZERO_HEX.q}, {"r", hex.r + ZERO_HEX.r}});
      }

      for (int i = 0; i < way.size(); i++) {
        if (i + 1 == sz(way) ||
            way[i].second.n_moves != way[i + 1].second.n_moves) {
          auto &hex = way[i].first;
          blocks[hex].block(ant.type, way[i].second.n_moves);
          break;
        }
      }

      blocks[ant.position].unblock(ant.type, 0);

      auto move_json = json::object();
      move_json["ant"] = ant.id;
      move_json["path"] = way_json;
      moves_json.push_back(move_json);
    }

    double moved_percent = (double)(sz(ants_order) - n_skipped) / sz(ants);
    double skipped_percent = (double)n_skipped / sz(ants);
    double wait_percent = 1.0 - moved_percent - skipped_percent;
    rc.log_text("Moved: %.2f%%", moved_percent * 100);
    rc.log_text("Skipped: %.2f%%", skipped_percent * 100);
    rc.log_text("Waited: %.2f%%", wait_percent * 100);
    total_moved_percent += moved_percent;
    n_moved_percent += 1;
    cerr.precision(1);
    cerr << "Percentange: " << fixed << "Moved: " << moved_percent * 100
         << "%, "
         << "Skipped: " << skipped_percent * 100 << "%, "
         << "Waited: " << wait_percent * 100 << "%"
         << " = " << total_moved_percent / n_moved_percent * 100 << "%" << nl;

    auto move_json = json::object();
    move_json["moves"] = moves_json;

    draw_moves(rc, ants, ant_moves);

    auto end_clock = system_clock::now();
    auto elapsed =
        chrono::duration_cast<chrono::milliseconds>(end_clock - start_clock);
    dbg(elapsed);

    if (run_locally) {
      continue;
    }

    save_json(move_json, moves_file);
    auto move_response =
        client->Post("/api/move", move_json.dump(), "application/json");
    auto move_result = json::parse(move_response->body);

    // save_json(move_result, result_file);
    dbg(move_result["score"]);

    double next_turn_in = move_result["nextTurnIn"];
    if (arena_json["turnNo"] != move_result["turnNo"]) {
      cerr << "Turn number mismatch: expected " << arena_json["turnNo"]
           << ", got " << move_result["turnNo"] << nl;
      continue;
    }
    if (next_turn_in > 0) {
      cerr << "Next turn in " << next_turn_in << " seconds" << nl;
      auto next_turn_tp = system_clock::now() +
                          chrono::milliseconds(llround(next_turn_in * 1000));
      sleep_wait(next_turn_tp);
    }
  }
  if (run_locally) {
    exit(0);
  }
  return 0;
}

int main(int argc, char **argv) {
  ArgumentParser parser;
  parser.parse(argc, argv);

  for (;;) {
    try {
      int result = round_loop(parser);
      if (result != 0) {
        return result;
      }
    } catch (const std::exception &e) {
      cerr << "Error: " << e.what() << nl;
    } catch (...) {
      cerr << "Unknown error occurred" << nl;
    }
  }

  return 0;
}