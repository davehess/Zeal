#include "keep_size.h"

#include "callbacks.h"
#include "commands.h"
#include "game_functions.h"
#include "string_util.h"
#include "zeal.h"

namespace {
constexpr UINT kOpSpawnAppearance = 0x40f5;  // OP_SpawnAppearance: {uint16 spawn_id, uint16 type, uint32 parameter}.
constexpr WORD kAppearanceSize = 29;         // AppearanceType::Size (server common/eq_constants.h).
}  // namespace

bool KeepSize::handle_packet(UINT opcode, char *buffer, UINT len) {
  // Runs before the client handles the packet: returning true drops it, so only our own size change is skipped.
  if (opcode != kOpSpawnAppearance || !setting_enabled.get() || !buffer || len < 8) return false;
  const WORD spawn_id = *reinterpret_cast<WORD *>(buffer);
  const WORD type = *reinterpret_cast<WORD *>(buffer + 2);
  auto *self = Zeal::Game::get_self();
  return type == kAppearanceSize && self && spawn_id == self->SpawnId;
}

bool KeepSize::parse_command(const std::vector<std::string> &args) {
  if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "on"))
    setting_enabled.set(true);
  else if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "off"))
    setting_enabled.set(false);
  else if (args.size() != 1)
    Zeal::Game::print_chat("Usage: /keepsize [on|off]");
  Zeal::Game::print_chat("Keep my size is %s: other players' Shrink and Grow %s your character on your screen.",
                         setting_enabled.get() ? "on" : "off", setting_enabled.get() ? "do not change" : "change");
  return true;
}

KeepSize::KeepSize(ZealService *zeal) {
  zeal->callbacks->AddPacket(
      [this](UINT opcode, char *buffer, UINT len) { return handle_packet(opcode, buffer, len); },
      callback_type::WorldMessage);
  zeal->commands_hook->Add("/keepsize", {}, "Other players' Shrink and Grow do not change you on your screen (on|off).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
}
