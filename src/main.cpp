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

const int INF = 1e+9 + 42;
const int UNDEF = -1;
const int S = 50;

auto WHITE = 0x00FFFFFF;
auto BLACK = 0x00000000;
auto GREEN = 0x0000FF00;
auto GRAY = 0x00808080;
auto RED = 0x00FF0000;
auto BLUE = 0x000000FF;
auto ORANGE = 0x00FFA500;
auto YELLOW = 0x00FFFF00;
auto PURPLE = 0x00800080;
auto CYAN = 0x0000FFFF;
auto MAGENTA = 0x00FF00FF;

ostream &operator<<(ostream &os, const system_clock::time_point &tp) {
  auto tt = system_clock::to_time_t(tp);
  return os << put_time(gmtime(&tt), "%Y-%m-%d %H:%M:%S");
}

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
    auto next_turn_tp = system_clock::now() + chrono::milliseconds(llround(next_turn_in * 1000));
    sleep_wait(next_turn_tp);
  }
  return round_name;
}

auto wait_next_round() {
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
  auto nearest_end = now;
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
      nearest_end = end_clock;
      round_name = round["name"];
    }
  }
  if (found) {
    dbg(round_name);
    cerr << "Waiting for next round: " << nearest_start << nl;
    sleep_wait(nearest_start);
    // register_player();
  } else {
    cerr << "No active rounds found" << nl;
  }
  return make_tuple(round_name, nearest_start, nearest_end);
}

/*
{
  "arena": {
    "bombs": [
      {
        "pos": [
          10,
          15
        ],
        "range": 3,
        "timer": 2.5
      }
    ],
    "obstacles": [
      [
        0
      ]
    ],
    "walls": [
      [
        0
      ]
    ]
  },
  "bombers": [
    {
      "alive": true,
      "armor": 3,
      "bombs_available": 2,
      "can_move": false,
      "id": "bomber-1234",
      "pos": [
        10,
        15
      ],
      "safe_time": 0,
      "tier": "top_20"
    }
  ],
  "code": 0,
  "enemies": [
    {
      "id": "enemy-5678",
      "pos": [
        20,
        25
      ],
      "safe_time": 0,
      "tier": "top_20"
    }
  ],
  "errors": [
    "string"
  ],
  "map_size": [
    50,
    50
  ],
  "mobs": [
    {
      "id": "mob-42",
      "pos": [
        15,
        20
      ],
      "safe_time": 0,
      "type": "ghost"
    }
  ],
  "player": "player1",
  "raw_score": 0,
  "round": "round-123"
}
*/

int W, H;
int X0 = 0;
int Y0 = 0;

struct Vec2 {
  int x, y;
};

vec2d(int) update_t;
int counter_t;

vec2d(int) fogged;
vector<Vec2> fog;
vector<Vec2> unknown_tiles;

bool inside(int x, int y) {
  return x >= 0 && x < W && y >= 0 && y < H;
}

struct Direction {
  int dx;
  int dy;
};
vector<Direction> D4 = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

/*
{
"available": [
  {
    "cost": 50,
    "type": "speed"
  }
],
"state": {
  "armor": 2,
  "bomb_delay": 3000,
  "bomb_range": 3,
  "bombers": 3,
  "bombs": 2,
  "can_pass_bombs": false,
  "can_pass_obstacles": false,
  "can_pass_walls": false,
  "points": 150,
  "speed": 5,
  "view": 10
}
}
*/

struct Booster {
  int armor;
  int bomb_delay;
  int bomb_range;
  int bombers;
  int bombs;
  bool can_pass_bombs;
  bool can_pass_obstacles;
  bool can_pass_walls;
  int points;
  double speed;
  int view;

  static Booster from_json(const json &j) {
    Booster b;
    b.armor = j["armor"];
    b.bomb_delay = j["bomb_delay"];
    b.bomb_range = j["bomb_range"];
    b.bombers = j["bombers"];
    b.bombs = j["bombs"];
    b.can_pass_bombs = j["can_pass_bombs"];
    b.can_pass_obstacles = j["can_pass_obstacles"];
    b.can_pass_walls = j["can_pass_walls"];
    b.points = j["points"];
    b.speed = j["speed"];
    b.view = j["view"];
    return b;
  }
};
Booster booster;

ostream& operator<<(ostream &os, const Vec2 &v) {
  os << "(" << v.x << ", " << v.y << ")";
  return os;
}

struct Object {
  int index;
  int x, y;
};

struct Bomb : Object {
  int range;
  double timer;
  bool planned;

  static Bomb from_json(const json &j) {
    Bomb b;
    b.x = (int)j["pos"][0] - X0;
    b.y = (int)j["pos"][1] - Y0;
    b.range = j["range"]; 
    b.timer = j["timer"]; 
    b.planned = false;
    return b;
  }
};

