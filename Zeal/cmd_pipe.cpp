// TEST BUILD ONLY. See cmd_pipe.h.
#include "cmd_pipe.h"

#ifdef ZEAL_CMD_PIPE
#include <sddl.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "callbacks.h"
#include "camera_math.h"
#include "chat.h"
#include "commands.h"
#include "game_addresses.h"
#include "game_functions.h"
#include "game_structures.h"
#include "json.hpp"
#include "named_pipe.h"
#include "string_util.h"
#include "zeal.h"

// The detoured chat interpreter in commands.cpp: the same path as a line typed into the chat box, so
// Zeal's own commands, native slash commands, socials and # GM commands all behave as for a player.
void __fastcall InterpretCommand(int c, int unused, Zeal::GameStructures::Entity *player, const char *cmd);

namespace {
constexpr int kMaxWaitMs = 5000;
constexpr double kCommandsPerSecond = 20.0;  // Rate limit, with a burst of the same size.
constexpr size_t kMaxQueue = 200;
constexpr size_t kMaxLine = 4096;

std::string to_lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}

bool is_loopback_host(const std::string &host_port) {
  std::string host = host_port;
  if (!host.empty() && host.front() == '[') {  // [::1]:port
    auto end = host.find(']');
    host = (end == std::string::npos) ? host : host.substr(1, end - 1);
  } else if (std::count(host.begin(), host.end(), ':') == 1) {
    host = host.substr(0, host.find(':'));
  }
  host = to_lower(host);
  return host == "localhost" || host == "::1" || host.rfind("127.", 0) == 0;
}

// ---- v2 helpers (perception and steering). All callers run on the game thread and have checked
// is_in_game() and get_self().
using Entity = Zeal::GameStructures::Entity;
constexpr size_t kMaxSpawns = 150;
constexpr int kMaxRequestsPerFrame = 50;  // Bounds the work done per frame (cmds are also rate limited).
constexpr ULONGLONG kStuckMs = 1500;
constexpr ULONGLONG kSidestepMs = 700;
constexpr float kProgressUnits = 2.0f;      // Movement below this over kStuckMs counts as no progress.
constexpr float kFollowHysteresis = 3.0f;   // Follow mode resumes running beyond dist + this.
int *const kAutoRun = reinterpret_cast<int *>(0x00798600);

// Printable ASCII copy of a fixed-size game string (json dump throws on invalid UTF-8).
std::string clean(const char *s, size_t max_len = 64) {
  std::string out;
  if (!s) return out;
  for (size_t i = 0; i < max_len && s[i]; ++i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 0x20 && c < 0x7f) out.push_back(static_cast<char>(c));
  }
  return out;
}

std::string clean_name(const Entity *ent) {
  if (!ent) return "";
  char buf[sizeof(ent->Name) + 1] = {};
  memcpy(buf, ent->Name, sizeof(ent->Name));  // Entity::Name may not be terminated.
  return clean(Zeal::Game::trim_name(buf));
}

float round1(float v) { return std::round(v * 10.f) / 10.f; }

bool is_valid_entity(const Entity *ent) { return ent && ent->StructType == 0x03; }

const char *type_name(BYTE type) {
  switch (type) {
    case Zeal::GameEnums::EntityTypes::Player:
      return "pc";
    case Zeal::GameEnums::EntityTypes::NPC:
      return "npc";
    case Zeal::GameEnums::EntityTypes::NPCCorpse:
    case Zeal::GameEnums::EntityTypes::PlayerCorpse:
      return "corpse";
    default:
      return "unknown";
  }
}

const char *stance_name(BYTE stance) {
  switch (stance) {
    case Zeal::GameEnums::Stance::Standing:
      return "standing";
    case Zeal::GameEnums::Stance::Sitting:
      return "sitting";
    case Zeal::GameEnums::Stance::Ducking:
      return "ducking";
    case Zeal::GameEnums::Stance::Feigned:
      return "feigned";
    case Zeal::GameEnums::Stance::Dead:
      return "dead";
    case Zeal::GameEnums::Stance::Frozen:
      return "frozen";
    case Zeal::GameEnums::Stance::Looting:
      return "looting";
    default:
      return "unknown";
  }
}

int hp_pct(const Entity *ent) {
  if (!ent || ent->HpMax <= 0) return 0;
  return std::clamp(static_cast<int>(static_cast<long long>(ent->HpCurrent) * 100 / ent->HpMax), -100, 100);
}

