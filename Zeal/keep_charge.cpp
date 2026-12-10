#include "keep_charge.h"

#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "hook_wrapper.h"
#include "string_util.h"
#include "zeal.h"

namespace {
constexpr unsigned char kUseItemGemSlot = 10;  // GAMECHARINFO::cast gem value for an item click (see Zeal::Game::use_item).
constexpr BYTE kSkillPotion = 21;              // GAMEITEMINFO Common.Skill: 21 = Expendable Potion
}  // namespace

// GAMECHARINFO::cast(gem, spell_id, item **, item_slot). Same address as the CastSpell hook in player_movement.cpp:
// hook_wrapper chains the two (the second detour copies the first one's jump into its trampoline). The argument types
// match that hook's (unsigned char gem, short spell id): a wider type would read the stack slot's unset upper bytes.
static int __fastcall KeepChargeCast(void *char_info, void *not_used, unsigned char gem, short spell_id,
                                     Zeal::GameStructures::GAMEITEMINFO **item, short item_slot) {
  auto *keep_charge = ZealService::get_instance()->keep_charge.get();
  if (gem == kUseItemGemSlot && item && keep_charge && keep_charge->should_block(*item)) {
    Zeal::Game::print_chat(USERCOLOR_SPELL_FAILURE, "Kept the last dose of %s (/keepcharge off to drink it).",
                           (*item)->Name);
    return 0;  // Same value the client returns when the cast does not start.
  }
  return ZealService::get_instance()->hooks->hook_map["KeepChargeCast"]->original(KeepChargeCast)(
      char_info, not_used, gem, spell_id, item, item_slot);
}

bool KeepCharge::should_block(const Zeal::GameStructures::GAMEITEMINFO *item) const {
  // Potions only (Skill 21), as asked: wands, gift boxes and bags with charges are left alone. Charges shares a byte with
  // StackCount (0x116); an item with a click spell uses it as charges (the convention in OutputFile::ItemIsStackable:
  // stackable means IsStackable && SpellId == 0). MaxCharges > 1 is a multi-dose potion: on Quarm every clickable potion
  // with more than one charge holds 2, 3, 5, 10, 22 or 58 doses (eqemu_items, 2026-12-10), never a stack size; single
  // potions are MaxCharges 1 and never blocked. Unlimited is 255, never 1.
  return setting_enabled.get() && item && item->Type == 0 && item->Common.Skill == kSkillPotion &&
         item->Common.SpellId > 0 && item->Common.MaxCharges > 1 && item->Common.Charges == 1;
}

bool KeepCharge::parse_command(const std::vector<std::string> &args) {
  if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "on"))
    setting_enabled.set(true);
  else if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "off"))
    setting_enabled.set(false);
  else if (args.size() != 1)
    Zeal::Game::print_chat("Usage: /keepcharge [on|off]");
  Zeal::Game::print_chat("Keep last dose is %s: clicking a multi-dose potion with one dose left %s.",
                         setting_enabled.get() ? "on" : "off", setting_enabled.get() ? "is blocked" : "drinks it");
  return true;
}

KeepCharge::KeepCharge(ZealService *zeal) {
  zeal->hooks->Add("KeepChargeCast", 0x004C483B, KeepChargeCast, hook_type_detour);
  zeal->commands_hook->Add("/keepcharge", {}, "Keeps the last dose of a multi-dose potion (on|off).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
}
