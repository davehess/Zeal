#pragma once
#include <Windows.h>

#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "game_packets.h"
#include "json.hpp"
#include "zeal_settings.h"

enum struct pipe_data_type {
  log, label, gauge, player, custom, raid, group, death, item, spell, consider
#ifdef ZEAL_CMD_PIPE
  ,
  command_result = 14  // Harness build only: reply to a command sent on the command pipe. 14 follows cast = 12, aa = 13.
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

  // /pipefile: mirror the pipe's state messages and recent events into Logs/zeal_live_<name>.json.
  bool get_pipe_file() const { return pipe_file.get(); }
  void set_pipe_file(bool enable);

 private:
  // The pipe data is built when a client is connected or the snapshot file is on.
  bool is_active() const { return is_connected() || pipe_file.get(); }
  void snapshot_record(const std::string &data, pipe_data_type data_type);
  void snapshot_clear(pipe_data_type data_type);
  void snapshot_write();  // Called from main_loop(); returns at once when pipe_file is off.
  void snapshot_remove_file();

  // How long an auto consider's reply is still expected (and kept out of chat). Generous so a lagged
  // reply stays quiet; zoning drops any that are still pending.
  static constexpr ULONGLONG kAutoConsiderTimeoutMs = 30000;

  void write_item(int item_id, const std::string &name);
  void write_death(const Zeal::Packets::Death_Struct &death);
  void write_spell_action(const Zeal::Packets::Action_Struct &action);
  void update_pipe_spells(const std::string &mode);
  void write_consider(const Zeal::Packets::Consider_Struct &consider);
  void auto_consider();
  bool handle_consider(const Zeal::Packets::Consider_Struct &consider);
  void add_new_pipe_handle(const HANDLE &handle);
  void update_pipe_handles();
  ZealSetting<int> pipe_delay = {100, "Zeal", "PipeDelay", false};
  ZealSetting<bool> pipe_verbose = {false, "Zeal", "PipeVerbose", false};
  ZealSetting<int> pipe_spells = {0, "Zeal", "PipeSpells", false};  // 0 off, 1 detrimental only, 2 all.
  ZealSetting<bool> pipe_consider = {false, "Zeal", "PipeConsider", false};
  ZealSetting<bool> pipe_file = {false, "Zeal", "PipeFile", false};
  // Snapshot state (only touched while pipe_file is on). The latest message of each state type, plus
  // a ring of the most recent events, all kept as parsed json so the file is a single document.
  static constexpr size_t kSnapshotMaxEvents = 40;
  // Once a second by default; /pipefile fast writes every 250 ms.
  ZealSetting<bool> pipe_file_fast = {false, "Zeal", "PipeFileFast", false};
  static constexpr ULONGLONG kSnapshotRetryMs = 10000;
  struct SnapshotEvent {
    int type;
    long long at;
    nlohmann::json data;
  };
  std::map<pipe_data_type, nlohmann::json> snapshot_state;
  std::deque<SnapshotEvent> snapshot_events;
  bool snapshot_dirty = false;
  unsigned long long snapshot_seq = 0;
  ULONGLONG snapshot_last_write = 0;
  ULONGLONG snapshot_retry_after = 0;
  std::string snapshot_path;  // Last file written; empty when none exists from this session.
  // The file stays open for the session, created FILE_ATTRIBUTE_TEMPORARY and rewritten in place with no flush, so
  // Windows can keep it in its cache instead of writing it to the drive (a request, not a guarantee).
  HANDLE snapshot_handle = INVALID_HANDLE_VALUE;
  bool snapshot_announced = false;  // The "pipe file on" chat lines, once per turn-on.
  bool snapshot_no_logs_announced = false;  // The "no Logs folder yet" chat line, once per turn-on.
  void snapshot_close();
  void snapshot_announce(const std::string &path, size_t bytes);
  int last_target_id = 0;                            // Spawn id of the target at the last auto_consider() check.
  // Spawn id -> request time of the consider auto_consider() sent and hasn't seen a reply to (one per spawn).
  std::unordered_map<int, ULONGLONG> auto_considers;
  bool end_thread = false;
  std::string name = "\\\\.\\pipe\\zeal_";
  std::vector<HANDLE> pipe_handles;
  std::vector<HANDLE> pipe_handle_queue;  // Mutex protected transfer queue.
  std::thread pipe_thread;
  std::mutex pipe_handle_mutex;
};