float dist3(const Entity *a, const Entity *b) {
  float dx = a->Position.x - b->Position.x, dy = a->Position.y - b->Position.y, dz = a->Position.z - b->Position.z;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// EQ heading (0..512) that points from (x0, y0) to (x1, y1) in Entity::Position coordinates:
// heading 0 moves along +x (north, the first /loc number), 128 along +y (west), 256 along -x, 384 along -y.
float heading_to(float x0, float y0, float x1, float y1) {
  float h = std::atan2(y1 - y0, x1 - x0) * 256.f / 3.14159265f;
  if (h < 0) h += 512.f;
  if (h >= 512.f) h -= 512.f;
  return h;
}

float wrap_heading(float h) {
  h = std::fmod(h, 512.f);
  return (h < 0) ? h + 512.f : h;
}

bool in_water(const Entity *self) {
  const auto *ai = self ? self->ActorInfo : nullptr;
  return ai && (ai->IsSwimmingUnderwater || ai->SwimmingFeetTouchingWater || ai->MovementType == 7);
}

bool is_levitating(const Entity *self) {
  const auto *ai = self ? self->ActorInfo : nullptr;
  return ai && ai->LevitationMovementCounter != 0xFFFF;
}

Entity *mover_entity(Entity *self) {  // The entity that moves (the mount when mounted).
  Entity *c = Zeal::Game::get_controlled();
  return is_valid_entity(c) ? c : self;
}

bool finite_number(const nlohmann::json &j) { return j.is_number() && std::isfinite(j.get<double>()); }
}  // namespace

CmdPipe::CmdPipe(ZealService *zeal) {
  name += std::to_string(GetCurrentProcessId());
  zeal->callbacks->AddGeneric([this]() { main_loop(); });
  zeal->callbacks->AddGeneric(
      [this]() {
        last_gate_check = 0;  // Recheck now.
        if (nav.active) nav_stop("zoned", false, false);
      },
      callback_type::EnterZone);
  zeal->chat_hook->add_print_chat_callback([this](const char *data, int) { on_chat(data); });
  zeal->commands_hook->Add("/cmdpipe", {}, "TEST BUILD: local command pipe on|off (local test servers only)",
                           [this](std::vector<std::string> &args) {
                             if (args.size() > 1 && Zeal::String::compare_insensitive(args[1], "on"))
                               set_enabled(true);
                             else if (args.size() > 1 && Zeal::String::compare_insensitive(args[1], "off"))
                               set_enabled(false);
                             else
                             {
                               std::string why = "ok";
                               check_gate(why);
                               Zeal::Game::print_chat("cmd-pipe: %s, %s (%s), gate: %s, host tag %s",
                                                      enabled.get() ? "enabled" : "disabled", want_open ? "open" : "closed",
                                                      name.c_str(), why.c_str(), Zeal::Game::get_host_tag().c_str());
                             }
                             return true;
                           });
  pipe_thread = std::thread([this]() { thread_main(); });
}

CmdPipe::~CmdPipe() {
  end_thread = true;
  if (pipe_thread.joinable()) pipe_thread.join();
}

void CmdPipe::set_enabled(bool on) {
  if (on) {
    std::string why;
    if (!check_gate(why)) {
      Zeal::Game::print_chat(USERCOLOR_SHOUT, "cmd-pipe: refused, %s", why.c_str());
      return;
    }
  }
  enabled.set(on);
  last_gate_check = 0;
  Zeal::Game::print_chat("cmd-pipe: %s", on ? "enabled" : "disabled");
}

// Gate 2 of the spec: the login server must be loopback and the world must be a local test server.
bool CmdPipe::check_gate(std::string &why) const {
  if (!Zeal::Game::is_in_game()) {
    why = "not in game";
    return false;
  }
  std::ifstream file(Zeal::Game::get_game_path() / "eqhost.txt");
  if (!file) {
    why = "eqhost.txt not readable";
    return false;
  }
  bool in_login = false;
  int login_hosts = 0;
  std::string line;
  while (std::getline(file, line)) {
    std::string t = Zeal::String::trim_and_reduce_spaces(line);
    if (!t.empty() && t.front() == '[') {
      in_login = to_lower(t).find("login") != std::string::npos;
      continue;
    }
    auto q1 = t.find('"');
    auto q2 = (q1 == std::string::npos) ? q1 : t.find('"', q1 + 1);
    if (!in_login || q2 == std::string::npos) continue;
    ++login_hosts;
    if (!is_loopback_host(t.substr(q1 + 1, q2 - q1 - 1))) {
      why = "login server is not loopback";
      return false;
    }
  }
  if (login_hosts == 0) {
    why = "no login server in eqhost.txt";
    return false;
  }
  const std::string tag = to_lower(Zeal::Game::get_host_tag());
  if (tag.empty() || tag.find("pq.proj") != std::string::npos ||
      !(tag.rfind("_127.", 0) == 0 || tag == "_localhost" || tag == "_local" || tag.rfind("_192.168", 0) == 0 ||
        tag.rfind("_10.", 0) == 0)) {  // Loopback or a private LAN test server.
    why = "world host is not a local test server (" + tag + ")";
    return false;
  }
  return true;
}

