#ifdef ZEAL_CMD_PIPE
// Test harness only. Compiled out of every other build. See the README section
// "Test harness command pipe (harness builds only)".
#include "cmd_pipe.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

#include <sddl.h>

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

// Names that mean the live server, in a host entry or in the world name the client uses.
static bool names_live_server(const std::string &value) {
  std::string low = lower(value);
  return low.find("pq.proj") != std::string::npos || low.find("projectquarm") != std::string::npos ||
         low.find("takproject") != std::string::npos;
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

bool CmdPipe::hosts_are_local(const std::string &eqhost_text, std::string &why) {
  std::istringstream stream(eqhost_text);
  std::string line;
  int host_count = 0;
  // Two layouts hold the servers the client really connects to, and every entry in either is checked:
  //   the eqmac client's bracket blocks, one quoted "host:port" per line inside [Login Servers] / [Registration Servers];
  //   "Host=host:port" lines.
  // Checking only Host= lines refused every stock eqhost.txt, and let a live bracketed entry through next to a local Host= line.
  // Every quoted string on any line counts as an entry, so an inline { "host:port" } is checked too, and so
  // does the value of an unquoted Host= line. An unmatched quote refuses the pipe.
  while (std::getline(stream, line)) {
    std::string entry = trim(line);
    std::vector<std::string> values;
    for (size_t open = entry.find('"'); open != std::string::npos;) {
      size_t close = entry.find('"', open + 1);
      if (close == std::string::npos) {
        why = "eqhost.txt has an unmatched quote";
        return false;
      }
      values.push_back(trim(entry.substr(open + 1, close - open - 1)));
      open = entry.find('"', close + 1);
    }
    if (values.empty()) {
      size_t eq = entry.find('=');
      if (eq != std::string::npos && _stricmp(trim(entry.substr(0, eq)).c_str(), "Host") == 0)
        values.push_back(trim(entry.substr(eq + 1)));
    }
    for (const std::string &value : values) {
      ++host_count;
      if (names_live_server(value)) {
        why = "eqhost.txt host names the live server";
        return false;
      }
      unsigned octets[4];
      if (is_loopback_literal(value)) continue;
      if (!parse_ipv4_host(value, octets) || !is_local_ipv4(octets)) {
        why = "eqhost.txt points at a non-local server";
        return false;
      }
    }
  }
  if (host_count == 0) {
    why = "eqhost.txt has no server entry";
    return false;  // An empty file or one with no Host entry is refused.
  }
  return true;
}

// GATE. Every condition must hold. Evaluated at every zone-in and when the pipe is switched on.
// check_world is false before a character is in the world (the client's world name is not known yet).
bool CmdPipe::evaluate_gate(bool check_world, std::string &why) const {
  std::ifstream file(Zeal::Game::get_game_path() / "eqhost.txt", std::ios::binary);
  if (!file) {
    why = "eqhost.txt is missing or unreadable";
    return false;
  }
  std::stringstream buffer;
  buffer << file.rdbuf();
  if (file.bad()) {
    why = "eqhost.txt is unreadable";
    return false;
  }
  if (!hosts_are_local(buffer.str(), why)) return false;
  if (check_world) {
    // The client names its per-world files (UI_<name>_<tag>.ini, eqlog_<name>_<tag>.txt) with the same tag.
    std::string tag = Zeal::Game::get_host_tag();
    if (!tag.empty() && tag[0] == '_') tag.erase(0, 1);
    if (tag.empty()) {
      why = "world name is unreadable";
      return false;
    }
    if (names_live_server(tag)) {
      why = "world name '" + tag + "' is the live server";
      return false;
    }
  }
  return true;
}

CmdPipe::CmdPipe(ZealService *zeal_service) : zeal(zeal_service) {
  name += std::to_string(GetCurrentProcessId());
  zeal->callbacks->AddGeneric([this]() { main_loop(); });
  zeal->callbacks->AddGeneric([this]() { announce_pending = true; }, callback_type::EnterZone);
  // Persistent on-screen line while the pipe is open, drawn the way the floating combat text draws.
  zeal->callbacks->AddGeneric([this]() { render_indicator(); }, callback_type::DrawWindows);
  // Collect the chat lines for a command's result. Runs where chat is printed (the main thread). This is a
  // separate listener; the existing pipe's own chat hook is untouched.
  zeal->chat_hook->add_print_chat_callback([this](const char *data, int color_index) {
    if (captures.empty() || !data) return;
    std::string text(data);
    text.erase(std::remove_if(text.begin(), text.end(), [](unsigned char c) { return !std::isprint(c); }), text.end());
    if (text.size() > kMaxLineChars) text.resize(kMaxLineChars);
    if (text.rfind("[cmd-pipe] ", 0) == 0 || text.rfind("[harness] ", 0) == 0) return;  // Our own status lines.
    for (auto &c : captures)
      if (c.chat.size() < kMaxCaptureLines) c.chat.push_back(text);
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
  // Nothing is created here: the pipe opens at the first zone-in, after the whole gate has been checked.
}

CmdPipe::~CmdPipe() { stop_pipe("command pipe closed"); }

void CmdPipe::start_pipe() {
  if (running) return;
  end_thread = false;
  pipe_thread = std::thread([this]() { server_thread(); });
  running = true;
  created_message_pending = true;
}

// Main thread. Joins the worker. Requests still waiting are answered with the reason.
void CmdPipe::stop_pipe(const char *reject_reason) {
  if (!running && !pipe_thread.joinable()) return;
  end_thread = true;
  if (pipe_thread.joinable()) pipe_thread.join();  // Join, never detach.
  running = false;
  std::lock_guard<std::mutex> lock(queue_mutex);
  for (auto &c : pending_lines) {
    Reply r;
    r.id = c.id;
    r.cmd = c.cmd;
    r.error = reject_reason;
    if (replies.size() < kMaxPendingReplies) replies.push_back(std::move(r));
  }
  pending_lines.clear();
  worker_messages.clear();
}

// Main thread. Handles /cmdpipe on|off. The setting is the opt-in and the whole gate must also pass.
void CmdPipe::set_enabled(bool on) {
  command_pipe.set(on);
  if (!on) {
    if (running) {
      stop_pipe("command pipe closed");
      Zeal::Game::print_chat("[harness] command pipe closed");
    } else {
      Zeal::Game::print_chat("[harness] command pipe is off");
    }
    return;
  }
  std::string why;
  if (!evaluate_gate(Zeal::Game::is_in_game(), why)) {
    Zeal::Game::print_chat("[harness] command pipe off: %s", why.c_str());
    return;
  }
  if (!running) start_pipe();
  if (!Zeal::Game::is_in_game()) Zeal::Game::print_chat("[harness] command pipe on once in game (world name is checked then)");
  announce_pending = true;
}

// Main thread, at the first in-game tick after every zone-in.
void CmdPipe::recheck_at_zone_in() {
  if (!command_pipe.get()) {
    if (running) stop_pipe("command pipe closed");
    Zeal::Game::print_chat("[harness] command pipe off (CommandPipe setting is off; /cmdpipe on)");
    return;
  }
  std::string why;
  if (!evaluate_gate(true, why)) {
    bool was_open = running;
    if (running) stop_pipe("gate closed");
    Zeal::Game::print_chat(was_open ? "[harness] command pipe closed: %s" : "[harness] command pipe off: %s",
                           why.c_str());
    return;
  }
  if (!running) start_pipe();
  Zeal::Game::print_chat("[harness] command pipe ON (pid %lu)", GetCurrentProcessId());
}

void CmdPipe::render_indicator() {
  if (!running || !Zeal::Game::is_in_game() || !Zeal::Game::is_gui_visible()) return;
  auto *wnd_manager = Zeal::Game::get_wnd_manager();
  if (!wnd_manager) return;
  Zeal::GameUI::CTextureFont *fnt = wnd_manager->GetFont(3);
  if (!fnt) return;
  int screen_x = Zeal::Game::get_screen_resolution_x();
  int screen_y = Zeal::Game::get_screen_resolution_y();
  fnt->DrawWrappedText("CMD PIPE: local", Zeal::GameUI::CXRect(8, 8, 300, 28),
                       Zeal::GameUI::CXRect(0, 0, 2 * screen_x, 2 * screen_y), 0xFFFF8000, 1, 0);
}

void CmdPipe::post_message(const std::string &msg) {
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (worker_messages.size() < 16) worker_messages.push_back(msg);
}

void CmdPipe::queue_reply(Reply reply) {
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (replies.size() < kMaxPendingReplies) replies.push_back(std::move(reply));
}

// Worker thread. One JSON object per line:
//   {"id":"<up to 32 chars>","cmd":"<anything the chat box accepts>","wait_ms":500}   (wait_ms optional, 0..5000)
//   {"id":"...","query":"inventory"|"windows"}                                         (phase 2: not implemented)
// Every request gets exactly one reply, accepted or not.
void CmdPipe::accept_line(const std::string &line) {
  Reply bad;  // Used for every rejection below.
  nlohmann::json j;
  try {
    j = nlohmann::json::parse(line);
  } catch (...) {
    bad.error = "bad JSON";
    queue_reply(std::move(bad));
    return;
  }
  if (!j.is_object() || !j.contains("id") || !j["id"].is_string()) {
    bad.error = "bad JSON";
    queue_reply(std::move(bad));
    return;
  }
  Command command;
  command.id = j["id"].get<std::string>();
  if (command.id.size() > kMaxIdChars) {
    bad.error = "id too long";
    queue_reply(std::move(bad));
    return;
  }
  for (unsigned char c : command.id)
    if (c < 0x20 || c == 0x7f) {
      bad.error = "bad id";
      queue_reply(std::move(bad));
      return;
    }
  bad.id = command.id;
  if (j.contains("query")) {
    // "state" is answered (read-only); inventory and windows are phase 2.
    if (j["query"].is_string() && j["query"].get<std::string>() == "state") {
      bad.cmd = "query state";
      bad.accepted = true;
      bad.state_query = true;
    } else {
      bad.error = "query not implemented";
    }
    queue_reply(std::move(bad));
    return;
  }
  if (!j.contains("cmd") || !j["cmd"].is_string()) {
    bad.error = "missing cmd";
    queue_reply(std::move(bad));
    return;
  }
  command.cmd = j["cmd"].get<std::string>();
  bad.cmd = command.cmd;
  if (command.cmd.empty() || command.cmd.size() > kMaxLineChars) {
    bad.error = "bad cmd";
    queue_reply(std::move(bad));
    return;
  }
  for (unsigned char c : command.cmd)
    if (c < 0x20 || c == 0x7f) {  // No control characters inside a command.
      bad.error = "bad cmd";
      queue_reply(std::move(bad));
      return;
    }
  if (j.contains("wait_ms")) {
    if (!j["wait_ms"].is_number()) {
      bad.error = "bad wait_ms";
      queue_reply(std::move(bad));
      return;
    }
    double w = j["wait_ms"].get<double>();
    command.wait_ms = static_cast<int>(std::clamp(w, 0.0, static_cast<double>(kMaxWaitMs)));
  }
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    if (pending_lines.size() < kMaxPendingLines) {
      pending_lines.push_back(std::move(command));
      return;
    }
  }
  bad.error = "queue full";
  queue_reply(std::move(bad));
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
          if (!line.empty()) accept_line(line);
        }
        line.clear();
        discarding = false;
      } else if (!discarding) {
        line.push_back(c);
        if (line.size() > kMaxLineChars + 1) {  // +1 leaves room for a '\r' before the newline.
          line.clear();
          discarding = true;
          Reply r;
          r.error = "line too long";
          queue_reply(std::move(r));
        }
      }
    }
  }
  CloseHandle(overlapped.hEvent);
}

