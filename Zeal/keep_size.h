#pragma once
#include <Windows.h>

#include <string>
#include <vector>

#include "zeal_settings.h"

// Keep my size (opt-in, default off): other players' Shrink and Grow do not change your own character on your screen.
// The size change arrives as an OP_SpawnAppearance packet (type Size) naming your spawn id; with the setting on, that
// one packet is dropped before the client handles it. Only your client ignores it: the server and everyone else still
// see the new size.
class KeepSize {
 public:
  KeepSize(class ZealService *zeal);
  ~KeepSize() {}

  ZealSetting<bool> setting_enabled = {false, "Zeal", "KeepMySize", false};

  // The /keepsize handler, also called by the options window so it prints and applies the same as the command.
  bool parse_command(const std::vector<std::string> &args);

 private:
  bool handle_packet(UINT opcode, char *buffer, UINT len);
};