void CmdPipe::update_gate() {
  ULONGLONG now = GetTickCount64();
  if (last_gate_check && now - last_gate_check < 1000) return;
  last_gate_check = now;
  std::string why;
  bool ok = enabled.get() && check_gate(why);
  if (ok != last_gate_ok) {
    if (ok)
      Zeal::Game::print_chat(USERCOLOR_SHOUT, "CMD PIPE: local, open (%s)", name.c_str());
    else if (enabled.get())
      Zeal::Game::print_chat(USERCOLOR_SHOUT, "CMD PIPE: closed, %s", why.c_str());
    last_gate_ok = ok;
  }
  want_open = ok;
}

void CmdPipe::on_chat(const char *data) {
  if (pending.empty() || !data) return;
  std::string s(data);
  s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return !std::isprint(c); }), s.end());
  for (auto &p : pending) p.chat.push_back(s);
}

void CmdPipe::main_loop() {
  update_gate();

  int ev = connection_event.exchange(0);
  // quiet:   if (ev == 1) Zeal::Game::print_chat(USERCOLOR_SHOUT, "CMD PIPE: client connected");
  // quiet:   if (ev == 2) Zeal::Game::print_chat(USERCOLOR_SHOUT, "CMD PIPE: client disconnected");

  ULONGLONG now = GetTickCount64();
  if (last_token_tick == 0) last_token_tick = now;
  tokens = min(kCommandsPerSecond, tokens + (now - last_token_tick) * kCommandsPerSecond / 1000.0);
  last_token_tick = now;

  // Commands are rate limited; queries, target, face and nav requests are cheap and bypass the limiter
  // (bounded per frame). Order is kept: a rate limited command at the front holds the ones behind it.
  for (int n = 0; n < kMaxRequestsPerFrame; ++n) {
    Request req;
    {
      std::scoped_lock lock(queue_mutex);
      if (queue.empty()) break;
      const bool limited = queue.front().kind == "cmd" || queue.front().kind.empty();
      if (limited && tokens < 1.0) break;
      if (limited) tokens -= 1.0;
      req = std::move(queue.front());
      queue.pop_front();
    }
    run(req);
  }

  nav_update();

  for (auto it = pending.begin(); it != pending.end();) {
    if (now >= it->due) {
      reply(it->id, it->cmd, true, "", it->chat);
      it = pending.erase(it);
    } else {
      ++it;
    }
  }
}

void CmdPipe::run(const Request &req) {
  const bool is_op = req.kind == "target" || req.kind == "face" || req.kind == "nav";
  if (!req.error.empty()) {
    if (is_op) return reply_op(req.id, req.kind.c_str(), false, req.error);
    return reply(req.id, req.cmd, false, req.error, {});
  }
  if (!want_open || !Zeal::Game::is_in_game() || !Zeal::Game::get_self()) {
    if (is_op) return reply_op(req.id, req.kind.c_str(), false, "not in game or gate closed");
    return reply(req.id, req.cmd, false, "not in game or gate closed", {});
  }
  if (is_op) return run_op(req);
  if (!req.query.empty()) {
    if (req.query == "state") return reply_state(req.id);
    if (req.query == "spawns") return reply_spawns(req);
    return reply(req.id, req.query, false, "unknown query", {});
  }
  // Visible audit trail in the chat window and log.
  Zeal::Game::print_chat("[cmd-pipe] %s", req.cmd.c_str());
  Pending p;
  p.id = req.id;
  p.cmd = req.cmd;
  p.due = GetTickCount64() + req.wait_ms;
  pending.push_back(p);
  InterpretCommand((int)Zeal::Game::get_game(), 0, Zeal::Game::get_self(), req.cmd.c_str());
}

void CmdPipe::reply(const std::string &id, const std::string &cmd, bool accepted, const std::string &error,
                    const std::vector<std::string> &chat) {
  auto *zeal = ZealService::get_instance();
  if (!zeal || !zeal->pipe) return;
  nlohmann::json data = {{"id", id}, {"cmd", cmd}, {"accepted", accepted}, {"chat", chat}};
  data["error"] = error.empty() ? nlohmann::json(nullptr) : nlohmann::json(error);
  zeal->pipe->write(data.dump(), pipe_data_type::command_result);
}