vector<Bomb> bombs;

struct Obstacle : Object {
  static Obstacle from_json(const json &j) {
    Obstacle o;
    o.x = (int)j[0] - X0;
    o.y = (int)j[1] - Y0;
    return o;
  }
};
vector<Obstacle> obstacles;

struct Wall : Object {
  static Wall from_json(const json &j) {
    Wall w;
    w.x = (int)j[0] - X0;
    w.y = (int)j[1] - Y0;
    return w;
  }
};
vector<Wall> walls;

struct Bomber : Object {
  string id;
  int armor;
  int bombs_available;
  bool can_move;
  bool alive;
  bool only_run;

  static Bomber from_json(const json &j) {
    Bomber b;
    b.id = j["id"];
    b.x = (int)j["pos"][0] - X0;
    b.y = (int)j["pos"][1] - Y0;
    b.armor = j["armor"]; 
    b.bombs_available = j["bombs_available"]; 
    b.can_move = j["can_move"]; 
    b.alive = j["alive"]; 
    return b;
  }
};
vector<Bomber> bombers;
double bombers_x, bombers_y;

struct PlannedBomb {
  int x, y;
  double t;
};

map<string, PlannedBomb> planned_bombs; 

struct Enemy : Object {
  string id;

  static Enemy from_json(const json &j) {
    Enemy e;
    e.id = j["id"];
    e.x = (int)j["pos"][0] - X0;
    e.y = (int)j["pos"][1] - Y0;
    return e;
  }
};
vector<Enemy> enemies;

struct Mob : Object {
  string id;
  string type;

  static Mob from_json(const json &j) {
    Mob m;
    m.id = j["id"];
    m.x = (int)j["pos"][0] - X0;
    m.y = (int)j["pos"][1] - Y0;
    m.type = j["type"]; 
    return m;
  }
};
vector<Mob> mobs;

enum TileType {
  EMPTY,
  OBSTACLE,
  WALL,
  BOMB,
};


struct Tile {
  TileType type;
  int n_attacking_obstacles;
  int n_attacking_enemies;
  int bomb_idx;
  int last_seen_iter;
  double planned_bomb_time;
  vector<double> bomb_times;

  double obstacle_score() const {
    return n_attacking_obstacles * (n_attacking_obstacles + 1) / 2.;
  }

  double enemies_score() const {
    return n_attacking_enemies;
  }
};
vector<vector<Tile>> tiles;
vector<Vec2> obstacle_tiles;
vector<Vec2> enemy_tiles;
vector<Vec2> danger_tiles;

void init_loop() {
  // clear all previous round data
}

void read_json(json &arena_json) {
  bombs.clear();
  for (auto bomb : arena_json["arena"]["bombs"]) {
    bombs.push_back(Bomb::from_json(bomb));
    bombs.back().index = bombs.size() - 1;
  }
  obstacles.clear();
  for (auto obstacle : arena_json["arena"]["obstacles"]) {
    obstacles.push_back(Obstacle::from_json(obstacle));
    obstacles.back().index = obstacles.size() - 1;
  }
  walls.clear();
  for (auto wall : arena_json["arena"]["walls"]) {
    walls.push_back(Wall::from_json(wall));
    walls.back().index = walls.size() - 1;
  }
  bombers.clear();
  bombers_x = 0;
  bombers_y = 0;
  for (auto bomber : arena_json["bombers"]) {
    auto b = Bomber::from_json(bomber);
    if (!b.alive) {
      continue;
    }
    bombers.push_back(b);
    bombers.back().index = bombers.size() - 1;
    bombers_x += b.x;
    bombers_y += b.y;
  }
  if (sz(bombers)) {
    bombers_x /= sz(bombers);
    bombers_y /= sz(bombers);
  }

  enemies.clear();
  for (auto enemy : arena_json["enemies"]) {
    enemies.push_back(Enemy::from_json(enemy));
    enemies.back().index = enemies.size() - 1;
  }
  mobs.clear();
  for (auto mob : arena_json["mobs"]) {
    mobs.push_back(Mob::from_json(mob));
    mobs.back().index = mobs.size() - 1;
  }
}

void add_planned_bomb(int x, int y, double t) {
  Bomb bomb;
  bomb.x = x;
  bomb.y = y;
  bomb.range = booster.bomb_range;
  bomb.timer = t + booster.bomb_delay;
  bomb.planned = true;
  bombs.push_back(bomb);
  chmin(tiles[x][y].planned_bomb_time, t);
}

