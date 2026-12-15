#ifdef ZEAL_CMD_PIPE
// Test harness only. Compiled out of every other build. See the README section
// "Test harness command pipe (harness builds only)".
#include "cmd_pipe.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>

#include "callbacks.h"
#include "chat.h"
#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "json.hpp"
#include "named_pipe.h"
#include "zeal.h"

static std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

static std::string trim(const std::string &s) {
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

static bool all_digits_port(const std::string &port) {
  if (port.empty() || port.size() > 5) return false;
  for (char c : port)
    if (!isdigit(static_cast<unsigned char>(c))) return false;
  return true;
}

// Parses "a.b.c.d" or "a.b.c.d:port". Literal dotted IPv4 only, no hostnames and no lookups of any kind.
static bool parse_ipv4_host(const std::string &value, unsigned (&octets)[4]) {
  std::string addr = value;
  size_t colon = addr.find(':');
  if (colon != std::string::npos) {
    if (!all_digits_port(addr.substr(colon + 1))) return false;
    addr.resize(colon);
  }
  size_t pos = 0;
  for (int i = 0; i < 4; ++i) {
    size_t end = (i < 3) ? addr.find('.', pos) : addr.size();
    if (end == std::string::npos || end == pos || end - pos > 3) return false;
    std::string part = addr.substr(pos, end - pos);
    if (part.size() > 1 && part[0] == '0') return false;  // No leading zeros (octal ambiguity).
    unsigned v = 0;
    for (char c : part) {
      if (!isdigit(static_cast<unsigned char>(c))) return false;
      v = v * 10 + (c - '0');
    }
    if (v > 255) return false;
    octets[i] = v;
    pos = end + 1;
  }
  return true;
}

// Loopback (127/8) or private (10/8, 172.16/12, 192.168/16) IPv4.
static bool is_local_ipv4(const unsigned (&o)[4]) {
  return o[0] == 127 || o[0] == 10 || (o[0] == 172 && o[1] >= 16 && o[1] <= 31) || (o[0] == 192 && o[1] == 168);
}

// The literal strings "localhost" and "::1" (optionally bracketed, optionally with a port) are accepted as text.
static bool is_loopback_literal(const std::string &value) {
  std::string v = lower(value);
  if (v == "::1" || v == "[::1]") return true;
  if (v.rfind("[::1]:", 0) == 0) return all_digits_port(v.substr(6));
  if (v == "localhost") return true;
  if (v.rfind("localhost:", 0) == 0) return all_digits_port(v.substr(10));
  return false;
}

bool CmdPipe::hosts_are_local(const std::string &eqhost_text) {
  std::istringstream stream(eqhost_text);
  std::string line;
  int host_count = 0;
  while (std::getline(stream, line)) {
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    if (_stricmp(trim(line.substr(0, eq)).c_str(), "Host") != 0) continue;
    ++host_count;
    std::string value = trim(line.substr(eq + 1));
    std::string low = lower(value);
    if (low.find("pq.proj") != std::string::npos || low.find("projectquarm") != std::string::npos) return false;
    unsigned octets[4];
    if (is_loopback_literal(value)) continue;
    if (!parse_ipv4_host(value, octets) || !is_local_ipv4(octets)) return false;
  }
  return host_count > 0;  // An empty file or one with no Host entry is refused.
}

// GATE. Evaluated once at startup. If this fails the pipe is never created, whatever the setting says.
bool CmdPipe::gate_allows_pipe() const {
  std::ifstream file(Zeal::Game::get_game_path() / "eqhost.txt", std::ios::binary);
  if (!file) return false;
  std::stringstream buffer;
  buffer << file.rdbuf();
  if (file.bad()) return false;
  return hosts_are_local(buffer.str());
}

CmdPipe::CmdPipe(ZealService *zeal_service) : zeal(zeal_service) {
  name += std::to_string(GetCurrentProcessId());
  gate_ok = gate_allows_pipe();
  zeal->callbacks->AddGeneric([this]() { main_loop(); });
  zeal->callbacks->AddGeneric([this]() { announce_pending = true; }, callback_type::EnterZone);
  // Collect the chat lines for a command's result. Runs where chat is printed (the main thread). This is a
  // separate listener; the existing pipe's own chat hook is untouched.
  zeal->chat_hook->add_print_chat_callback([this](const char *data, int color_index) {
    if (captures.empty() || !data) return;
    std::string text(data);
    text.erase(std::remove_if(text.begin(), text.end(), [](unsigned char c) { return !std::isprint(c); }), text.end());
    if (text.size() > kMaxLineChars) text.resize(kMaxLineChars);
    for (auto &c : captures)
      if (c.lines.size() < kMaxCaptureLines) c.lines.push_back(text);
  });
  zeal->commands_hook->Add("/cmdpipe", {}, "harness build: /cmdpipe on|off opens or closes the command pipe",
                           [this](std::vector<std::string> &args) {
                             if (args.size() > 1 && (args[1] == "on" || args[1] == "off")) {
                               set_enabled(args[1] == "on");
                             } else {
                               Zeal::Game::print_chat("[harness] command pipe is %s (usage: /cmdpipe on|off)",
                                                      running ? "on" : "off");
                             }
                             return true;
                           });
  if (command_pipe.get() && gate_ok) start_pipe();
}

CmdPipe::~CmdPipe() { stop_pipe(); }

void CmdPipe::start_pipe() {
  if (running) return;
  end_thread = false;
  pipe_thread = std::thread([this]() { server_thread(); });
  running = true;
  created_message_pending = true;
}

void CmdPipe::stop_pipe() {
  if (!running && !pipe_thread.joinable()) return;
  end_thread = true;
  if (pipe_thread.joinable()) pipe_thread.join();  // Join, never detach.
  running = false;
  std::lock_guard<std::mutex> lock(queue_mutex);
  pending_lines.clear();
  worker_messages.clear();
}

// Main thread. Handles /cmdpipe on|off. The setting is the opt-in and the gate must also pass.
void CmdPipe::set_enabled(bool on) {
  command_pipe.set(on);
  if (!on) {
    if (running) {
      stop_pipe();
      Zeal::Game::print_chat("[harness] command pipe closed");
    } else {
      Zeal::Game::print_chat("[harness] command pipe is off");
    }
    return;
  }
  if (!gate_ok) {
    Zeal::Game::print_chat("[harness] command pipe off: eqhost.txt points at a non-local server");
    return;
  }
  start_pipe();
}

void CmdPipe::post_message(const std::string &msg) {
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (worker_messages.size() < 8) worker_messages.push_back(msg);
}

// Worker thread. Accepts "/command" or {"id":"<up to 32 chars>","cmd":"/..."}.
void CmdPipe::accept_line(const std::string &line) {
  Command command;
  if (!line.empty() && line[0] == '/') {
    command.cmd = line;
  } else if (!line.empty() && line[0] == '{') {
    try {
      nlohmann::json j = nlohmann::json::parse(line);
      if (!j.is_object() || !j.contains("id") || !j.contains("cmd") || !j["id"].is_string() ||
          !j["cmd"].is_string())
        return;
      command.id = j["id"].get<std::string>();
      command.cmd = j["cmd"].get<std::string>();
    } catch (...) {
      return;
    }
    if (command.id.size() > kMaxIdChars) return;
    for (unsigned char c : command.id)
      if (c < 0x20 || c == 0x7f) return;
  } else {
    return;
  }
  if (command.cmd.empty() || command.cmd[0] != '/' || command.cmd.size() > kMaxLineChars) return;
  for (unsigned char c : command.cmd)
    if (c < 0x20 || c == 0x7f) return;  // No control characters inside a command.
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (pending_lines.size() < kMaxPendingLines) pending_lines.push_back(std::move(command));  // Extras are dropped.
}

// Reads from a connected client until it disconnects or the thread is told to stop.
void CmdPipe::read_lines(HANDLE pipe_handle) {
  OVERLAPPED overlapped = {};
  overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
  if (!overlapped.hEvent) return;
  std::string line;
  bool discarding = false;  // Current line exceeded the limit: skip to the next newline.
  char buf[512];
  while (!end_thread) {
    ResetEvent(overlapped.hEvent);
    DWORD got = 0;
    BOOL ok = ReadFile(pipe_handle, buf, sizeof(buf), &got, &overlapped);
    if (!ok) {
      if (GetLastError() != ERROR_IO_PENDING) break;  // Client closed (ERROR_BROKEN_PIPE) or a real error.
      DWORD wait = WAIT_TIMEOUT;
      while (!end_thread && (wait = WaitForSingleObject(overlapped.hEvent, 100)) == WAIT_TIMEOUT) {
      }
      if (wait != WAIT_OBJECT_0) {
        CancelIo(pipe_handle);
        GetOverlappedResult(pipe_handle, &overlapped, &got, TRUE);
        break;
      }
      if (!GetOverlappedResult(pipe_handle, &overlapped, &got, FALSE)) break;
    }
    for (DWORD i = 0; i < got; ++i) {
      char c = buf[i];
      if (c == '\n') {
        if (!discarding) {
          if (!line.empty() && line.back() == '\r') line.pop_back();
          accept_line(line);
        }
        line.clear();
        discarding = false;
      } else if (!discarding) {
        line.push_back(c);
        if (line.size() > kMaxLineChars + 1) {  // +1 leaves room for a '\r' before the newline.
          line.clear();
          discarding = true;
        }
      }
    }
  }
  CloseHandle(overlapped.hEvent);
}

void CmdPipe::server_thread() {
  while (!end_thread) {
    // Inbound only, byte mode, default security (current user only), local clients only, one instance.
    HANDLE pipe_handle = CreateNamedPipeA(
        name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 512, 4096,
        NMPWAIT_USE_DEFAULT_WAIT, NULL);
    if (pipe_handle == INVALID_HANDLE_VALUE) {
      post_message("[harness] command pipe could not be created");
      Sleep(100);  // No spin on failure.
      continue;
    }
    OVERLAPPED overlapped = {};
    overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!overlapped.hEvent) {
      CloseHandle(pipe_handle);
      Sleep(100);
      continue;
    }
    bool connected = false;
    if (ConnectNamedPipe(pipe_handle, &overlapped)) {
      connected = true;
    } else {
      DWORD error = GetLastError();
      if (error == ERROR_PIPE_CONNECTED) {
        connected = true;  // Client connected between create and connect: success.
      } else if (error == ERROR_IO_PENDING) {
        DWORD wait = WAIT_TIMEOUT;
        while (!end_thread && (wait = WaitForSingleObject(overlapped.hEvent, 100)) == WAIT_TIMEOUT) {
        }
        if (wait == WAIT_OBJECT_0) {
          connected = true;
        } else {
          CancelIo(pipe_handle);
          DWORD ignored = 0;
          GetOverlappedResult(pipe_handle, &overlapped, &ignored, TRUE);
        }
      } else {
        Sleep(100);
      }
    }
    CloseHandle(overlapped.hEvent);
    if (connected) {
      read_lines(pipe_handle);
      DisconnectNamedPipe(pipe_handle);
    }
    CloseHandle(pipe_handle);
  }
}