void CmdPipe::reply_state(const std::string &id) {
  auto *zeal = ZealService::get_instance();
  if (!zeal || !zeal->pipe) return;
  auto *self = Zeal::Game::get_self();
  auto *info = Zeal::Game::get_char_info();
  nlohmann::json data = {{"id", id}, {"query", "state"}, {"accepted", true}, {"error", nullptr}};
  data["name"] = self->Name;
  data["spawn_id"] = self->SpawnId;
  data["zone"] = self->ZoneId;
  data["hp"] = self->HpCurrent;
  data["hp_max"] = self->HpMax;
  if (info) {
    data["mana"] = info->Mana;
    data["mana_max"] = info->max_mana();
  }
  if (self->ActorInfo) {
    WORD casting = self->ActorInfo->CastingSpellId;
    data["casting_spell_id"] = (casting == 0xFFFF) ? -1 : (int)casting;
  }
  if (const auto *target = Zeal::Game::get_target(); is_valid_entity(target)) {
    data["target_id"] = target->SpawnId;
    data["target_name"] = clean_name(target);
    data["target_hp_pct"] = hp_pct(target);
    data["target_level"] = target->Level;
    data["target_type"] = type_name(target->Type);
    data["target_dist"] = round1(dist3(self, target));
  }
  data["loc"] = {{"x", self->Position.x}, {"y", self->Position.y}, {"z", self->Position.z}};
  data["heading"] = self->Heading;

  // ---- v2 fields.
  data["level"] = info ? (int)info->Level : (int)self->Level;
  data["class"] = info ? (int)info->Class : (int)self->Class;
  data["pitch"] = self->Pitch;
  data["standing_state"] = stance_name(self->StandingState);
  data["in_water"] = in_water(self);
  data["levitating"] = is_levitating(self);
  data["auto_attack"] = Zeal::Game::is_autoattacking();
  data["auto_run"] = *kAutoRun != 0;

  nlohmann::json gems = nlohmann::json::array();
  if (info) {
    const auto *ai = self->ActorInfo;
    const auto *display = Zeal::Game::get_display();
    const int game_time = display ? (int)display->GameTimeMs : 0;
    for (int i = 0; i < GAME_NUM_SPELL_GEMS; ++i) {
      int spell_id = info->MemorizedSpell[i];
      bool valid = spell_id > 0 && spell_id < GAME_NUM_SPELLS;
      nlohmann::json g = {{"gem", i + 1}, {"spell_id", valid ? spell_id : -1}};
      g["name"] = valid ? clean(Zeal::Game::get_spell_name(spell_id)) : "";
      if (valid && ai && display) {
        // Same test as the spell gem recast labels (labels.cpp), plus "not casting" and the fizzle lockout.
        int recast_left = max(0, (int)ai->RecastTimeout[i] - game_time);
        int fizzle_left = max(0, (int)ai->FizzleTimeout - game_time);
        bool casting = ai->CastingSpellId != 0xFFFF;
        g["ready"] = recast_left == 0 && fizzle_left == 0 && !casting;
        g["recast_ms"] = recast_left;
      }
      gems.push_back(g);
    }
  }
  data["gems"] = gems;

  nlohmann::json buffs = nlohmann::json::array();
  if (info) {
    for (int i = 0; i < GAME_NUM_BUFFS; ++i) {
      const auto &b = info->Buff[i];
      if (b.BuffType == 0 || b.SpellId == 0 || b.SpellId == 0xFFFF || b.SpellId >= GAME_NUM_SPELLS) continue;
      buffs.push_back({{"slot", i + 1},
                       {"spell_id", (int)b.SpellId},
                       {"name", clean(Zeal::Game::get_spell_name(b.SpellId))},
                       {"ticks", (int)b.Ticks}});
    }
  }
  data["buffs"] = buffs;

  const auto *pet = Zeal::Game::get_pet();
  if (is_valid_entity(pet))
    data["pet"] = {{"id", pet->SpawnId}, {"name", clean_name(pet)}, {"hp_pct", hp_pct(pet)}};
  else
    data["pet"] = nullptr;

  nlohmann::json group = nlohmann::json::array();
  if (const auto *gi = Zeal::Game::GroupInfo; gi && gi->is_in_group()) {
    for (int i = 0; i < GAME_NUM_GROUP_MEMBERS; ++i)
      if (gi->Names[i][0]) group.push_back(clean(gi->Names[i]));
  }
  data["group"] = group;
  data["nav"] = nav_json();
  zeal->pipe->write(data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                    pipe_data_type::command_result);
}

