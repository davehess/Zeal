#include "keep_charge.h"

#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "string_util.h"
#include "zeal.h"

namespace {
constexpr unsigned char kUseItemGemSlot = 10;  // GAMECHARINFO::cast gem value for an item click (see Zeal::Game::use_item).
constexpr BYTE kSkillPotion = 21;              // GAMEITEMINFO Common.Skill: 21 = Expendable Potion
constexpr BYTE kEffectExpendable = 3;          // Common.EffectType: 3 = click anywhere, EXPENDABLE (gone at 0 charges)

// The charge byte means charges for an item with a click spell (Charges shares 0x116 with StackCount; the convention in
// OutputFile::ItemIsStackable: stackable means IsStackable && SpellId == 0). MaxCharges > 1 leaves out single-use items,
// which would otherwise never be usable; unlimited (255) never has 1 left.
bool on_last_of_several(const Zeal::GameStructures::GAMEITEMINFO *item) {
  return item && item->Type == 0 && item->Common.SpellId > 0 && item->Common.MaxCharges > 1 &&
         item->Common.Charges == 1;
}
}  // namespace

bool KeepCharge::block_cast(unsigned char gem, Zeal::GameStructures::GAMEITEMINFO **item) const {
  if (gem != kUseItemGemSlot || !item) return false;
  const char *reason = block_reason(*item);
  if (!reason) return false;
  Zeal::Game::print_chat(USERCOLOR_SPELL_FAILURE, "Kept the last charge of %s (%s).", (*item)->Name, reason);
  return true;
}

const char *KeepCharge::block_reason(const Zeal::GameStructures::GAMEITEMINFO *item) const {
  if (!on_last_of_several(item)) return nullptr;
  // Multi-dose potions: on Quarm every clickable potion with more than one charge holds 2, 3, 5, 10, 22 or 58 doses
  // (eqemu_items, 2026-12-10), never a stack size.
  if (setting_enabled.get() && item->Common.Skill == kSkillPotion) return "potion: /keepcharge off to use it";
  // Expendables: anything used up when its charges run out. That is every multi-dose potion (Skill 21, "Expendable
  // Potion": 10 Dose Blood of the Wolf is EffectType 1, not 3) and every item marked EXPENDABLE (EffectType 3: 33 with 2+
  // charges on Quarm, 24 not potions: Crystalline Silk Net, Powder of Unanimation, Keg of Vox Tail Ale, ...).
  if (setting_expendable.get() && (item->Common.EffectType == kEffectExpendable || item->Common.Skill == kSkillPotion))
    return "expendable: /keepcharge expendable off to use it";
  return nullptr;
}

void KeepCharge::print_state() const {
  Zeal::Game::print_chat("Keep last charge (an item click that would spend the last of 2+ charges does nothing):");
  Zeal::Game::print_chat("  potions %s (/keepcharge on|off)", setting_enabled.get() ? "on" : "off");
  Zeal::Game::print_chat("  expendable %s (/keepcharge expendable [on|off])", setting_expendable.get() ? "on" : "off");
}

bool KeepCharge::parse_command(const std::vector<std::string> &args) {
  auto is = [&args](size_t i, const char *word) {
    return args.size() > i && Zeal::String::compare_insensitive(args[i], word);
  };
  // "on", "off", or nothing (toggle) in position i; false when it is something else.
  auto switch_value = [&](size_t i, bool current, bool *out) {
    if (args.size() == i) { *out = !current; return true; }
    if (args.size() == i + 1 && is(i, "on")) { *out = true; return true; }
    if (args.size() == i + 1 && is(i, "off")) { *out = false; return true; }
    return false;
  };
  bool value = false;

  if (args.size() == 1 || is(1, "list")) {
    print_state();
  } else if (args.size() == 2 && (is(1, "on") || is(1, "off"))) {
    setting_enabled.set(is(1, "on"));
    print_state();
  } else if (is(1, "potions") && switch_value(2, setting_enabled.get(), &value)) {
    setting_enabled.set(value);
    print_state();
  } else if (is(1, "expendable") && switch_value(2, setting_expendable.get(), &value)) {
    setting_expendable.set(value);
    print_state();
  } else {
    Zeal::Game::print_chat("Usage: /keepcharge [on|off] | potions [on|off] | expendable [on|off] | list");
  }
  return true;
}

KeepCharge::KeepCharge(ZealService *zeal) {
  zeal->commands_hook->Add("/keepcharge", {},
                           "Keeps the last charge of multi-dose potions or expendable items (on|off, potions, expendable).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
}
