#ifdef ZEAL_TEST_HARNESS
// Test harness only. Compiled out of every other build. See the README section
// "Test harness command pipe (harness builds only)".
#include "cmd_pipe.h"

#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "callbacks.h"
#include "game_functions.h"
#include "game_structures.h"
#include "zeal.h"

// Parses "a.b.c.d" or "a.b.c.d:port". Literal dotted IPv4 only, no hostnames and no lookups of any kind.
static bool parse_ipv4_host(const std::string &value, unsigned (&octets)[4]) {
  std::string addr = value;
  size_t colon = addr.find(':');
  if (colon != std::string::npos) {
    std::string port = addr.substr(colon + 1);
    addr.resize(colon);
    if (port.empty() || port.size() > 5) return false;
    for (char c : port)
      if (!isdigit(static_cast<unsigned char>(c))) return false;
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

static bool is_private_ipv4(const unsigned (&o)[4]) {
  return o[0] == 127 || o[0] == 10 || (o[0] == 172 && o[1] >= 16 && o[1] <= 31) || (o[0] == 192 && o[1] == 168);
}

static std::string trim(const std::string &s) {
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

bool CmdPipe::hosts_are_local(const std::string &eqhost_text) {
  std::istringstream stream(eqhost_text);
  std::string line;
  int host_count = 0;
  while (std::getline(stream, line)) {
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = trim(line.substr(0, eq));
    if (_stricmp(key.c_str(), "Host") != 0) continue;
    ++host_count;
    unsigned octets[4];
    if (!parse_ipv4_host(trim(line.substr(eq + 1)), octets) || !is_private_ipv4(octets)) return false;
  }
  return host_count > 0;  // An empty file or one with no Host entry is refused.
}

// GATE. Checked once at startup. If this fails the pipe is never created.
bool CmdPipe::gate_allows_pipe() const {
  std::ifstream file(Zeal::Game::get_game_path() / "eqhost.txt", std::ios::binary);
  if (!file) return false;
  std::stringstream buffer;
  buffer << file.rdbuf();
  if (file.bad()) return false;
  return hosts_are_local(buffer.str());
}

CmdPipe::CmdPipe(ZealService *zeal) {
  name += std::to_string(GetCurrentProcessId());
  enabled = gate_allows_pipe();
  if (!enabled) {
    startup_message = "[harness] command pipe off: eqhost.txt points at a non-local server";
    zeal->callbacks->AddGeneric([this]() { main_loop(); });
    return;
  }
  startup_message = "[harness] command pipe on: " + name + " (local server only)";
  zeal->callbacks->AddGeneric([this]() { main_loop(); });
  pipe_thread = std::thread([this]() { server_thread(); });
}

CmdPipe::~CmdPipe() {
  end_thread = true;
  if (pipe_thread.joinable()) pipe_thread.join();
}

void CmdPipe::post_message(const std::string &msg) {
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (worker_messages.size() < 8) worker_messages.push_back(msg);
}

void CmdPipe::accept_line(const std::string &line) {
  if (line.empty() || line[0] != '/') return;
  for (unsigned char c : line)
    if (c < 0x20 || c == 0x7f) return;  // No control characters inside a command.
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (pending_lines.size() < kMaxPendingLines) pending_lines.push_back(line);  // Extras are dropped.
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

// Runs on the main (game) thread.
void CmdPipe::main_loop() {
  if (!Zeal::Game::is_in_game()) return;
  if (!announced) {
    announced = true;
    Zeal::Game::print_chat("%s", startup_message.c_str());
  }
  if (!enabled) return;

  std::string command;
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
  Zeal::Game::print_chat("[harness] %s", command.c_str());
  // Same entry the chat input uses for a typed line (page10_binds uses it too). The game's InterpretCommand is
  // detoured by Zeal's commands.cpp, so Zeal commands run first and everything else reaches the game's own handler.
  reinterpret_cast<void(__fastcall *)(Zeal::GameStructures::GameClass *, int, Zeal::GameStructures::Entity *,
                                      const char *)>(Zeal::Game::GameInternal::fn_interpretcmd)(
      Zeal::Game::get_game(), 0, self, command.c_str());
}
#endif  // ZEAL_TEST_HARNESS
