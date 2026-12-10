#pragma once
#include <Windows.h>

#include <string>
#include <vector>

#include "game_structures.h"
#include "zeal_settings.h"

// Opt-in protection (default off): a click that would spend the LAST dose of a multi-dose potion (the kind a raider
// recharges) is blocked with a chat line instead of being used. Other charged items are not touched. Rogue poisons
// are applied another way and are not covered.
// Hooks GAMECHARINFO::cast (0x4c483b) for item clicks (gem 10), which covers right click, /useitem, melody and
// anything else that reaches the client's cast function. It does not cover a use the server starts by itself.
class KeepCharge {
 public:
  KeepCharge(class ZealService *zeal);
  ~KeepCharge() {}

  ZealSetting<bool> setting_enabled = {false, "Zeal", "KeepLastCharge", false};

  // True when this item click should be blocked (option on and the item has exactly one charge left of several).
  bool should_block(const Zeal::GameStructures::GAMEITEMINFO *item) const;

 private:
  bool parse_command(const std::vector<std::string> &args);
};
