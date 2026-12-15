#include "summon_filter.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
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
// 0x00b4 and the item's unique serial (server inv_refnum = ItemInstance serial number) is the DWORD at 0x00d4. That
// serial offset is the one value here read from outside Zeal's documented item struct, so nothing trusts it alone:
// cursor_is_pending_item() below also checks the item's id, its name and its type, which are documented fields.
constexpr size_t kItemIdOffset = offsetof(Zeal::GameStructures::GAMEITEMINFOBASE, ID);
constexpr size_t kItemSerialOffset = 0x00d4;
constexpr size_t kMaxPending = 10;  // The server queues at most 10 summoned items behind the cursor.

constexpr size_t kItemNameOffset = offsetof(Zeal::GameStructures::GAMEITEMINFOBASE, Name);  // CHAR[0x40] at 0x000.
constexpr size_t kItemNameSize = sizeof(Zeal::GameStructures::GAMEITEMINFOBASE::Name);

struct KnownItem {
  int id;
  const char *name;
};
constexpr KnownItem kFoodItems[] = {{13078, "Summoned: Black Bread"}};
constexpr KnownItem kDrinkItems[] = {{13079, "Summoned: Globe of Water"}};
constexpr KnownItem kRodItems[] = {{3426, "Rod of Mystical Transvergance"}, {6346, "Summoned: Modulating Rod"}};

template <size_t N>
bool contains(const KnownItem (&items)[N], int id) {
  return std::any_of(std::begin(items), std::end(items), [id](const KnownItem &item) { return item.id == id; });
}

template <size_t N>
std::string describe(const KnownItem (&items)[N]) {
  std::string text;
  for (const auto &item : items) text += (text.empty() ? "" : ", ") + std::to_string(item.id) + " " + item.name;
  return text;
}

DWORD item_serial(const void *item) {
  return *reinterpret_cast<const DWORD *>(reinterpret_cast<const BYTE *>(item) + kItemSerialOffset);
}

// An item name as the client holds it: at most 63 characters, never containing the separators the name list uses.
std::string clean_name(const char *name, size_t size) {
  std::string text(name, strnlen(name, size));
  text.erase(std::remove_if(text.begin(), text.end(),
                            [](char c) { return c == '|' || c == '=' || static_cast<unsigned char>(c) < 0x20; }),
             text.end());
  return text;
}
}  // namespace

// Names of the extra items, learned from the item itself (held on the cursor at /sf add, or summoned once). The client
// has no item database, so an id added by number alone shows "name not seen yet" until then. Stored as id=name|...
std::map<int, std::string> SummonFilter::get_names() const {
  std::map<int, std::string> names;
  for (const auto &entry : Zeal::String::split(setting_item_names.get(), "|")) {
    const auto eq = entry.find('=');
    int id = 0;
    if (eq != std::string::npos && Zeal::String::tryParse(entry.substr(0, eq), &id, true) && id > 0)
      names[id] = entry.substr(eq + 1);
  }
  return names;
}

void SummonFilter::remember_name(int item_id, const std::string &name) {
  if (name.empty()) return;
  const auto ids = get_ids();
  if (std::find(ids.begin(), ids.end(), item_id) == ids.end()) return;  // Only the extra ids need a stored name.
  auto names = get_names();
  if (names[item_id] == name) return;
  names[item_id] = name;
  set_names(names);
}

// Stores the names of the ids still on the extra list (a removed id's name is dropped).
void SummonFilter::set_names(const std::map<int, std::string> &names) {
  const auto ids = get_ids();
  std::string text;
  for (const auto &[id, item_name] : names) {
    if (std::find(ids.begin(), ids.end(), id) == ids.end()) continue;
    text += (text.empty() ? "" : "|") + std::to_string(id) + "=" + item_name;
  }
  if (text != setting_item_names.get()) setting_item_names.set(text);
}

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
  if (setting_food.get() && contains(kFoodItems, item_id)) return true;
  if (setting_drink.get() && contains(kDrinkItems, item_id)) return true;
  if (setting_rod.get() && contains(kRodItems, item_id)) return true;
  const auto ids = get_ids();
  return std::find(ids.begin(), ids.end(), item_id) != ids.end();
}

void SummonFilter::print_state() const {
  Zeal::Game::print_chat("Summon filter is %s (%s summoned items as they reach your cursor).",
                         setting_enabled.get() ? "on" : "off", setting_destroy.get() ? "destroy" : "put in bags");
  Zeal::Game::print_chat("  food %s: %s", setting_food.get() ? "on" : "off", describe(kFoodItems).c_str());
  Zeal::Game::print_chat("  drink %s: %s", setting_drink.get() ? "on" : "off", describe(kDrinkItems).c_str());
  Zeal::Game::print_chat("  rods %s: %s", setting_rod.get() ? "on" : "off", describe(kRodItems).c_str());
  const auto ids = get_ids();
  if (ids.empty()) {
    Zeal::Game::print_chat("  extra: none (/sf add <item id>, or hold the item and type /sf add)");
    return;
  }
  const auto names = get_names();
  for (int id : ids) {
    const auto it = names.find(id);
    Zeal::Game::print_chat("  extra: %d %s", id, it != names.end() ? it->second.c_str() : "(name not seen yet)");
  }
}

