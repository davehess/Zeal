#pragma once
#include <Windows.h>

#include <deque>
#include <map>
#include <string>
#include <vector>

#include "zeal_settings.h"

// Two opt-in raid comforts, both default off:
// - Summon filter: items the server summons onto your cursor are destroyed (or put in your bags) as they arrive, by
//   group: food (Summoned: Black Bread 13078), drink/water (Summoned: Globe of Water 13079) and rods (Rod of Mystical
//   Transvergance 3426, Summoned: Modulating Rod 6346), plus any extra item ids. Vex Thal's Orb of Satisfaction and
//   Wand of Everlasting Water put the food and water on every nearby player's cursor.
//   Only the exact items the server sent are touched: each is matched by its unique item serial, so an item you are
//   holding (even the same kind of bread) is never touched, and up to 10 queued summons are each handled in turn as
//   they reach the cursor.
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

  std::deque<DWORD> pending_serials;  // Serials of filtered items the server summoned, oldest first (at most 10).
  bool full_message_printed = false;  // Avoids repeating the inventory full message for every summoned item.
};