void init_bomb_times() {
  for (auto& [x, y] : danger_tiles) {
    tiles[x][y].bomb_times.clear();
  }
  danger_tiles.clear();
  counter_t += 1;

  priority_queue<pair<double, int>> pq;
  for (int i = 0; i < sz(bombs); ++i) {
    pq.push({-bombs[i].timer, i});
  }

  auto add = [&](int x, int y, double t) {
    if (update_t[x][y] != counter_t) {
      danger_tiles.push_back({x, y});
      update_t[x][y] = counter_t;
    }
    if (tiles[x][y].bomb_times.size() == 0 || tiles[x][y].bomb_times.back() + EPS < t) {
      tiles[x][y].bomb_times.push_back(t);
    }
  };

  while (!pq.empty()) {
    auto bomb_time = -pq.top().first;
    auto bomb_idx = pq.top().second;
    pq.pop();
    auto& bomb = bombs[bomb_idx];
    if (bomb.timer + EPS < bomb_time) {
      continue;
    }
    add(bomb.x, bomb.y, bomb_time);
    for (auto& dir : D4) {
      int x = bomb.x + dir.dx;
      int y = bomb.y + dir.dy;
      int range = 0;
      while (++range <= bomb.range && inside(x, y) && tiles[x][y].type == EMPTY) {
        add(x, y, bomb_time);
        x += dir.dx;
        y += dir.dy;
      }
      if (range <= bomb.range && inside(x, y)) {
        add(x, y, bomb_time);
        if (tiles[x][y].type == BOMB) {
          auto& other_bomb = bombs[tiles[x][y].bomb_idx];
          if (bomb_time < other_bomb.timer) {
            other_bomb.timer = bomb_time;
            pq.push({-other_bomb.timer, tiles[x][y].bomb_idx});
          }
        }
      }
    }
  }
}

void init_obstacles() {
  for (auto& [x, y] : obstacle_tiles) {
    tiles[x][y].n_attacking_obstacles = 0;
  }
  obstacle_tiles.clear();
  counter_t += 1;

  for (auto& obstacle : obstacles) {
    if (tiles[obstacle.x][obstacle.y].bomb_times.size()) {
      continue;
    }
    for (auto& dir : D4) {
      int x = obstacle.x + dir.dx;
      int y = obstacle.y + dir.dy;
      int range = 0;
      while (++range <= booster.bomb_range && inside(x, y) && tiles[x][y].type == EMPTY) {
        if (update_t[x][y] != counter_t) {
          obstacle_tiles.push_back({x, y});
          update_t[x][y] = counter_t;
        }
        tiles[x][y].n_attacking_obstacles += 1;
        x += dir.dx;
        y += dir.dy;
      }
    }
  }
}

void init_enemies() {
  for (auto& [x, y] : enemy_tiles) {
    tiles[x][y].n_attacking_enemies = 0;
  }
  enemy_tiles.clear();
  counter_t += 1;

  for (auto& enemy : enemies) {
    if (tiles[enemy.x][enemy.y].bomb_times.size()) {
      continue;
    }
    for (auto& dir : D4) {
      int x = enemy.x + dir.dx;
      int y = enemy.y + dir.dy;
      int range = 0;
      while (++range <= booster.bomb_range && inside(x, y) && tiles[x][y].type == EMPTY) {
        if (update_t[x][y] != counter_t) {
          enemy_tiles.push_back({x, y});
          update_t[x][y] = counter_t;
        }
        tiles[x][y].n_attacking_enemies += 1;
        x += dir.dx;
        y += dir.dy;
      }
    }
  }
}

void init_round() {
  update_t = ivec2d(int, W, H, 0);
  counter_t = 0;
  fogged = ivec2d(int, W, H, 0);
  tiles = vector<vector<Tile>>(W, vector<Tile>(H));
  fog.clear();
}

void init_team() {
  // unknown_tiles.clear();
}

void init_tiles(int iter) {
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < H; y++) {
      tiles[x][y].n_attacking_obstacles = 0;
      tiles[x][y].n_attacking_enemies = 0;
      tiles[x][y].planned_bomb_time = INF;
    }
  }

  for (auto& bomber : bombers) {
    for (int dx = -booster.view; dx <= booster.view; ++dx) {
      int shift = (int)(sqrt(sqr(booster.view) - sqr(dx)) + EPS);
      for (int dy = -shift; dy <= shift; ++dy) {
        int x = bomber.x + dx;
        int y = bomber.y + dy;
        if (inside(x, y)) {
          tiles[x][y].type = EMPTY;
          tiles[x][y].last_seen_iter = iter;
        }
      }
    }
  }

  for (auto& obstacle : obstacles) {
    if (fogged[obstacle.x][obstacle.y]++ == 0) {
      fog.push_back({obstacle.x, obstacle.y});
    }
    tiles[obstacle.x][obstacle.y].type = OBSTACLE;
  }
  for (auto& wall : walls) {
    if (fogged[wall.x][wall.y]++ == 0) {
      fog.push_back({wall.x, wall.y});
    }
    tiles[wall.x][wall.y].type = WALL;
  }

  auto add_unknown = [&](int x, int y) {
    if (inside(x, y)) {
      unknown_tiles.push_back({x, y});
    }
  };

  int radius = booster.view + 1;
  for (auto& bomber : bombers) {
    for (int dx = -radius; dx <= radius; ++dx) {
      int shift = (int)(sqrt(sqr(radius) - sqr(dx)) + EPS);
      add_unknown(bomber.x + dx, bomber.y - shift);
      if (shift) {
        add_unknown(bomber.x + dx, bomber.y + shift);
      }
    }
  }

  for (int i = 0; i < sz(bombs); ++i) {
    auto& bomb = bombs[i];
    tiles[bomb.x][bomb.y].type = BOMB;
    tiles[bomb.x][bomb.y].bomb_idx = i;
  }
}

