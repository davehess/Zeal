#pragma once
#include <Windows.h>

#include <string>
#include <vector>

#include "game_structures.h"
#include "zeal_settings.h"

// Opt-in protection (both default off): an item click that would spend the LAST charge of an item with 2 or more is
// blocked with a chat line instead of being used. Two switches:
// - Potions (/keepcharge on|off): multi-dose potions, the kind a raider recharges.
// - Expendable (/keepcharge expendable [on|off]): anything used up when its charges run out that holds 2 or more: every
//   multi-dose potion, and every item the game marks expendable (a Crystalline Silk Net).
// The check runs from the CastSpell hook in player_movement.cpp (GAMECHARINFO::cast, 0x4c483b) for item clicks (gem 10),
// which covers right click, /useitem, melody and anything else that reaches the client's cast function. It does not
// cover a use the server starts by itself, and rogue poisons are applied another way.
class KeepCharge {
 public:
  KeepCharge(class ZealService *zeal);
  ~KeepCharge() {}

  ZealSetting<bool> setting_enabled = {false, "Zeal", "KeepLastCharge", false};              // Potions.
  ZealSetting<bool> setting_expendable = {false, "Zeal", "KeepLastChargeExpendable", false};  // Expendables.

  // Called from the CastSpell hook with the cast function's gem and item arguments. True when the click is blocked (the
  // chat line is printed here) and the caller must not start the cast.
  bool block_cast(unsigned char gem, Zeal::GameStructures::GAMEITEMINFO **item) const;

 private:
  // Why this item click should be blocked: nullptr when it should not, else the rule's name for the chat line.
  const char *block_reason(const Zeal::GameStructures::GAMEITEMINFO *item) const;
  bool parse_command(const std::vector<std::string> &args);
  void print_state() const;
};