void CmdPipe::reply_op(const std::string &id, const char *op, bool accepted, const std::string &error,
                       nlohmann::json extra) {
  auto *zeal = ZealService::get_instance();
  if (!zeal || !zeal->pipe) return;
  if (!extra.is_object()) extra = nlohmann::json::object();
  extra["id"] = id;
  extra["op"] = op;
  extra["accepted"] = accepted;
  extra["error"] = error.empty() ? nlohmann::json(nullptr) : nlohmann::json(error);
  zeal->pipe->write(extra.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                    pipe_data_type::command_result);
}

// {"id", "query": "spawns", "radius": 400, "type": "npc"|"pc"|"corpse"|"all"}
void CmdPipe::reply_spawns(const Request &req) {
  auto *zeal = ZealService::get_instance();
  if (!zeal || !zeal->pipe) return;
  auto *self = Zeal::Game::get_self();
  float radius = 400.f;
  std::string type = "npc";
  size_t max_spawns = kMaxSpawns;
  std::vector<std::string> names;  // Optional lowercase substrings; a spawn must match one.
  try {
    if (req.body.contains("radius") && finite_number(req.body["radius"])) radius = req.body["radius"].get<float>();
    if (req.body.contains("type") && req.body["type"].is_string()) type = to_lower(req.body["type"].get<std::string>());
    if (req.body.contains("max") && finite_number(req.body["max"])) max_spawns = static_cast<size_t>(std::clamp(req.body["max"].get<float>(), 1.f, 400.f));
    if (req.body.contains("names") && req.body["names"].is_array())
      for (const auto &n : req.body["names"])
        if (n.is_string() && names.size() < 32) names.push_back(to_lower(n.get<std::string>()));
  } catch (const std::exception &) {
  }
  radius = std::clamp(radius, 1.f, 20000.f);
  if (type != "npc" && type != "pc" && type != "corpse" && type != "all")
    return reply(req.id, "spawns", false, "type must be npc, pc, corpse or all", {});

  struct Hit {
    float dist;
    Entity *ent;
  };
  std::vector<Hit> hits;
  int guard = 0;
  for (Entity *ent = Zeal::Game::get_entity_list(); ent && guard < 10000; ent = ent->Next, ++guard) {
    if (ent == self || !is_valid_entity(ent)) continue;
    const char *t = type_name(ent->Type);
    if (type != "all" && type != t) continue;
    if (!names.empty()) {
      const std::string nm = to_lower(clean_name(ent));
      bool ok = false;
      for (const auto &n : names)
        if (nm.find(n) != std::string::npos) { ok = true; break; }
      if (!ok) continue;
    }
    float d = dist3(self, ent);
    if (d <= radius) hits.push_back({d, ent});
  }
  std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.dist < b.dist; });
  const size_t total = hits.size();
  if (hits.size() > max_spawns) hits.resize(max_spawns);

  nlohmann::json spawns = nlohmann::json::array();
  for (const auto &h : hits) {
    const Entity *e = h.ent;
    nlohmann::json s = {{"id", e->SpawnId},
                        {"name", clean_name(e)},
                        {"type", type_name(e->Type)},
                        {"level", e->Level},
                        {"x", round1(e->Position.x)},
                        {"y", round1(e->Position.y)},
                        {"z", round1(e->Position.z)},
                        {"hp_pct", hp_pct(e)},
                        {"dist", round1(h.dist)},
                        {"heading", round1(e->Heading)},
                        {"is_pet", e->PetOwnerSpawnId != 0}};
    if (e->PetOwnerSpawnId) s["owner_id"] = e->PetOwnerSpawnId;
    spawns.push_back(std::move(s));
  }
  nlohmann::json data = {{"id", req.id}, {"query", "spawns"}, {"accepted", true}, {"error", nullptr}};
  data["radius"] = radius;
  data["type"] = type;
  data["total"] = total;
  data["truncated"] = total > hits.size();
  data["spawns"] = std::move(spawns);
  zeal->pipe->write(data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                    pipe_data_type::command_result);
}