void init_fog() {
  {
    vector<Vec2> fog_;
    for (auto& [x, y] : fog) {
      if (tiles[x][y].type == EMPTY) {
        continue;
      }
      fog_.push_back({x, y});
    }
    fog = fog_;
  }

  {
    vector<Vec2> unknown_tiles_;
    for (auto& [x, y] : unknown_tiles) {
      if (tiles[x][y].last_seen_iter) {
        continue;
      }
      unknown_tiles_.push_back({x, y});
    }
    unknown_tiles = unknown_tiles_;
  }
}

struct BfsState {
  int x, y, t;
};
BfsState UNDEF_STATE = BfsState{UNDEF, UNDEF, UNDEF};

struct BfsResult {
  vec3d(int) visited;
  vec3d(BfsState) previous;
  vec2d(int) dists;
  vector<Vec2> farest_tiles;
  int farest_dist;

  vector<Vec2> recovery_way(int x, int y, int t) {
    vector<Vec2> path;
    while (x != UNDEF || y != UNDEF || t != UNDEF) {
      path.push_back(Vec2{x, y});
      auto prev = previous[x][y][t];
      x = prev.x;
      y = prev.y;
      t = prev.t;
    }
    path.pop_back();
    reverse(path.begin(), path.end());
    return path;
  }
};

BfsResult patrol_bfs_result;
BfsResult ghost_bfs_result;
BfsResult unknown_bfs_result;
BfsResult fog_bfs_result;

BfsResult run_bfs(int sx, int sy, int max_turns) {
  auto dists = ivec2d(int, W, H, INF);
  auto visited = ivec3d(int, W, H, max_turns + 1, 0);
  auto previous = ivec3d(BfsState, W, H, max_turns + 1, UNDEF_STATE);
  vector<Vec2> farest_tiles;
  int farest_dist = 0;
  queue<BfsState> q;

  auto add = [&](int x, int y, int t, const BfsState& prev) {
    if (!inside(x, y) || t > max_turns || visited[x][y][t]) {
      return;
    }
    if (t > 0 && tiles[x][y].type != EMPTY) {
      return;
    }
    auto time = t / booster.speed;
    if (tiles[x][y].planned_bomb_time - EPS < time) {
      return;
    }
    if (patrol_bfs_result.dists[x][y] < time + 1 + EPS) {
      return;
    }
    if (ghost_bfs_result.dists[x][y] < 2 * time + 1 + EPS) {
      return;
    }
    double time_width = 0.50;
    for (auto& bomb_time : tiles[x][y].bomb_times) {
      if (time - time_width - EPS < bomb_time && bomb_time < time + time_width + EPS) {
        return;
      }
    }

    if (t > farest_dist) {
      farest_dist = t;
      farest_tiles.clear();
    }
    if (t == farest_dist) {
      farest_tiles.push_back({x, y});
    }

    q.push({x, y, t});
    visited[x][y][t] = 1;
    previous[x][y][t] = prev;
    chmin(dists[x][y], t);
  };

  add(sx, sy, 0, UNDEF_STATE);

  while (!q.empty()) {
    auto state = q.front();
    auto [x, y, t] = state;
    q.pop();
    for (auto& dir : D4) {
      int nx = x + dir.dx;
      int ny = y + dir.dy;
      int nt = t + 1;
      add(nx, ny, nt, state);
    }
  }

  return BfsResult{visited, previous, dists, farest_tiles, farest_dist};
}