// Sends one command_result message per finished capture, on the existing outbound pipe, only when a client is
// connected to it.
void CmdPipe::send_finished_captures(bool flush_all) {
  ULONGLONG now = GetTickCount64();
  for (auto it = captures.begin(); it != captures.end();) {
    if (!flush_all && now - it->started < kCaptureWindowMs) {
      ++it;
      continue;
    }
    if (zeal->pipe && zeal->pipe->is_connected()) {
      nlohmann::json result = {{"id", it->id}, {"cmd", it->cmd}, {"lines", it->lines}, {"ran_at", it->ran_at_ms}};
      zeal->pipe->write(result.dump(), pipe_data_type::command_result);
    }
    it = captures.erase(it);
  }
}

// Runs on the main (game) thread.
void CmdPipe::main_loop() {
  if (!Zeal::Game::is_in_game()) {
    captures.clear();
    return;
  }
  send_finished_captures(false);
  if (announce_pending) {
    announce_pending = false;
    if (running) {
      Zeal::Game::print_chat("[harness] command pipe ON (pid %lu)", GetCurrentProcessId());
    } else if (!gate_ok) {
      Zeal::Game::print_chat("[harness] command pipe off: eqhost.txt points at a non-local server");
    } else {
      Zeal::Game::print_chat("[harness] command pipe off (CommandPipe setting is off; /cmdpipe on)");
    }
  }
  if (!running) return;
  if (created_message_pending) {
    created_message_pending = false;
    Zeal::Game::print_chat("[harness] command pipe on: %s (local server only)", name.c_str());
    Zeal::Game::print_chat("[harness] command pipe ON (pid %lu)", GetCurrentProcessId());
  }

  Command command;
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    while (!worker_messages.empty()) {
      Zeal::Game::print_chat("%s", worker_messages.front().c_str());
      worker_messages.pop_front();
    }
    ULONGLONG now = GetTickCount64();
    if (pending_lines.empty() || now - last_execute_tick < kMinExecuteGapMs) return;
    command = std::move(pending_lines.front());
    pending_lines.pop_front();
    last_execute_tick = now;
  }
  auto *self = Zeal::Game::get_self();
  if (!self) return;
  Zeal::Game::print_chat("[harness] %s", command.cmd.c_str());
  if (zeal->pipe && zeal->pipe->is_connected()) {  // Collect the reply chat only when someone will receive it.
    Capture capture;
    capture.id = command.id;
    capture.cmd = command.cmd;
    capture.started = GetTickCount64();
    capture.ran_at_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    captures.push_back(std::move(capture));
  }
  // Same entry the chat input uses for a typed line (page10_binds uses it too). The game's InterpretCommand is
  // detoured by Zeal's commands.cpp, so Zeal commands run first and everything else reaches the game's own handler.
  reinterpret_cast<void(__fastcall *)(Zeal::GameStructures::GameClass *, int, Zeal::GameStructures::Entity *,
                                      const char *)>(Zeal::Game::GameInternal::fn_interpretcmd)(
      Zeal::Game::get_game(), 0, self, command.cmd.c_str());
}
#endif  // ZEAL_CMD_PIPE