// Security descriptor that grants access to the current user only (nobody else, not even administrators).
static bool make_current_user_only(SECURITY_ATTRIBUTES &sa, PSECURITY_DESCRIPTOR &sd_out) {
  HANDLE token = NULL;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
  DWORD size = 0;
  GetTokenInformation(token, TokenUser, NULL, 0, &size);
  std::vector<char> buf(size ? size : 1);
  LPSTR sid_text = NULL;
  bool ok = size && GetTokenInformation(token, TokenUser, buf.data(), size, &size) &&
            ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER *>(buf.data())->User.Sid, &sid_text);
  CloseHandle(token);
  if (!ok) return false;
  std::string sddl = std::string("D:P(A;;GA;;;") + sid_text + ")";
  LocalFree(sid_text);
  sd_out = NULL;
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(sddl.c_str(), SDDL_REVISION_1, &sd_out, NULL)) return false;
  sa.nLength = sizeof(sa);
  sa.lpSecurityDescriptor = sd_out;
  sa.bInheritHandle = FALSE;
  return true;
}

void CmdPipe::server_thread() {
  while (!end_thread) {
    SECURITY_ATTRIBUTES sa = {};
    PSECURITY_DESCRIPTOR sd = NULL;
    if (!make_current_user_only(sa, sd)) {  // Fail closed: never fall back to a weaker descriptor.
      post_message("[harness] command pipe could not be secured");
      Sleep(100);
      continue;
    }
    // Inbound only, byte mode, current user only, local clients only, one instance.
    HANDLE pipe_handle = CreateNamedPipeA(
        name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 512, 4096,
        NMPWAIT_USE_DEFAULT_WAIT, &sa);
    LocalFree(sd);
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
      post_message("[harness] command pipe client connected");
      read_lines(pipe_handle);
      DisconnectNamedPipe(pipe_handle);
      post_message("[harness] command pipe client disconnected");
    }
    CloseHandle(pipe_handle);
  }
}