BfsResult run_typed_bfs(string type, int max_turns) {
  auto dists = ivec2d(int, W, H, INF);
  queue<BfsState> q;

  auto add = [&](int x, int y, int t) {
    if (!inside(x, y) || t > max_turns || dists[x][y] != INF) {
      return;
    }
    if (tiles[x][y].type != EMPTY && type != "ghost") {
      return;
    }
    q.push({x, y, t});
    dists[x][y] = t;
  };

  if (type == "fog") {
    for (auto& [x, y] : fog) {
      if (tiles[x][y].type == OBSTACLE) {
        add(x, y, 0);
      }
    }
  } else if (type == "unknown") {
    for (auto& [x, y] : unknown_tiles) {
      add(x, y, 0);
    }
  } else if (type == "patrol" || type == "ghost") {
    for (auto& mob : mobs) {
      if (mob.type == type) {
        add(mob.x, mob.y, 0);
      }
    }
  } else {
    throw "Unknown type";
  }

  while (!q.empty()) {
    auto state = q.front();
    auto [x, y, t] = state;
    q.pop();
    for (auto& dir : D4) {
      int nx = x + dir.dx;
      int ny = y + dir.dy;
      int nt = t + 1;
      add(nx, ny, nt);
    }
  }
  BfsResult ret;
  ret.dists = dists;
  return ret;
}

queue<system_clock::time_point> queries_queue;

void wait_to_query() {
  if (sz(queries_queue) < 3) {
    return;
  }
  return;  // FIXME
  auto now = system_clock::now();
  auto elapsed = duration_cast<milliseconds>(now - queries_queue.front());
  auto timelimit = milliseconds(1000);
  if (elapsed < timelimit) {
    auto next_turn_tp = queries_queue.front() + timelimit;
    sleep_wait(next_turn_tp);
  }
}

void did_query() {
  auto now = system_clock::now();
  queries_queue.push(now);
  while (sz(queries_queue) > 3) {
    queries_queue.pop();
  }
}

#define QUERY(f) [&](){ httplib::Result res; for (int attempt = 3; attempt--; ) { wait_to_query(); res = f; did_query(); if (res->status == 200) break; dbg(res->status, res->body); }; return res; }()

void permanent_draw(RewindClient& rc) {
  rc.set_layer(0, true);
  for (int i = 0; i < W; ++i) {
    for (int j = 0; j < H; ++j) {
      int x1 = i * S;
      int y1 = j * S;
      rc.rectangle(Vec2{x1, y1}, Vec2{S, S}, BLACK);
      int w = 1;
      rc.rectangle(Vec2{x1 + w, y1 + w}, Vec2{S - 2 * w, S - 2 * w}, WHITE, true);
      rc.popup(Vec2{x1, y1}, Vec2{S, S}, "x: %d, y: %d", i, j);
    }
  }
}

void draw(RewindClient& rc, int iter, int max_turns) {
  int w = 5;
  rc.set_layer(1);
  rc.set_layer_name(1, "obstacles & walls");
  for (auto& obstacle : obstacles) {
    int x = obstacle.x * S;
    int y = obstacle.y * S;
    rc.rectangle(Vec2{x + w, y + w}, Vec2{S - 2 * w, S - 2 * w}, GREEN, true);
  }
  for (auto& wall : walls) {
    int x = wall.x * S;
    int y = wall.y * S;
    rc.rectangle(Vec2{x + w, y + w}, Vec2{S - 2 * w, S - 2 * w}, GRAY, true);
  }

  {
    rc.set_layer(6);
    rc.set_layer_name(6, "fog");
    rc.set_opacity(64);
    for (auto& [x, y] : fog) {
      auto color = tiles[x][y].type == OBSTACLE ? GREEN : GRAY;
      rc.rectangle(Vec2{x * S + w, y * S + w}, Vec2{S - 2 * w, S - 2 * w}, color, true);
    }
    rc.set_opacity(255);
  }

  rc.set_layer(2);
  rc.set_layer_name(2, "walls");
  for (auto& bomb : bombs) {
    int x = bomb.x * S;
    int y = bomb.y * S;
    rc.circle(Vec2{x + S / 2, y + S / 2}, S / 2 - w / 2, RED, !bomb.planned);
  }

  rc.set_layer(3);
  rc.set_layer_name(3, "bombers");
  for (auto& bomber : bombers) {
    int x = bomber.x * S;
    int y = bomber.y * S;
    rc.circle(Vec2{x + S / 2, y + S / 2}, S / 2 - w, BLUE, true);
  }

  if (bombers.size()) {
    int lx = bombers[0].x;
    int ly = bombers[0].y;
    int rx = bombers[0].x;
    int ry = bombers[0].y;
    for (auto& bomber : bombers) {
      lx = min(lx, bomber.x);
      ly = min(ly, bomber.y);
      rx = max(rx, bomber.x);
      ry = max(ry, bomber.y);
    }
    int bb = max(rx - lx, ry - ly) + 10;
    int sx = bombers_x * S;
    int sy = bombers_y * S;
    rc.camera_view("Our bombers", Vec2{sx, sy}, bb * S);
  }

  rc.set_layer(4);
  rc.set_layer_name(4, "enemies");
  for (auto& enemy : enemies) {
    int x = enemy.x * S;
    int y = enemy.y * S;
    rc.circle(Vec2{x + S / 2, y + S / 2}, S / 2 - w, BLUE);
  }

  rc.set_layer(7);
  rc.set_layer_name(7, "unknown");
  for (auto& [x, y] : unknown_tiles) {
    int dist = unknown_bfs_result.dists[x][y];
    if (dist == INF) {
      continue;
    }
    rc.rectangle(Vec2{x * S + w, y * S + w}, Vec2{S - 2 * w, S - 2 * w}, YELLOW, true);
  }
  rc.set_opacity(255);

  // counter_t++;
  // int radius = max_turns + 1;
  // for (auto& bomber : bombers) {
  //   for (int dx = -radius; dx <= radius; ++dx) {
  //     int shift = radius - abs(dx);
  //     for (int dy = -shift; dy <= shift; ++dy) {
  //       int x = bomber.x + dx;
  //       int y = bomber.y + dy;
  //       if (!inside(x, y)) {
  //         continue;
  //       }
  //       if (update_t[x][y] == counter_t) {
  //         continue;
  //       }
  //       update_t[x][y] = counter_t;

  //       int dist = unknown_bfs_result.dists[x][y];
  //       if (dist == INF) {
  //         continue;
  //       }
  //       rc.set_opacity(100 - dist * 100 / max_turns);
  //       rc.rectangle(Vec2{x * S + w, y * S + w}, Vec2{S - 2 * w, S - 2 * w}, PURPLE, true);
  //       rc.popup(Vec2{x * S + w, y * S + w}, Vec2{S - 2 * w, S - 2 * w}, "unknown dist: %d", dist);
  //     }
  //   }
  // }
  // rc.set_opacity(255);

  rc.set_layer(5);
  rc.set_layer_name(5, "mobs");
  for (auto& mob : mobs) {
    int x = mob.x * S;
    int y = mob.y * S;
    auto color = mob.type == "ghost"? MAGENTA : ORANGE;
    rc.rectangle(Vec2{x + w, y + w}, Vec2{S - 2 * w, S - 2 * w}, color, true);
  }
}

