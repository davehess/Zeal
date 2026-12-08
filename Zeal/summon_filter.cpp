#include "summon_filter.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

#include "callbacks.h"
#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "looting.h"
#include "string_util.h"
#include "zeal.h"

namespace {
constexpr UINT kOpSummonedItem = 0x4178;     // OP_SummonedItem: payload is a Mac Item_Struct.
constexpr UINT kOpSpawnAppearance = 0x40f5;  // OP_SpawnAppearance: {uint16 spawn_id, uint16 type, uint32 parameter}.
constexpr WORD kAppearanceSize = 29;         // AppearanceType::Size (server common/eq_constants.h).
// CharInfo::DestroyHeldItemOrMoney (hooked by looting.cpp, so Zeal's cursor protection still applies). It destroys
// without the confirmation dialog that CInventoryWnd::DestroyHeld shows when Fast Item Destroy is off.
constexpr int kDestroyHeldItemOrMoney = 0x004d0d88;
// Mac Item_Struct matches GAMEITEMINFOBASE (the client copies the packet into it): the WORD ID (ItemNumber) is at
// 0x00b4 and the item's unique serial (server inv_refnum = ItemInstance serial number) is the DWORD at 0x00d4.
constexpr size_t kItemIdOffset = offsetof(Zeal::GameStructures::GAMEITEMINFOBASE, ID);
constexpr size_t kItemSerialOffset = 0x00d4;
constexpr size_t kMaxPending = 10;  // The server queues at most 10 summoned items behind the cursor.

constexpr int kFoodIds[] = {13078};       // Summoned: Black Bread.
constexpr int kDrinkIds[] = {13079};      // Summoned: Globe of Water.
constexpr int kRodIds[] = {3426, 6346};  // Rod of Mystical Transvergance, Summoned: Modulating Rod.

template <size_t N>
bool contains(const int (&ids)[N], int id) {
  return std::find(std::begin(ids), std::end(ids), id) != std::end(ids);
}

DWORD item_serial(const void *item) {
  return *reinterpret_cast<const DWORD *>(reinterpret_cast<const BYTE *>(item) + kItemSerialOffset);
}
}  // namespace

std::vector<int> SummonFilter::get_ids() const {
  std::vector<int> ids;
  for (const auto &token : Zeal::String::split(setting_item_ids.get(), ",")) {
    int id = 0;
    if (Zeal::String::tryParse(token, &id, true) && id > 0) ids.push_back(id);
  }
  return ids;
}

void SummonFilter::set_ids(const std::vector<int> &ids) {
  std::string text;
  for (int id : ids) text += (text.empty() ? "" : ",") + std::to_string(id);
  setting_item_ids.set(text);
}

bool SummonFilter::is_filtered(int item_id) const {
  if (setting_food.get() && contains(kFoodIds, item_id)) return true;
  if (setting_drink.get() && contains(kDrinkIds, item_id)) return true;
  if (setting_rod.get() && contains(kRodIds, item_id)) return true;
  const auto ids = get_ids();
  return std::find(ids.begin(), ids.end(), item_id) != ids.end();
}

void SummonFilter::print_state() const {
  std::string text;
  for (int id : get_ids()) text += (text.empty() ? "" : ", ") + std::to_string(id);
  Zeal::Game::print_chat("Summon filter is %s (%s): food %s, drink %s, rods %s. Extra item ids: %s",
                         setting_enabled.get() ? "on" : "off", setting_destroy.get() ? "destroy" : "put in bags",
                         setting_food.get() ? "on" : "off", setting_drink.get() ? "on" : "off",
                         setting_rod.get() ? "on" : "off", text.empty() ? "none" : text.c_str());
}

bool SummonFilter::handle_packet(UINT opcode, char *buffer, UINT len) {
  // Runs after the client has processed the packet: the item is on the cursor, or queued behind what is there.
  if (opcode != kOpSummonedItem || !setting_enabled.get() || !buffer || len < kItemSerialOffset + sizeof(DWORD))
    return false;

  const int item_id = *reinterpret_cast<WORD *>(buffer + kItemIdOffset);
  const DWORD serial = item_serial(buffer);
  if (!serial || !is_filtered(item_id)) return false;
  pending_serials.push_back(serial);
  while (pending_serials.size() > kMaxPending) pending_serials.pop_front();
  return false;
}