bool SummonFilter::handle_packet(UINT opcode, char *buffer, UINT len) {
  // Runs after the client has processed the packet: the item is on the cursor, or queued behind what is there.
  if (opcode != kOpSummonedItem || !setting_enabled.get() || !buffer || len < kItemSerialOffset + sizeof(DWORD))
    return false;

  const int item_id = *reinterpret_cast<WORD *>(buffer + kItemIdOffset);
  const DWORD serial = item_serial(buffer);
  if (!serial || !is_filtered(item_id)) return false;
  remember_name(item_id, clean_name(buffer + kItemNameOffset, kItemNameSize));
  // The raw name, as the client will hold it, for the exact comparison in cursor_is_pending_item().
  const char *raw_name = buffer + kItemNameOffset;
  pending_items.push_back({serial, static_cast<WORD>(item_id), std::string(raw_name, strnlen(raw_name, kItemNameSize))});
  while (pending_items.size() > kMaxPending) pending_items.pop_front();
  return false;
}

// True only when the cursor holds exactly the item the server summoned and we flagged. Every one of these must hold, and
// the caller re-asks immediately before it destroys or moves anything:
// - the cursor holds a plain item (Type 0): never a container (Type 1, which can hold items) or a book;
// - no money is held on the cursor;
// - the cursor item's own serial (0x00d4), id and name equal what the summon packet carried;
// - that id is still on the user's list (a setting changed since the summon is honored).
bool SummonFilter::cursor_is_pending_item(const Zeal::GameStructures::GAMECHARINFO *char_info,
                                          const PendingItem &pending) const {
  const auto *cursor = char_info ? char_info->CursorItem : nullptr;
  if (!cursor || cursor->Type != 0) return false;
  if (char_info->CursorPlatinum || char_info->CursorGold || char_info->CursorSilver || char_info->CursorCopper)
    return false;
  if (item_serial(cursor) != pending.serial || cursor->ID != pending.item_id) return false;
  if (strncmp(cursor->Name, pending.name.c_str(), kItemNameSize) != 0 || pending.name.empty()) return false;
  return is_filtered(pending.item_id);
}

void SummonFilter::handle_main_loop() {
  if (pending_items.empty()) return;

  auto *char_info = Zeal::Game::get_char_info();
  if (!setting_enabled.get() || !char_info || !char_info->CursorItem) return;

  // Act only on an item the server summoned and we flagged, matched by its own serial. Anything else on the cursor
  // (something the player picked up, even the same kind of bread) is left alone; a flagged item still queued behind it
  // is handled once it reaches the cursor.
  const DWORD cursor_serial = item_serial(char_info->CursorItem);
  auto it = std::find_if(pending_items.begin(), pending_items.end(),
                         [cursor_serial](const PendingItem &pending) { return pending.serial == cursor_serial; });
  if (it == pending_items.end()) return;
  const PendingItem pending = *it;
  pending_items.erase(it);
  if (!cursor_is_pending_item(char_info, pending)) return;  // Matched by serial only: not that item, so touch nothing.

  // /protect wins: a protected item is never destroyed. It goes to the bags instead, with no warning line (the destroy
  // hook would block it anyway, but print Zeal's red "/protect blocked action" on every summon).
  auto *looting = ZealService::get_instance()->looting_hook.get();
  const bool is_protected = looting && looting->is_item_id_protected(pending.item_id);
  if (setting_destroy.get() && !is_protected) {
    // Re-read the cursor immediately before the destroy call and abort on any mismatch.
    if (!cursor_is_pending_item(char_info, pending)) return;
    reinterpret_cast<void(__fastcall *)(Zeal::GameStructures::GAMECHARINFO *, int)>(kDestroyHeldItemOrMoney)(char_info,
                                                                                                              0);
    return;
  }
  if (Zeal::Game::can_inventory_item(char_info->CursorItem)) {
    full_message_printed = false;
    if (!cursor_is_pending_item(char_info, pending)) return;  // Same re-read before the move.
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
    pending_items.clear();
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
  } else if ((args.size() == 2 && (is(1, "add") || is(1, "remove"))) ||
             (args.size() == 3 && (is(1, "add") || is(1, "remove")))) {
    // With no number, the item held on the cursor: its id and its name. With a number, the name is taken from the
    // cursor when that is the same item, otherwise it is learned the first time the item is summoned.
    const auto *char_info = Zeal::Game::get_char_info();
    const auto *cursor = char_info ? char_info->CursorItem : nullptr;
    int id = 0;
    if (args.size() == 2) {
      if (!cursor) {
        Zeal::Game::print_chat("Hold the item on your cursor, or give its number: /summonfilter %s <item id>",
                               args[1].c_str());
        return true;
      }
      id = cursor->ID;
    } else if (!Zeal::String::tryParse(args[2], &id) || id <= 0 || id > 0xFFFF) {
      Zeal::Game::print_chat("Usage: /summonfilter add|remove <item id>, or hold the item and type /summonfilter add");
      return true;
    }
    auto ids = get_ids();
    auto it = std::find(ids.begin(), ids.end(), id);
    if (is(1, "add")) {
      if (it == ids.end()) ids.push_back(id);
      set_ids(ids);
      if (cursor && cursor->ID == id) remember_name(id, clean_name(cursor->Name, kItemNameSize));
    } else {
      if (it != ids.end()) ids.erase(it);
      set_ids(ids);
      set_names(get_names());  // Drops the removed id's name.
    }
    print_state();
  } else {
    Zeal::Game::print_chat(
        "Usage: /summonfilter [on|off] [destroy|bag] [food|drink|water|rod on|off] [add|remove [<item id>]] [list]");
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
  zeal->callbacks->AddGeneric([this]() { pending_items.clear(); }, callback_type::EnterZone);
  zeal->commands_hook->Add("/summonfilter", {"/sf"},
                           "Destroys or bags summoned food, drink and rods as they reach your cursor "
                           "(on|off, destroy|bag, food|drink|water|rod on|off, add|remove <id>, list).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
  zeal->commands_hook->Add("/keepsize", {}, "Other players' Shrink and Grow do not change you on your screen (on|off).",
                           [this](std::vector<std::string> &args) { return parse_keepsize_command(args); });
}