int round_loop(ArgumentParser &parser) {
  init_loop();
  string server_host = parser.get("host", "https://games.datsteam.dev");
  setup_client(server_host);

  string round_name = parser.get("round", "");
  string round_turn = parser.get("turn", "1");
  int total_iter = stoi(parser.get("iter", "0"));
  // bool run_locally = !round_name.empty();
  // dbg(run_locally);
  system_clock::time_point start_time, end_time;

  if (round_name.empty()) {
    tie(round_name, start_time, end_time) = wait_next_round();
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

  // auto load_json = [&](json &data, const string filename) {
  //   auto turn_folder = round_folder / round_turn;
  //   auto input_file = turn_folder / filename;
  //   if (!exists(input_file)) {
  //     throw runtime_error("File " + input_file.string() + " does not exist");
  //   }
  //   ifstream input_stream(input_file);
  //   data = json::parse(input_stream);
  // };

  const string arena_file = "arena.json";
  const string booster_file = "booster.json";
  const string logs_file = "logs.json";
  const string moves_file = "moves.json";
  const string result_file = "result.json";

  json booster_json;
  int prev_team_size = -1;
  for (int iter = 0; iter < total_iter || total_iter == 0; ++iter, rc.end_frame()) {
    auto start_clock = system_clock::now();
    auto start_clock_sec = std::chrono::duration<double>(start_clock.time_since_epoch()).count();
    json arena_json;
    // json logs_json;
    // if (run_locally) {
    //   assert(total_iter > 0);
    //   int int_round_turn = stoi(round_turn);
    //   round_turn = to_string(int_round_turn + 1);

    //   try {
    //     load_json(arena_json, arena_file);
    //     // load_json(logs_json, logs_file);
    //   } catch (const runtime_error &e) {
    //     cerr << "Error loading dump: " << e.what() << nl;
    //     continue;
    //   }
    // } else {
    dbg(iter);
    {
      if (iter % 10 == 0) {
        auto booster_response = QUERY(client->Get("/api/booster"));
        if (booster_response->status != 200) {
          dbg(booster_response->status, booster_response->body);
          return 0;
        }
        booster_json = json::parse(booster_response->body);
        save_json(booster_json, booster_file);

        booster = Booster::from_json(booster_json["state"]);

        if (booster.points > 0) {
          auto make_booster = [&](string s) {
            auto booster_json = json::object();
            booster_json["booster"] = s;
            QUERY(client->Post("/api/booster", booster_json.dump(), "application/json"));
          };

          if (booster.bombs < 2) {
            make_booster("bomb_count");
          } else if (booster.bomb_delay == 8000) {
            make_booster("bomb_delay");
          } else if (booster.bomb_range == 1) {
            make_booster("bomb_range");
          } else if (booster.speed == 2) {
            make_booster("speed");
          } else if (booster.armor == 0) {
            make_booster("armor");
          } else if (booster.speed == 3) {
            make_booster("speed");
          } else if (booster.view == 5) {
            make_booster("vision");
          } else if (booster.armor == 1) {
            make_booster("armor");
          } else if (booster.speed == 4) {
            make_booster("speed");
          } else if (booster.view == 7) {
            make_booster("vision");
          } else if (booster.bombs < 3) {
            make_booster("bomb_count");
          } else {
            make_booster("vision");
          }
        }
      }

      auto arena_response = QUERY(client->Get("/api/arena"));
      if (arena_response->status != 200) {
        dbg(arena_response->status, arena_response->body);
        return 0;
      }
      arena_json = json::parse(arena_response->body);
      string arena_round = arena_json["round"];
      if (round_name != arena_round) {
        return 0;
      }
      round_turn = to_string(iter);
      // round_turn = to_string(arena_json["turnNo"]);

      // auto logs_response = client->Get("/api/logs");
      // if (logs_response->status != 200) {
      //     dbg(logs_response->status, logs_response->body);
      //     return 0;
      // }
      // logs_json = json::parse(logs_response->body);

      save_json(arena_json, arena_file);
      // save_json(logs_json, logs_file);
    }

    auto start_compute = system_clock::now();

    if (iter == 0) {
      W = arena_json["map_size"][0];
      H = arena_json["map_size"][1];
      permanent_draw(rc);
      init_round();
    }
  
    auto raw_score = (int)arena_json["raw_score"];
    dbg(round_turn, raw_score);
    read_json(arena_json);

    if (prev_team_size < sz(bombers)) {
      init_team();
    }
    prev_team_size = sz(bombers);

    init_tiles(iter);

    {
      map<string, PlannedBomb> planned_bombs_;
      for (auto& bomber : bombers) {
        if (!bomber.can_move && planned_bombs.count(bomber.id)) {
          auto& b = planned_bombs_[bomber.id] = planned_bombs[bomber.id];
          add_planned_bomb(b.x, b.y, b.t - start_clock_sec);
        }
      }
      planned_bombs = planned_bombs_;
    }

    init_bomb_times();
    init_obstacles();
    init_enemies();
    init_fog();

    auto json_bombers = json::array();
    int predicted_turns = 2 * booster.speed;
    int max_turns = 2 * booster.view;

    patrol_bfs_result = run_typed_bfs("patrol", max_turns);
    ghost_bfs_result = run_typed_bfs("ghost", max_turns);
    unknown_bfs_result = run_typed_bfs("unknown", INF);
    fog_bfs_result = run_typed_bfs("fog", INF);

    vector<BfsResult> bfs_results(sz(bombers));
    for (auto& bomber : bombers) {
      bomber.only_run = false;
    }
    for (;;) {
      double opt = -INF;
      int opt_bomber_idx = UNDEF;
      string opt_message = "";
      vector<Vec2> opt_way;
      BfsState opt_state = UNDEF_STATE;
      for (auto& bomber : bombers) {
        if (!bomber.can_move) {
          continue;
        }
        int x = bomber.x;
        int y = bomber.y;
        auto& bfs_result = bfs_results[bomber.index] = run_bfs(x, y, max_turns);

        int lx = max(0, x - max_turns);
        int ly = max(0, y - max_turns);
        int rx = min(W - 1, x + max_turns);
        int ry = min(H - 1, y + max_turns);
        // bool found = false;
        for (int tx = lx; tx <= rx; ++tx) {
          for (int ty = ly; ty <= ry; ++ty) {
            if (bfs_result.dists[tx][ty] == INF) {
              continue;
            }
            if (tiles[tx][ty].bomb_times.size()) {
              continue;
            }
            double score = tiles[tx][ty].obstacle_score();
            // found = true;

            double enemy_score = 0;
            if (bfs_result.dists[tx][ty] <= booster.speed) {
              enemy_score = tiles[tx][ty].enemies_score();
            }
            score += enemy_score * 0.1;

            double ghost_score = 0;
            double delta = abs(bfs_result.dists[tx][ty] / booster.speed + booster.bomb_delay - ghost_bfs_result.dists[tx][ty]);
            if (delta <= 1) {
              ghost_score = 0.1;
            }
            score += ghost_score;

            if (fog_bfs_result.dists[tx][ty] < INF) {
              score -= fog_bfs_result.dists[tx][ty] * 1e-3;
            }
            if (unknown_bfs_result.dists[tx][ty] < INF) {
              score -= unknown_bfs_result.dists[tx][ty] * 4e-3;
            }
            score += 1e-4 * rand() / (double)RAND_MAX;
            if (bomber.only_run) {
              double r = 0.99 + 0.02 * rand() / (double)RAND_MAX;
              score *= r;
            }

            double exploration_coeff = 1e-6;
            double exploration_score = (abs(tx - bombers_x) + abs(ty - bombers_y)) - (abs(tx - x) + abs(ty - y));
            score += exploration_score * exploration_coeff;

            score /= bfs_result.dists[tx][ty] + 1;

            if (chmax(opt, score)) {
              opt_bomber_idx = bomber.index;
              opt_state = {tx, ty, bfs_result.dists[tx][ty]};
              opt_message = "";
              if (enemy_score > 0) {
                opt_message += "E";
              }
              if (ghost_score > 0) {
                opt_message += "G";
              }
            }
          }
        }
      }
      dbg(opt_bomber_idx);
      if (opt_bomber_idx == UNDEF) {
        break;
      }

      auto& bomber = bombers[opt_bomber_idx];


      auto to_end = chrono::duration_cast<chrono::milliseconds>(end_time - start_clock);
      auto time_to_die = minutes(1) * (2 + sz(bombers));
      if (sz(bombers) < 3 && time_to_die < to_end) {
        opt_state = {bomber.x, bomber.y, 0};
      }

      auto& bfs_result = bfs_results[opt_bomber_idx];
      auto way = bfs_result.recovery_way(opt_state.x, opt_state.y, opt_state.t);
      bomber.can_move = false;

      if (!bomber.only_run) {
        planned_bombs[bomber.id] = {opt_state.x, opt_state.y, opt_state.t / booster.speed};
        add_planned_bomb(opt_state.x, opt_state.y, opt_state.t / booster.speed);
        init_bomb_times();
        init_obstacles();
        init_enemies();
        rc.log_text("Bomber #%d go to %d %d in %d turns: %s", bomber.index, opt_state.x, opt_state.y, opt_state.t, opt_message.c_str());
      }

      bool trimmed = sz(way) > predicted_turns;
      if (trimmed) {
        way.resize(predicted_turns);
      }

      auto json_bomber = json::object();
      json_bomber["id"] = bomber.id;
      auto json_path = json::array();
      for (auto& p : way) {
        auto json_p = json::array();
        json_p.push_back(p.x);
        json_p.push_back(p.y);
        json_path.push_back(json_p);
      }
      json_bomber["path"] = json_path;

      if (!trimmed && !bomber.only_run) {
        auto json_bombs = json::array();
        auto json_bomb = json::array();
        json_bomb.push_back(opt_state.x);
        json_bomb.push_back(opt_state.y);
        json_bombs.push_back(json_bomb);
        json_bomber["bombs"] = json_bombs;
      }
      json_bombers.push_back(json_bomber);

      if (!bomber.only_run && raw_score > 250) {
        for (auto& other_bomber : bombers) {
          int dist = abs(bomber.x - other_bomber.x) + abs(bomber.y - other_bomber.y);
          if (dist < 2) {
            other_bomber.only_run = true;
          }
        }
      }
    }
    auto move_json = json::object();
    move_json["bombers"] = json_bombers;

    rc.log_text("Turn: %s", round_turn.c_str());
    rc.log_text("Bombers: %d", sz(bombers));
    rc.log_text("Score: %d", (int)arena_json["raw_score"]);
    rc.log_text("Max turns: %d", max_turns);
    rc.log_text("Predicted turns: %d", predicted_turns);
    rc.log_text(booster_json["state"].dump(2).c_str());
    draw(rc, iter, max_turns);

    wait_to_query();
    // get current timestamp
    auto end_clock = system_clock::now();
    double end_clock_sec = std::chrono::duration<double>(end_clock.time_since_epoch()).count();
    for(auto& planned_bomb : planned_bombs) {
      planned_bomb.second.t += end_clock_sec;
    }
    auto elapsed = chrono::duration_cast<chrono::milliseconds>(end_clock - start_clock);
    auto computed = chrono::duration_cast<chrono::milliseconds>(end_clock - start_compute);
    dbg(elapsed, computed);

    save_json(move_json, moves_file);
    auto move_response = QUERY(client->Post("/api/move", move_json.dump(), "application/json"));
    auto move_result = json::parse(move_response->body);
    if (move_response->status != 200) {
      dbg(move_response->status, move_response->body);
    }
    save_json(move_result, result_file);
  }
  // if (run_locally) {
  //   exit(0);
  // }
  return 0;
}

int main(int argc, char **argv) {
  ArgumentParser parser;
  parser.parse(argc, argv);

  for (;;) {
    try {
      int result = round_loop(parser);
      dbg(result);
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