#pragma once
#include <Windows.h>

#include <map>
#include <string>
#include <vector>

#include "game_structures.h"
#include "zeal_settings.h"

// Opt-in protection (all default off): a click that would spend the LAST charge of an item is blocked with a chat line
// instead of being used. Three ways to choose the items, each on its own:
// - Potions (/keepcharge on|off): multi-dose potions, the kind a raider recharges.
// - Expendable (/keepcharge expendable [on|off]): any expendable item (it disappears when its charges run out) that
//   holds 2 or more charges, such as a Crystalline Silk Net.
// - Listed items (/keepcharge cursor [on|off], /keepcharge add|remove <item id>): chosen items by number, whatever
//   they are.
// Hooks GAMECHARINFO::cast (0x4c483b) for item clicks (gem 10), which covers right click, /useitem, melody and
// anything else that reaches the client's cast function. It does not cover a use the server starts by itself, and
// rogue poisons are applied another way.
class KeepCharge {
 public:
  KeepCharge(class ZealService *zeal);
  ~KeepCharge() {}

  ZealSetting<bool> setting_enabled = {false, "Zeal", "KeepLastCharge", false};                 // Potions.
  ZealSetting<bool> setting_expendable = {false, "Zeal", "KeepLastChargeExpendable", false};     // Expendables.
  ZealSetting<std::string> setting_item_ids = {std::string(""), "Zeal", "KeepLastChargeItemIds", false};
  // Names of the listed ids, learned from the item on the cursor: id=name|id=name.
  ZealSetting<std::string> setting_item_names = {std::string(""), "Zeal", "KeepLastChargeItemNames", false};

  // Why this item click should be blocked: nullptr when it should not, else the rule's name for the chat line.
  const char *block_reason(const Zeal::GameStructures::GAMEITEMINFO *item) const;

 private:
  bool parse_command(const std::vector<std::string> &args);
  void print_state() const;
  std::vector<int> get_ids() const;
  void set_ids(const std::vector<int> &ids);
  std::map<int, std::string> get_names() const;
  void set_names(const std::map<int, std::string> &names);
  bool is_listed(int item_id) const;
  void set_listed(int item_id, bool listed, const Zeal::GameStructures::GAMEITEMINFO *held);
};