// target_id / face_id / face / nav. Called with the gate open, in game and with get_self() valid.
void CmdPipe::run_op(const Request &req) {
  auto *self = Zeal::Game::get_self();
  const char *op = req.kind.c_str();
  try {
    if (req.kind == "target") {
      const auto &j = req.body["target_id"];
      if (!j.is_number_integer()) return reply_op(req.id, op, false, "target_id must be an integer");
      int id = j.get<int>();
      Entity *ent = (id > 0 && id < 0x7fff) ? Zeal::Game::get_entity_by_id(static_cast<short>(id)) : nullptr;
      if (!is_valid_entity(ent)) return reply_op(req.id, op, false, "spawn not found");
      Zeal::Game::set_target(ent);
      return reply_op(req.id, op, true, "",
                      {{"target_id", ent->SpawnId}, {"target_name", clean_name(ent)}, {"target_type", type_name(ent->Type)}});
    }
    if (req.kind == "face") {
      float x, y;
      if (req.body.contains("face_id")) {
        const auto &j = req.body["face_id"];
        if (!j.is_number_integer()) return reply_op(req.id, op, false, "face_id must be an integer");
        int id = j.get<int>();
        Entity *ent = (id > 0 && id < 0x7fff) ? Zeal::Game::get_entity_by_id(static_cast<short>(id)) : nullptr;
        if (!is_valid_entity(ent) || ent == self) return reply_op(req.id, op, false, "spawn not found");
        x = ent->Position.x;
        y = ent->Position.y;
      } else {
        const auto &f = req.body["face"];
        if (!f.is_object() || !f.contains("x") || !f.contains("y") || !finite_number(f["x"]) || !finite_number(f["y"]))
          return reply_op(req.id, op, false, "face needs numeric x and y");
        x = f["x"].get<float>();
        y = f["y"].get<float>();
      }
      Entity *mover = mover_entity(self);
      float h = heading_to(self->Position.x, self->Position.y, x, y);
      mover->Heading = h;
      if (mover != self) self->Heading = h;
      return reply_op(req.id, op, true, "", {{"heading", h}});
    }
    if (req.kind == "nav") return handle_nav(req);
  } catch (const std::exception &) {
    return reply_op(req.id, op, false, "bad arguments");
  }
  reply_op(req.id, op, false, "unknown request");
}

// {"nav": {"x","y","z","dist","swim"}} | {"nav": {"follow_id","dist"}} | {"nav": "stop"}
void CmdPipe::handle_nav(const Request &req) {
  auto *self = Zeal::Game::get_self();
  const auto &n = req.body["nav"];
  if (n.is_string()) {
    if (n.get<std::string>() != "stop") return reply_op(req.id, "nav", false, "nav must be an object or \"stop\"");
    if (nav.active) nav_stop("stopped");
    return reply_op(req.id, "nav", true, "", {{"nav", nav_json()}});
  }
  if (!n.is_object()) return reply_op(req.id, "nav", false, "nav must be an object or \"stop\"");
  if (self->StandingState == Zeal::GameEnums::Stance::Dead) return reply_op(req.id, "nav", false, "dead");

  Nav next;
  next.swim = n.contains("swim") && n["swim"].is_boolean() && n["swim"].get<bool>();
  if (n.contains("follow_id")) {
    if (!n["follow_id"].is_number_integer()) return reply_op(req.id, "nav", false, "follow_id must be an integer");
    int id = n["follow_id"].get<int>();
    Entity *ent = (id > 0 && id < 0x7fff) ? Zeal::Game::get_entity_by_id(static_cast<short>(id)) : nullptr;
    if (!is_valid_entity(ent) || ent == self) return reply_op(req.id, "nav", false, "spawn not found");
    next.follow = true;
    next.follow_id = id;
    next.dist = 15.f;
    next.x = ent->Position.x;
    next.y = ent->Position.y;
    next.z = ent->Position.z;
  } else {
    if (!n.contains("x") || !n.contains("y") || !finite_number(n["x"]) || !finite_number(n["y"]))
      return reply_op(req.id, "nav", false, "nav needs numeric x and y (or follow_id)");
    next.x = n["x"].get<float>();
    next.y = n["y"].get<float>();
    next.z = (n.contains("z") && finite_number(n["z"])) ? n["z"].get<float>() : self->Position.z;
  }
  if (n.contains("dist")) {
    if (!finite_number(n["dist"])) return reply_op(req.id, "nav", false, "dist must be a number");
    next.dist = n["dist"].get<float>();
  }
  next.dist = std::clamp(next.dist, 1.f, 500.f);

  if (nav.active) nav_stop("replaced");
  next.active = true;
  next.zone = self->ZoneId;
  next.progress_tick = GetTickCount64();
  next.px = self->Position.x;
  next.py = self->Position.y;
  next.pz = self->Position.z;
  nav = next;
  if (self->StandingState == Zeal::GameEnums::Stance::Sitting) self->ChangeStance(Stance::Stand);
  nav_update();  // Apply the first step now (may arrive at once).
  reply_op(req.id, "nav", true, "", {{"nav", nav_json()}});
}

