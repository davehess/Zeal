#pragma once
#include <Windows.h>

#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "game_packets.h"
#include "json.hpp"
#include "zeal_settings.h"

enum struct pipe_data_type { log, label, gauge, player, custom, raid, group, death, item, spell, consider, melee, cast
#ifdef ZEAL_CMD_PIPE
  ,
  command_result = 14  // Harness build only: reply to a command sent on the command pipe.
#endif
};

struct pipe_data {
  pipe_data_type type;
  std::string data;
  std::string character;
  pipe_data(pipe_data_type _type, std::string _data);
  pipe_data() : type(pipe_data_type::custom), data{""}, character{""} {};

  nlohmann::json serialize() const {
    return nlohmann::json{{"type", type}, {"data_len", data.length()}, {"data", data}, {"character", character}};
  }

  void deserialize(nlohmann::json json_obj) {
    type = json_obj["type"];
    data = json_obj["data"];
  }
};

class NamedPipe {
 public:
  NamedPipe(class ZealService *zeal);
  ~NamedPipe();
  void chat_msg(const char *data, int color_index);
  void write(std::string data, pipe_data_type data_type);
  void write(std::string data);
  void write(const char *format, ...);
  void main_loop();
  void update_delay(unsigned new_delay);

  bool is_connected() const { return pipe_handles.size() != 0; }

  // The /pipemelee handler, also called by the options window. is_pipe_melee() is the saved setting.
  bool parse_pipemelee_command(const std::vector<std::string> &args);
  bool is_pipe_melee() const { return pipe_melee.get(); }
  // The /pipecasts handler, also called by the options window. is_pipe_casts() is the saved setting.
  bool parse_pipecasts_command(const std::vector<std::string> &args);
  bool is_pipe_casts() const { return pipe_casts.get(); }

 private:
  // How long an auto consider's reply is still expected (and kept out of chat). Generous so a lagged
  // reply stays quiet; zoning drops any that are still pending.
  static constexpr ULONGLONG kAutoConsiderTimeoutMs = 30000;

  void write_item(int item_id, const std::string &name);
  void write_death(const Zeal::Packets::Death_Struct &death);
  void write_spell_action(const Zeal::Packets::Action_Struct &action);
  void update_pipe_spells(const std::string &mode);
  void write_consider(const Zeal::Packets::Consider_Struct &consider);
  void note_animation(const Zeal::Packets::Animation_Struct &anim);
  void write_melee(const Zeal::Packets::Damage_Struct &dmg);
  void write_press(UINT opcode, const char *buffer, UINT len);
  void write_cast(const Zeal::Packets::BeginCast_Struct &cast);
  void auto_consider();
  bool handle_consider(const Zeal::Packets::Consider_Struct &consider);
  void add_new_pipe_handle(const HANDLE &handle);
  void update_pipe_handles();
  ZealSetting<int> pipe_delay = {100, "Zeal", "PipeDelay", false};
  ZealSetting<bool> pipe_verbose = {false, "Zeal", "PipeVerbose", false};
  ZealSetting<int> pipe_spells = {0, "Zeal", "PipeSpells", false};  // 0 off, 1 detrimental only, 2 all.
  ZealSetting<bool> pipe_consider = {false, "Zeal", "PipeConsider", false};
  ZealSetting<bool> pipe_melee = {false, "Zeal", "PipeMelee", false};  // Own melee swings, default off.
  // Last animation packet for our own melee swing, used to tell main hand from off hand.
  ULONGLONG last_anim_tick = 0;
  int last_anim_action = 0;
  // Last press of each skill, by skill id, until the special attack it started arrives (see write_melee).
  static constexpr ULONGLONG kPressMatchMs = 1500;
  static constexpr int kPressSkills = 100;  // Above the highest skill id (Taunt, 73).
  ULONGLONG press_tick[kPressSkills] = {};  // indexed by the damage type the server sends back, not the skill id
  int press_skill[kPressSkills] = {};       // the skill pressed for that damage type (a flying kick, not a kick)
  ZealSetting<bool> pipe_casts = {false, "Zeal", "PipeCasts", false};  // Who began casting, default off.
  int last_target_id = 0;                              // Spawn id of the target at the last auto_consider() check.
  // Spawn id -> request time of the consider auto_consider() sent and hasn't seen a reply to (one per spawn).
  std::unordered_map<int, ULONGLONG> auto_considers;
  bool end_thread = false;
  std::string name = "\\\\.\\pipe\\zeal_";
  std::vector<HANDLE> pipe_handles;
  std::vector<HANDLE> pipe_handle_queue;  // Mutex protected transfer queue.
  std::thread pipe_thread;
  std::mutex pipe_handle_mutex;
};
