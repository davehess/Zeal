#pragma once
#ifdef ZEAL_TEST_HARNESS
// Test harness only. Compiled out of every other build. See the README section
// "Test harness command pipe (harness builds only)".
#include <Windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

class CmdPipe {
 public:
  CmdPipe(class ZealService *zeal);
  ~CmdPipe();

  // True when every Host entry in the text is a literal IPv4 address in 127/8, 10/8, 172.16/12 or 192.168/16.
  static bool hosts_are_local(const std::string &eqhost_text);

 private:
  static constexpr size_t kMaxLineChars = 255;
  static constexpr size_t kMaxPendingLines = 64;
  static constexpr ULONGLONG kMinExecuteGapMs = 100;

  bool gate_allows_pipe() const;
  void main_loop();
  void server_thread();
  void read_lines(HANDLE pipe_handle);
  void accept_line(const std::string &line);
  void post_message(const std::string &msg);

  std::string name = "\\\\.\\pipe\\zeal_cmd_";
  bool enabled = false;
  bool announced = false;
  ULONGLONG last_execute_tick = 0;
  std::string startup_message;  // Printed from the main thread at the first zone-in.
  std::atomic<bool> end_thread{false};
  std::thread pipe_thread;
  std::mutex queue_mutex;  // Guards both queues below.
  std::deque<std::string> pending_lines;
  std::deque<std::string> worker_messages;
};
#endif  // ZEAL_TEST_HARNESS