void CmdPipe::nav_stop(const char *reason, bool stuck, bool touch_player) {
  if (nav.active) {
    *kAutoRun = 0;  // Global client flag (no player pointer involved).
    if (touch_player && nav.pitch_set && Zeal::Game::is_in_game()) {
      if (auto *self = Zeal::Game::get_self()) self->Pitch = 0.f;
    }
  }
  nav.active = false;
  nav.holding = false;
  nav.pitch_set = false;
  nav.sidestep_until = 0;
  nav.stuck = stuck;
  nav.reason = reason ? reason : "";
}

nlohmann::json CmdPipe::nav_json() const {
  nlohmann::json j = {{"active", nav.active},
                      {"mode", nav.follow ? "follow" : "point"},
                      {"x", round1(nav.x)},
                      {"y", round1(nav.y)},
                      {"z", round1(nav.z)},
                      {"dist", nav.dist},
                      {"swim", nav.swim},
                      {"dist_left", nav.dist_left < 0 ? nlohmann::json(nullptr) : nlohmann::json(round1(nav.dist_left))},
                      {"stuck", nav.stuck},
                      {"reason", nav.reason.empty() ? nlohmann::json(nullptr) : nlohmann::json(nav.reason)}};
  if (nav.follow) {
    j["follow_id"] = nav.follow_id;
    j["holding"] = nav.holding;
  }
  return j;
}

// Called every frame from main_loop. Steers the controlled entity toward the goal and holds auto-run.
void CmdPipe::nav_update() {
  if (!nav.active) return;
  if (!Zeal::Game::is_in_game()) return nav_stop("not in game", false, false);
  Entity *self = Zeal::Game::get_self();
  if (!self) return nav_stop("not in game", false, false);
  if (!want_open) return nav_stop("gate closed");
  if (self->ZoneId != nav.zone) return nav_stop("zoned", false, false);
  if (self->StandingState == Zeal::GameEnums::Stance::Dead) return nav_stop("died");

  if (nav.follow) {
    Entity *ent = Zeal::Game::get_entity_by_id(static_cast<short>(nav.follow_id));
    if (!is_valid_entity(ent) || ent == self) return nav_stop("target lost");
    nav.x = ent->Position.x;
    nav.y = ent->Position.y;
    nav.z = ent->Position.z;
  }

  const float dx = nav.x - self->Position.x, dy = nav.y - self->Position.y, dz = nav.z - self->Position.z;
  const float d2 = std::sqrt(dx * dx + dy * dy);
  const float d = nav.swim ? std::sqrt(d2 * d2 + dz * dz) : d2;
  nav.dist_left = d;
  const ULONGLONG now = GetTickCount64();
  Entity *mover = mover_entity(self);

  float heading = heading_to(self->Position.x, self->Position.y, nav.x, nav.y);
  if (d <= nav.dist || (nav.follow && nav.holding && d <= nav.dist + kFollowHysteresis)) {
    if (!nav.follow) return nav_stop("arrived");
    if (!nav.holding) *kAutoRun = 0;
    nav.holding = true;
    if (d2 > 1.f) mover->Heading = heading;  // Keep facing the leader.
    nav.progress_tick = now;
    nav.px = self->Position.x;
    nav.py = self->Position.y;
    nav.pz = self->Position.z;
    return;
  }
  nav.holding = false;

  if (now < nav.sidestep_until) heading = wrap_heading(heading + nav.sidestep_offset);
  mover->Heading = heading;
  if (mover != self) self->Heading = heading;

  if (nav.swim || in_water(self) || is_levitating(self)) {
    Vec3 goal(nav.x, nav.y, nav.z);
    self->Pitch = std::clamp(camera_math::get_pitch(self->Position, goal), -90.f, 90.f);
    nav.pitch_set = true;
  }
  *kAutoRun = 1;

  // Stuck detection: no real movement over kStuckMs while running.
  const float mx = self->Position.x - nav.px, my = self->Position.y - nav.py, mz = self->Position.z - nav.pz;
  const float moved = std::sqrt(mx * mx + my * my + ((nav.swim || in_water(self)) ? mz * mz : 0.f));
  if (moved >= kProgressUnits) {
    nav.progress_tick = now;
    nav.px = self->Position.x;
    nav.py = self->Position.y;
    nav.pz = self->Position.z;
    if (nav.unstick_used && now > nav.sidestep_until + 5000) nav.unstick_used = false;  // Recovered for a while.
  } else if (now - nav.progress_tick > kStuckMs) {
    if (!nav.unstick_used) {
      nav.unstick_used = true;
      nav.sidestep_until = now + kSidestepMs;
      nav.sidestep_offset = -nav.sidestep_offset;  // Alternate left / right between attempts.
      nav.progress_tick = now;
    } else {
      nav_stop("stuck", true);
    }
  }
}

