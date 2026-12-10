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
// - Expendable (/keepcharge expendable [on|off]): anything used up when its charges run out that holds 2 or more: every
//   multi-dose potion, and every item the game marks expendable (a Crystalline Silk Net).
// - Listed items (/keepcharge cursor [on|off], /keepcharge add|remove <item id | item link>, and /protect expendable
//   <item id | item link | cursor>): chosen items, whatever they are.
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

  // /protect expendable [<item id> | <item link> | cursor]: toggles one item on the list (Looting::parse_protect hands it over).
  bool parse_protect_expendable(const std::vector<std::string> &args);

 private:
  bool parse_command(const std::vector<std::string> &args);
  void print_state() const;
  std::vector<int> get_ids() const;
  void set_ids(const std::vector<int> &ids);
  std::map<int, std::string> get_names() const;
  void set_names(const std::map<int, std::string> &names);
  bool is_listed(int item_id) const;
  // `name` is what is known of the item (from a link or the cursor; empty keeps any stored name). `held` is the cursor item
  // when it is that item, for the single-charge warning.
  void set_listed(int item_id, bool listed, const std::string &name, const Zeal::GameStructures::GAMEITEMINFO *held);
  // An item named by number or by an item link from args[start] on: true and its id (and the link's name) when it parses.
  bool parse_item_arg(const std::vector<std::string> &args, size_t start, int *id, std::string *name) const;
};