// Main thread. Sends one command_result on the existing outbound pipe, only when a client is connected to it.
void CmdPipe::send_reply(const Reply &reply) {
  if (!zeal->pipe || !zeal->pipe->is_connected()) return;
  nlohmann::json result = {{"id", reply.id},
                           {"cmd", reply.cmd},
                           {"accepted", reply.accepted},
                           {"error", reply.accepted ? nlohmann::json(nullptr) : nlohmann::json(reply.error)},
                           {"chat", reply.chat}};
  if (reply.state_query) {  // Main thread, so reading the game here is safe.
    const auto *self = Zeal::Game::is_in_game() ? Zeal::Game::get_self() : nullptr;
    result["in_game"] = self != nullptr;
    result["name"] = self ? std::string(self->Name) : std::string();
    result["zone_id"] = self ? static_cast<int>(self->ZoneId) : 0;
    result["pid"] = static_cast<unsigned long>(GetCurrentProcessId());
  }
  zeal->pipe->write(result.dump(), pipe_data_type::command_result);
}

void CmdPipe::flush_replies() {
  std::deque<Reply> out;
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    out.swap(replies);
  }
  for (auto &r : out) send_reply(r);
}

void CmdPipe::send_finished_captures(bool flush_all) {
  ULONGLONG now = GetTickCount64();
  for (auto it = captures.begin(); it != captures.end();) {
    if (!flush_all && now - it->started < static_cast<ULONGLONG>(it->command.wait_ms)) {
      ++it;
      continue;
    }
    Reply r;
    r.id = it->command.id;
    r.cmd = it->command.cmd;
    r.accepted = true;
    r.chat = std::move(it->chat);
    send_reply(r);
    it = captures.erase(it);
  }
}