void SummonFilter::handle_main_loop() {
  if (pending_serials.empty()) return;

  auto *char_info = Zeal::Game::get_char_info();
  if (!setting_enabled.get() || !char_info || !char_info->CursorItem) return;

  // Act only on an item the server summoned and we flagged, matched by its own serial. Anything else on the cursor
  // (something the player picked up, even the same kind of bread) is left alone; a flagged item still queued behind it
  // is handled once it reaches the cursor.
  auto it = std::find(pending_serials.begin(), pending_serials.end(), item_serial(char_info->CursorItem));
  if (it == pending_serials.end()) return;
  pending_serials.erase(it);

  // /protect wins: a protected item is never destroyed. It goes to the bags instead, with no warning line (the destroy
  // hook would block it anyway, but print Zeal's red "/protect blocked action" on every summon).
  auto *looting = ZealService::get_instance()->looting_hook.get();
  const bool is_protected = looting && looting->is_item_id_protected(char_info->CursorItem->ID);
  if (setting_destroy.get() && !is_protected) {
    reinterpret_cast<void(__fastcall *)(Zeal::GameStructures::GAMECHARINFO *, int)>(kDestroyHeldItemOrMoney)(char_info,
                                                                                                              0);
    return;
  }
  if (Zeal::Game::can_inventory_item(char_info->CursorItem)) {
    full_message_printed = false;
    Zeal::Game::GameInternal::auto_inventory(char_info, &char_info->CursorItem, 0);
  } else if (!full_message_printed) {
    full_message_printed = true;
    Zeal::Game::print_chat(USERCOLOR_LOOT, "Summon filter: no room to auto inventory %s", char_info->CursorItem->Name);
  }
}

bool SummonFilter::parse_command(const std::vector<std::string> &args) {
  const auto is = [&](size_t i, const char *word) {
    return args.size() > i && Zeal::String::compare_insensitive(args[i], word);
  };
  if (args.size() == 1 || (args.size() == 2 && is(1, "list"))) {
    print_state();
  } else if (args.size() == 2 && (is(1, "on") || is(1, "off"))) {
    setting_enabled.set(is(1, "on"));
    pending_serials.clear();
    print_state();
  } else if (args.size() == 2 && (is(1, "destroy") || is(1, "bag"))) {
    setting_destroy.set(is(1, "destroy"));
    print_state();
  } else if (args.size() == 3 && (is(2, "on") || is(2, "off")) &&
             (is(1, "food") || is(1, "drink") || is(1, "water") || is(1, "rod") || is(1, "rods"))) {
    const bool on = is(2, "on");
    if (is(1, "food"))
      setting_food.set(on);
    else if (is(1, "drink") || is(1, "water"))
      setting_drink.set(on);
    else
      setting_rod.set(on);
    print_state();
  } else if (args.size() == 3 && (is(1, "add") || is(1, "remove"))) {
    int id = 0;
    if (!Zeal::String::tryParse(args[2], &id) || id <= 0 || id > 0xFFFF) {
      Zeal::Game::print_chat("Usage: /summonfilter add|remove <itemid>");
      return true;
    }
    auto ids = get_ids();
    auto it = std::find(ids.begin(), ids.end(), id);
    if (is(1, "add")) {
      if (it == ids.end()) ids.push_back(id);
    } else if (it != ids.end()) {
      ids.erase(it);
    }
    set_ids(ids);
    print_state();
  } else {
    Zeal::Game::print_chat(
        "Usage: /summonfilter [on|off] [destroy|bag] [food|drink|water|rod on|off] [add|remove <itemid>] [list]");
  }
  return true;
}

bool SummonFilter::handle_size_packet(UINT opcode, char *buffer, UINT len) {
  // Runs before the client handles the packet: returning true drops it, so only our own size change is skipped.
  if (opcode != kOpSpawnAppearance || !setting_keep_size.get() || !buffer || len < 8) return false;
  const WORD spawn_id = *reinterpret_cast<WORD *>(buffer);
  const WORD type = *reinterpret_cast<WORD *>(buffer + 2);
  auto *self = Zeal::Game::get_self();
  return type == kAppearanceSize && self && spawn_id == self->SpawnId;
}

bool SummonFilter::parse_keepsize_command(const std::vector<std::string> &args) {
  if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "on"))
    setting_keep_size.set(true);
  else if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "off"))
    setting_keep_size.set(false);
  else if (args.size() != 1)
    Zeal::Game::print_chat("Usage: /keepsize [on|off]");
  Zeal::Game::print_chat("Keep my size is %s: other players' Shrink and Grow %s your character on your screen.",
                         setting_keep_size.get() ? "on" : "off", setting_keep_size.get() ? "do not change" : "change");
  return true;
}

SummonFilter::SummonFilter(ZealService *zeal) {
  zeal->callbacks->AddPacket([this](UINT opcode, char *buffer, UINT len) { return handle_packet(opcode, buffer, len); },
                             callback_type::WorldMessagePost);
  zeal->callbacks->AddPacket(
      [this](UINT opcode, char *buffer, UINT len) { return handle_size_packet(opcode, buffer, len); },
      callback_type::WorldMessage);
  zeal->callbacks->AddGeneric([this]() { handle_main_loop(); }, callback_type::MainLoop);
  zeal->callbacks->AddGeneric([this]() { pending_serials.clear(); }, callback_type::EnterZone);
  zeal->commands_hook->Add("/summonfilter", {"/sf"},
                           "Destroys or bags summoned food, drink and rods as they reach your cursor "
                           "(on|off, destroy|bag, food|drink|water|rod on|off, add|remove <id>, list).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
  zeal->commands_hook->Add("/keepsize", {}, "Other players' Shrink and Grow do not change you on your screen (on|off).",
                           [this](std::vector<std::string> &args) { return parse_keepsize_command(args); });
}