// One request per line: {"id": "...", "cmd": "/cast 1", "wait_ms": 500} or {"id": "...", "query": "state"}.
void CmdPipe::parse_lines(std::string &buffer) {
  size_t pos;
  while ((pos = buffer.find('\n')) != std::string::npos) {
    std::string line = buffer.substr(0, pos);
    buffer.erase(0, pos + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.find_first_not_of(" \t") == std::string::npos) continue;
    Request req;
    try {
      auto j = nlohmann::json::parse(line);
      req.id = j.value("id", "");
      req.cmd = j.value("cmd", "");
      req.query = j.value("query", "");
      req.wait_ms = std::clamp(j.value("wait_ms", 500), 0, kMaxWaitMs);
      if (!req.cmd.empty())
        req.kind = "cmd";
      else if (!req.query.empty())
        req.kind = "query";
      else if (j.contains("target_id"))
        req.kind = "target";
      else if (j.contains("face_id") || j.contains("face"))
        req.kind = "face";
      else if (j.contains("nav"))
        req.kind = "nav";
      else
        req.error = "need cmd, query, target_id, face_id, face or nav";
      if (req.kind != "cmd") req.body = std::move(j);  // Commands need no body.
      if (req.cmd.size() > 500) req.error = "cmd too long";
      if (req.cmd.find_first_of("\r\n") != std::string::npos) req.error = "cmd has a line break";
    } catch (const std::exception &) {
      req.error = "bad json";
    }
    std::scoped_lock lock(queue_mutex);
    if (queue.size() >= kMaxQueue) {
      req.error = "queue full";
      queue.back() = req;  // Keep the size bounded but still answer the newest request.
    } else {
      queue.push_back(req);
    }
  }
  if (buffer.size() > kMaxLine) buffer.clear();
}

void CmdPipe::thread_main() {
  // Only the current user and SYSTEM, medium integrity label so an unelevated runner can connect to an
  // elevated client. Remote clients are rejected by the pipe mode.
  std::string sddl = "D:P(A;;GA;;;SY)";
  HANDLE token = nullptr;
  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    BYTE buf[256];
    DWORD len = 0;
    if (GetTokenInformation(token, TokenUser, buf, sizeof(buf), &len)) {
      LPSTR sid = nullptr;
      if (ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER *>(buf)->User.Sid, &sid)) {
        sddl += std::string("(A;;GA;;;") + sid + ")";
        LocalFree(sid);
      }
    }
    CloseHandle(token);
  }
  sddl += "S:(ML;;NW;;;ME)";
  PSECURITY_DESCRIPTOR sd = nullptr;
  ConvertStringSecurityDescriptorToSecurityDescriptorA(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr);
  SECURITY_ATTRIBUTES sa = {sizeof(sa), sd, FALSE};

  while (!end_thread) {
    if (!want_open || !sd) {
      Sleep(250);
      continue;
    }
    HANDLE h = CreateNamedPipeA(name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0,
                                65536, 0, &sa);
    if (h == INVALID_HANDLE_VALUE) {
      Sleep(1000);
      continue;
    }
    OVERLAPPED ov = {};
    ov.hEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    bool connected = false;
    if (ConnectNamedPipe(h, &ov)) {
      connected = true;
    } else {
      DWORD err = GetLastError();
      if (err == ERROR_PIPE_CONNECTED) {
        connected = true;
      } else if (err == ERROR_IO_PENDING) {
        while (!end_thread && want_open) {
          if (WaitForSingleObject(ov.hEvent, 250) == WAIT_OBJECT_0) {
            DWORD n = 0;
            connected = GetOverlappedResult(h, &ov, &n, FALSE) != 0;
            break;
          }
        }
        if (!connected) CancelIo(h);
      }
    }
    if (connected) {
      connection_event = 1;
      std::string buffer;
      char chunk[4096];
      while (!end_thread && want_open) {
        ResetEvent(ov.hEvent);
        DWORD n = 0;
        BOOL ok = ReadFile(h, chunk, sizeof(chunk), &n, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
          while (!end_thread && want_open && WaitForSingleObject(ov.hEvent, 250) == WAIT_TIMEOUT) {
          }
          if (end_thread || !want_open) {
            CancelIo(h);
            break;
          }
          ok = GetOverlappedResult(h, &ov, &n, FALSE);
        }
        if (!ok || n == 0) break;  // Client went away.
        buffer.append(chunk, n);
        parse_lines(buffer);
      }
      DisconnectNamedPipe(h);
      connection_event = 2;
    }
    CloseHandle(ov.hEvent);
    CloseHandle(h);
  }
  if (sd) LocalFree(sd);
}
#endif
