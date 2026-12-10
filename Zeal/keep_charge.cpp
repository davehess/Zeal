#include "keep_charge.h"

#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "hook_wrapper.h"
#include "string_util.h"
#include "zeal.h"

namespace {
constexpr UINT kUseItemGemSlot = 10;  // GAMECHARINFO::cast gem value for an item click (see Zeal::Game::use_item).
}  // namespace

// GAMECHARINFO::cast(gem, spell_id, item **, item_slot). Same address as the CastSpell hook in player_movement.cpp:
// hook_wrapper chains the two (the second detour copies the first one's jump into its trampoline).
static int __fastcall KeepChargeCast(Zeal::GameStructures::GAMECHARINFO *char_info, void *not_used, UINT gem,
                                     WORD spell_id, Zeal::GameStructures::GAMEITEMINFO **item, short item_slot) {
  auto *keep_charge = ZealService::get_instance()->keep_charge.get();
  if (gem == kUseItemGemSlot && item && keep_charge && keep_charge->should_block(*item)) {
    Zeal::Game::print_chat(USERCOLOR_SPELL_FAILURE, "Kept the last charge of %s; turn off with /keepcharge off.",
                           (*item)->Name);
    return 0;  // Same value the client returns when the cast does not start.
  }
  return ZealService::get_instance()->hooks->hook_map["KeepChargeCast"]->original(KeepChargeCast)(
      char_info, not_used, gem, spell_id, item, item_slot);
}

bool KeepCharge::should_block(const Zeal::GameStructures::GAMEITEMINFO *item) const {
  // Charges shares a byte with StackCount (0x116). An item with a click spell uses it as charges (the convention in
  // OutputFile::ItemIsStackable: stackable means IsStackable && SpellId == 0), and MaxCharges > 1 excludes single use
  // items. Unlimited is 255 (-1) so it never equals 1.
  return setting_enabled.get() && item && item->Type == 0 && item->Common.SpellId > 0 && item->Common.MaxCharges > 1 &&
         item->Common.Charges == 1;
}

bool KeepCharge::parse_command(const std::vector<std::string> &args) {
  if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "on"))
    setting_enabled.set(true);
  else if (args.size() == 2 && Zeal::String::compare_insensitive(args[1], "off"))
    setting_enabled.set(false);
  else if (args.size() != 1)
    Zeal::Game::print_chat("Usage: /keepcharge [on|off]");
  Zeal::Game::print_chat("Keep last charge is %s: clicking an item with one charge left %s.",
                         setting_enabled.get() ? "on" : "off", setting_enabled.get() ? "is blocked" : "uses it");
  return true;
}

KeepCharge::KeepCharge(ZealService *zeal) {
  zeal->hooks->Add("KeepChargeCast", 0x004C483B, KeepChargeCast, hook_type_detour);
  zeal->commands_hook->Add("/keepcharge", {}, "Blocks using the last charge of a multi-charge item (on|off).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
}
