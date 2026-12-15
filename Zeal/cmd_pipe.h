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

  // True when every Host entry in the text is a loopback or private address (see README) and none names the
  // live server. Literal text only: nothing is ever resolved.
  static bool hosts_are_local(const std::string &eqhost_text);

 private:
  static constexpr size_t kMaxLineChars = 255;
  static constexpr size_t kMaxPendingLines = 64;
  static constexpr size_t kMaxCaptureLines = 200;
  static constexpr size_t kMaxIdChars = 32;
  static constexpr ULONGLONG kMinExecuteGapMs = 100;
  static constexpr ULONGLONG kCaptureWindowMs = 750;

  struct Command {
    std::string id;
    std::string cmd;
  };
  struct Capture {
    std::string id;
    std::string cmd;
    long long ran_at_ms = 0;
    ULONGLONG started = 0;
    std::vector<std::string> lines;
  };

  bool gate_allows_pipe() const;
  void start_pipe();
  void stop_pipe();
  void set_enabled(bool on);
  void main_loop();
  void send_finished_captures(bool flush_all);
  void server_thread();
  void read_lines(HANDLE pipe_handle);
  void accept_line(const std::string &line);
  void post_message(const std::string &msg);

  class ZealService *zeal = nullptr;
  ZealSetting<bool> command_pipe = {false, "Zeal", "CommandPipe", false};
  std::string name = "\\\\.\\pipe\\zeal_cmd_";
  bool gate_ok = false;           // eqhost.txt check, evaluated once at startup.
  bool running = false;           // Main thread only: whether the server thread exists.
  bool announce_pending = true;   // Main thread only: print the status lines at the next in-game tick.
  bool created_message_pending = false;
  ULONGLONG last_execute_tick = 0;
  std::vector<Capture> captures;  // Main thread only (chat callback and main loop both run there).
  std::atomic<bool> end_thread{false};
  std::thread pipe_thread;
  std::mutex queue_mutex;  // Guards both queues below.
  std::deque<Command> pending_lines;
  std::deque<std::string> worker_messages;
};
#endif  // ZEAL_CMD_PIPE
