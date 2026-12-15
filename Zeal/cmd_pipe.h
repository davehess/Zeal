#ifdef ZEAL_CMD_PIPE
#pragma once
// Test harness only. Compiled out of every other build. See the README section
// "Test harness command pipe (harness builds only)".
#include <Windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "zeal_settings.h"

class CmdPipe {
 public:
  CmdPipe(class ZealService *zeal);
  ~CmdPipe();

  // True when every Host entry in the text is a loopback literal (127/8, localhost, ::1) or a literal private IPv4
  // (10/8, 172.16/12, 192.168/16) and none names the live server. Text only: nothing is ever resolved.
  // On failure `why` says which entry failed.
  static bool hosts_are_local(const std::string &eqhost_text, std::string &why);

 private:
  static constexpr size_t kMaxLineChars = 255;
  static constexpr size_t kMaxPendingLines = 64;
  static constexpr size_t kMaxPendingReplies = 256;
  static constexpr size_t kMaxCaptureLines = 200;
  static constexpr size_t kMaxIdChars = 32;
  static constexpr ULONGLONG kMinExecuteGapMs = 100;  // At most 10 commands a second.
  static constexpr int kDefaultWaitMs = 500;
  static constexpr int kMaxWaitMs = 5000;

  struct Command {
    std::string id;
    std::string cmd;
    int wait_ms = kDefaultWaitMs;
  };
  struct Reply {  // A finished (usually rejected) request, sent by the main thread.
    std::string id;
    std::string cmd;
    bool accepted = false;
    std::string error;
    std::vector<std::string> chat;
    bool state_query = false;  // {"query":"state"}: name, zone and in-game are filled in on the main thread.
  };
  struct Capture {
    Command command;
    ULONGLONG started = 0;
    std::vector<std::string> chat;
  };

  bool evaluate_gate(bool check_world, std::string &why) const;
  void start_pipe();
  void stop_pipe(const char *reject_reason);
  void set_enabled(bool on);
  void recheck_at_zone_in();
  void main_loop();
  void render_indicator();
  void send_reply(const Reply &reply);
  void queue_reply(Reply reply);  // Any thread.
  void flush_replies();           // Main thread.
  void send_finished_captures(bool flush_all);
  void server_thread();
  void read_lines(HANDLE pipe_handle);
  void accept_line(const std::string &line);
  void post_message(const std::string &msg);

  class ZealService *zeal = nullptr;
  ZealSetting<bool> command_pipe = {false, "Zeal", "CommandPipe", false};
  std::string name = "\\\\.\\pipe\\zeal_cmd_";
  bool running = false;          // Main thread only: whether the server thread exists.
  bool announce_pending = true;  // Main thread only: re-check the gate and print the status at the next in-game tick.
  bool created_message_pending = false;
  ULONGLONG last_execute_tick = 0;
  std::vector<Capture> captures;  // Main thread only (chat callback and main loop both run there).
  std::atomic<bool> end_thread{false};
  std::thread pipe_thread;
  std::mutex queue_mutex;  // Guards the three queues below.
  std::deque<Command> pending_lines;
  std::deque<Reply> replies;
  std::deque<std::string> worker_messages;
};
#endif  // ZEAL_CMD_PIPE
