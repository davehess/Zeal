#pragma once
#include <Windows.h>

#include <deque>
#include <map>
#include <string>
#include <vector>

#include "game_structures.h"
#include "zeal_settings.h"

// Two opt-in raid comforts, both default off:
// - Summon filter: items the server summons onto your cursor are destroyed (or put in your bags) as they arrive, by
//   group: food (Summoned: Black Bread 13078), drink/water (Summoned: Globe of Water 13079) and rods (Rod of Mystical
//   Transvergance 3426, Summoned: Modulating Rod 6346), plus any extra item ids. Vex Thal's Orb of Satisfaction and
//   Wand of Everlasting Water put the food and water on every nearby player's cursor.
//   What it can destroy or move, and nothing else (enforced in cursor_is_pending_item(), re-checked immediately before
//   the destroy and before the move to bags):
//   1. Only the item on your cursor. It never touches a bag slot, an equipped item, a container window or the world.
//   2. Only an item whose id is on the filter (the groups above or your extra ids) at the moment it acts.
//   3. Only the item the server just summoned: the cursor item's serial, id and name must equal what the
//      OP_SummonedItem packet carried. A different item on the cursor (even the same kind of bread you picked up
//      yourself) is left alone; the flagged item is handled later, when it reaches the cursor.
//   4. Never a container (item type 1, which can hold items), a book, or anything while money is held on the cursor.
//   5. A /protect-ed item is never destroyed (it goes to your bags).
//   Any mismatch means it does nothing. At most 10 queued summons are remembered, and they are forgotten on zoning and
//   when the filter is turned off.
// - Keep my size: other players' Shrink and Grow do not change your own character on your screen. Only your client
//   ignores it: the server and everyone else still see the new size.
class SummonFilter {
 public:
  SummonFilter(class ZealService *zeal);
  ~SummonFilter() {}

  ZealSetting<bool> setting_enabled = {false, "Zeal", "SummonFilter", false};
  ZealSetting<bool> setting_destroy = {true, "Zeal", "SummonFilterDestroy", false};  // false: put in bags instead.
  ZealSetting<bool> setting_food = {true, "Zeal", "SummonFilterFood", false};
  ZealSetting<bool> setting_drink = {true, "Zeal", "SummonFilterDrink", false};
  ZealSetting<bool> setting_rod = {true, "Zeal", "SummonFilterRod", false};
  ZealSetting<std::string> setting_item_ids = {std::string(""), "Zeal", "SummonFilterItemIds", false};  // Extra ids.
  // Names of the extra ids, as id=name|id=name, learned from the item itself (the client has no item database).
  ZealSetting<std::string> setting_item_names = {std::string(""), "Zeal", "SummonFilterItemNames", false};
  ZealSetting<bool> setting_keep_size = {false, "Zeal", "KeepMySize", false};

  // The slash command handlers, also called by the options window so it prints and applies the same as the command.
  bool parse_command(const std::vector<std::string> &args);
  bool parse_keepsize_command(const std::vector<std::string> &args);

 private:
  bool handle_packet(UINT opcode, char *buffer, UINT len);
  void handle_main_loop();
  bool handle_size_packet(UINT opcode, char *buffer, UINT len);
  std::vector<int> get_ids() const;
  void set_ids(const std::vector<int> &ids);
  std::map<int, std::string> get_names() const;
  void set_names(const std::map<int, std::string> &names);
  void remember_name(int item_id, const std::string &name);
  bool is_filtered(int item_id) const;
  void print_state() const;

  // A filtered item the server summoned: what its packet said, to be matched against the item that reaches the cursor.
  struct PendingItem {
    DWORD serial;
    WORD item_id;
    std::string name;  // The item's Name as sent (up to 0x40 bytes, no terminator needed).
  };
  // True when the cursor holds exactly `pending` (see the guarantees above).
  bool cursor_is_pending_item(const Zeal::GameStructures::GAMECHARINFO *char_info, const PendingItem &pending) const;

  std::deque<PendingItem> pending_items;  // Filtered items the server summoned, oldest first (at most 10).
  bool full_message_printed = false;  // Avoids repeating the inventory full message for every summoned item.
};
