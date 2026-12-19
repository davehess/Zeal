#pragma once
// TEST BUILD ONLY. Inbound command pipe for driving the client from a local test runner.
// Compiled only when ZEAL_CMD_PIPE is defined (msbuild /p:zeal_cmd_pipe=1). Never part of a release build.
// See D:\EQServer\quarm-docker\docs\zeal-command-pipe-spec.md for the design and the safety gates.
#ifdef ZEAL_CMD_PIPE
#include <Windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "json.hpp"
#include "zeal_settings.h"

class CmdPipe {
 public:
  explicit CmdPipe(class ZealService *zeal);
  ~CmdPipe();

 private:
  struct Request {
    std::string id;
    std::string kind;   // "cmd", "query", "target", "face" or "nav" (see docs/zeal-pipe-v2.md).
    std::string cmd;    // A chat line, run as if typed.
    std::string query;  // Or a read-only query ("state", "spawns").
    int wait_ms = 500;  // How long to collect chat lines for the reply.
    std::string error;  // Set when the line could not be parsed.
    nlohmann::json body;  // The whole parsed request (arguments of target/face/nav/spawns).
  };
  // Steering state (v2 "nav"). Coordinates are Entity::Position (x, y, z), the same values state.loc reports.
  struct Nav {
    bool active = false;
    bool follow = false;     // Follow a spawn until stopped, instead of going to a point.
    int follow_id = 0;
    float x = 0, y = 0, z = 0;  // Goal (follow mode: the spawn's last seen position).
    float dist = 12;
    bool swim = false;          // Use 3D distance and always steer pitch.
    DWORD zone = 0;
    bool holding = false;       // Follow mode: within dist, auto-run released.
    bool pitch_set = false;
    float dist_left = -1;
    bool stuck = false;
    std::string reason;         // Why the last nav ended: arrived, stopped, stuck, zoned, died, ...
    ULONGLONG progress_tick = 0;
    float px = 0, py = 0, pz = 0;  // Position at progress_tick.
    bool unstick_used = false;
    ULONGLONG sidestep_until = 0;
    float sidestep_offset = 128;  // Heading offset while side-stepping (128 = 90 degrees left).
  };
  struct Pending {
    std::string id;
    std::string cmd;
    ULONGLONG due = 0;
    std::vector<std::string> chat;
  };

  void main_loop();
  void on_chat(const char *data);
  void update_gate();
  bool check_gate(std::string &why) const;
  void run(const Request &req);
  void reply(const std::string &id, const std::string &cmd, bool accepted, const std::string &error,
             const std::vector<std::string> &chat);
  void reply_state(const std::string &id);
  void reply_spawns(const Request &req);
  void reply_op(const std::string &id, const char *op, bool accepted, const std::string &error,
                nlohmann::json extra = nlohmann::json::object());
  void run_op(const Request &req);
  void handle_nav(const Request &req);
  void nav_update();
  void nav_stop(const char *reason, bool stuck = false, bool touch_player = true);
  nlohmann::json nav_json() const;
  void thread_main();
  void parse_lines(std::string &buffer);
  void set_enabled(bool on);

  ZealSetting<bool> enabled = {false, "Zeal", "CommandPipe", false};

  std::atomic<bool> end_thread{false};
  std::atomic<bool> want_open{false};  // enabled && gate passes; read by the pipe thread.
  std::atomic<int> connection_event{0};  // 1 connected, 2 disconnected; consumed by main_loop.
  std::string gate_reason;
  bool last_gate_ok = false;
  ULONGLONG last_gate_check = 0;

  std::mutex queue_mutex;
  std::deque<Request> queue;  // Filled by the pipe thread, drained on the game thread.
  std::vector<Pending> pending;
  double tokens = 0;  // Rate limiter.
  ULONGLONG last_token_tick = 0;
  Nav nav;  // Game thread only.

  std::string name = "\\\\.\\pipe\\zeal_cmd_";
  std::thread pipe_thread;
};
#endif