// Runs on the main (game) thread.
void CmdPipe::main_loop() {
  send_finished_captures(!Zeal::Game::is_in_game());
  flush_replies();
  if (!Zeal::Game::is_in_game()) {
    // Requests that arrive while not in game are answered, not silently held.
    std::deque<Command> held;
    {
      std::lock_guard<std::mutex> lock(queue_mutex);
      held.swap(pending_lines);
    }
    for (auto &c : held) {
      Reply r;
      r.id = c.id;
      r.cmd = c.cmd;
      r.error = "not in game";
      send_reply(r);
    }
    return;
  }
  if (announce_pending) {
    announce_pending = false;
    recheck_at_zone_in();
  }
  if (!running) return;
  if (created_message_pending) {
    created_message_pending = false;
    Zeal::Game::print_chat("[harness] command pipe on: %s (local server only)", name.c_str());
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
  if (!self) {
    Reply r;
    r.id = command.id;
    r.cmd = command.cmd;
    r.error = "not in game";
    send_reply(r);
    return;
  }
  Zeal::Game::print_chat("[cmd-pipe] %s", command.cmd.c_str());
  if (zeal->pipe && zeal->pipe->is_connected()) {  // Collect the reply chat only when someone will receive it.
    Capture capture;
    capture.command = command;
    capture.started = GetTickCount64();
    captures.push_back(std::move(capture));
  }
  // Same entry the chat input uses for a typed line (page10_binds uses it too). The game's InterpretCommand is
  // detoured by Zeal's commands.cpp, so Zeal commands run first and everything else reaches the game's own handler.
  reinterpret_cast<void(__fastcall *)(Zeal::GameStructures::GameClass *, int, Zeal::GameStructures::Entity *,
                                      const char *)>(Zeal::Game::GameInternal::fn_interpretcmd)(
      Zeal::Game::get_game(), 0, self, command.cmd.c_str());
}
#endif  // ZEAL_CMD_PIPE
