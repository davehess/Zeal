#include "keep_charge.h"

#include <algorithm>
#include <cstring>

#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "hook_wrapper.h"
#include "string_util.h"
#include "zeal.h"

namespace {
constexpr unsigned char kUseItemGemSlot = 10;  // GAMECHARINFO::cast gem value for an item click (see Zeal::Game::use_item).
constexpr BYTE kSkillPotion = 21;              // GAMEITEMINFO Common.Skill: 21 = Expendable Potion
constexpr BYTE kEffectExpendable = 3;          // Common.EffectType: 3 = click anywhere, EXPENDABLE (gone at 0 charges)
constexpr size_t kItemNameSize = 0x40;         // GAMEITEMINFO Name[0x40]

// An item name as the client holds it, without the separators the name list uses.
std::string clean_name(const char *name) {
  std::string text(name, strnlen(name, kItemNameSize));
  text.erase(std::remove_if(text.begin(), text.end(),
                            [](char c) { return c == '|' || c == '=' || static_cast<unsigned char>(c) < 0x20; }),
             text.end());
  return text;
}

// The charge byte means charges for an item with a click spell (Charges shares 0x116 with StackCount; the convention in
// OutputFile::ItemIsStackable: stackable means IsStackable && SpellId == 0). MaxCharges > 1 leaves out single-use items,
// which would otherwise never be usable; unlimited (255) never has 1 left.
bool on_last_of_several(const Zeal::GameStructures::GAMEITEMINFO *item) {
  return item && item->Type == 0 && item->Common.SpellId > 0 && item->Common.MaxCharges > 1 &&
         item->Common.Charges == 1;
}
}  // namespace

// GAMECHARINFO::cast(gem, spell_id, item **, item_slot). Same address as the CastSpell hook in player_movement.cpp:
// hook_wrapper chains the two (the second detour copies the first one's jump into its trampoline). The argument types
// match that hook's (unsigned char gem, short spell id): a wider type would read the stack slot's unset upper bytes.
static int __fastcall KeepChargeCast(void *char_info, void *not_used, unsigned char gem, short spell_id,
                                     Zeal::GameStructures::GAMEITEMINFO **item, short item_slot) {
  auto *keep_charge = ZealService::get_instance()->keep_charge.get();
  const char *reason = (gem == kUseItemGemSlot && item && keep_charge) ? keep_charge->block_reason(*item) : nullptr;
  if (reason) {
    Zeal::Game::print_chat(USERCOLOR_SPELL_FAILURE, "Kept the last charge of %s (%s).", (*item)->Name, reason);
    return 0;  // Same value the client returns when the cast does not start.
  }
  return ZealService::get_instance()->hooks->hook_map["KeepChargeCast"]->original(KeepChargeCast)(
      char_info, not_used, gem, spell_id, item, item_slot);
}

const char *KeepCharge::block_reason(const Zeal::GameStructures::GAMEITEMINFO *item) const {
  if (!on_last_of_several(item)) return nullptr;
  // Listed by number first: that one the player chose by name.
  if (is_listed(item->ID)) return "listed: /keepcharge remove to use it";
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

std::vector<int> KeepCharge::get_ids() const {
  std::vector<int> ids;
  for (const auto &token : Zeal::String::split(setting_item_ids.get(), ",")) {
    int id = 0;
    if (Zeal::String::tryParse(token, &id, true) && id > 0) ids.push_back(id);
  }
  return ids;
}

void KeepCharge::set_ids(const std::vector<int> &ids) {
  std::string text;
  for (int id : ids) text += (text.empty() ? "" : ",") + std::to_string(id);
  if (text != setting_item_ids.get()) setting_item_ids.set(text);
}

std::map<int, std::string> KeepCharge::get_names() const {
  std::map<int, std::string> names;
  for (const auto &entry : Zeal::String::split(setting_item_names.get(), "|")) {
    const auto eq = entry.find('=');
    int id = 0;
    if (eq != std::string::npos && Zeal::String::tryParse(entry.substr(0, eq), &id, true) && id > 0)
      names[id] = entry.substr(eq + 1);
  }
  return names;
}

// Stores the names of the ids still listed (a removed id's name is dropped).
void KeepCharge::set_names(const std::map<int, std::string> &names) {
  const auto ids = get_ids();
  std::string text;
  for (const auto &[id, item_name] : names) {
    if (std::find(ids.begin(), ids.end(), id) == ids.end() || item_name.empty()) continue;
    text += (text.empty() ? "" : "|") + std::to_string(id) + "=" + item_name;
  }
  if (text != setting_item_names.get()) setting_item_names.set(text);
}

bool KeepCharge::is_listed(int item_id) const {
  const auto ids = get_ids();
  return std::find(ids.begin(), ids.end(), item_id) != ids.end();
}

// Adds or removes one id. `name` is remembered when given (from a link or the cursor). `held` is the item on the cursor
// when it is that item: a single-charge item gets a warning (it is never blocked, see on_last_of_several).
void KeepCharge::set_listed(int item_id, bool listed, const std::string &name,
                            const Zeal::GameStructures::GAMEITEMINFO *held) {
  auto ids = get_ids();
  auto it = std::find(ids.begin(), ids.end(), item_id);
  auto names = get_names();
  if (listed && it == ids.end()) ids.push_back(item_id);
  if (!listed && it != ids.end()) ids.erase(it);
  set_ids(ids);
  if (listed && !name.empty()) names[item_id] = name;
  // The name for the chat line: the one given, else the one stored before this change (a removed id's is dropped below).
  const std::string shown_name =
      !name.empty() ? name : (names.count(item_id) ? names.at(item_id) : std::string("name not seen yet"));
  set_names(names);
  Zeal::Game::print_chat("Keep last charge: %d %s %s.", item_id, shown_name.c_str(),
                         listed ? "is kept at its last charge" : "is no longer listed");
  if (listed && held && held->ID == item_id && held->Type == 0 && held->Common.MaxCharges <= 1)
    Zeal::Game::print_chat("  It holds only one charge, so it is never held back (only items with 2+ charges are).");
}

// A number, or an item link (the client's link text: marker 0x12, a 6-digit item id, the name, marker; a name with spaces
// arrives split across args, so the link is put back together from `start` on, as Looting::parse_protect does).
bool KeepCharge::parse_item_arg(const std::vector<std::string> &args, size_t start, int *id, std::string *name) const {
  constexpr char kMarker = 0x12;
  if (args.size() <= start) return false;
  if (args[start].size() >= 8 && args[start].front() == kMarker) {
    std::string link = args[start];
    for (size_t i = start + 1; i < args.size(); ++i) link += " " + args[i];
    int value = 0;
    if (link.back() != kMarker || !Zeal::String::tryParse(link.substr(2, 6), &value, true) || value <= 0 || value > 0xFFFF)
      return false;
    *id = value;
    *name = clean_name(link.substr(8, link.length() - 1 - 8).c_str());
    return true;
  }
  int value = 0;
  if (args.size() != start + 1 || !Zeal::String::tryParse(args[start], &value, true) || value <= 0 || value > 0xFFFF)
    return false;
  *id = value;
  name->clear();
  return true;
}

bool KeepCharge::parse_protect_expendable(const std::vector<std::string> &args) {
  // args[0] is /protect, args[1] is "expendable".
  const auto *char_info = Zeal::Game::get_char_info();
  const auto *cursor = char_info ? char_info->CursorItem : nullptr;
  int id = 0;
  std::string name;
  if (args.size() == 2) {
    print_state();
  } else if (args.size() == 3 && Zeal::String::compare_insensitive(args[2], "cursor")) {
    if (cursor)
      set_listed(cursor->ID, !is_listed(cursor->ID), clean_name(cursor->Name), cursor);
    else
      Zeal::Game::print_chat("No item on your cursor: /protect expendable cursor");
  } else if (parse_item_arg(args, 2, &id, &name)) {
    const bool held = cursor && cursor->ID == id;
    set_listed(id, !is_listed(id), name.empty() && held ? clean_name(cursor->Name) : name, held ? cursor : nullptr);
  } else {
    Zeal::Game::print_chat("Usage: /protect expendable <item id> | <item link> | cursor: toggles keeping its last charge");
  }
  return true;
}

void KeepCharge::print_state() const {
  Zeal::Game::print_chat("Keep last charge (an item click that would spend the last of 2+ charges does nothing):");
  Zeal::Game::print_chat("  potions %s (/keepcharge on|off)", setting_enabled.get() ? "on" : "off");
  Zeal::Game::print_chat("  expendable %s (/keepcharge expendable [on|off])", setting_expendable.get() ? "on" : "off");
  const auto ids = get_ids();
  const auto names = get_names();
  if (ids.empty()) {
    Zeal::Game::print_chat("  listed: none (/protect expendable <item id | item link | cursor>)");
    return;
  }
  std::string text;
  for (int id : ids)
    text += (text.empty() ? "" : ", ") + std::to_string(id) + " " +
            (names.count(id) ? names.at(id) : std::string("(name not seen yet)"));
  Zeal::Game::print_chat("  listed: %s", text.c_str());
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
  const auto *char_info = Zeal::Game::get_char_info();
  const auto *cursor = char_info ? char_info->CursorItem : nullptr;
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
  } else if (is(1, "cursor")) {
    // The item held on the cursor: on lists it, off unlists it, nothing toggles it.
    if (!cursor) {
      Zeal::Game::print_chat("Hold the item on your cursor first: /keepcharge cursor [on|off]");
    } else if (switch_value(2, is_listed(cursor->ID), &value)) {
      set_listed(cursor->ID, value, clean_name(cursor->Name), cursor);
    } else {
      Zeal::Game::print_chat("Usage: /keepcharge cursor [on|off]");
    }
  } else if (is(1, "add") || is(1, "remove")) {
    // With no number, the item held on the cursor; otherwise a number or an item link.
    int id = 0;
    std::string name;
    if (args.size() == 2) {
      if (!cursor) {
        Zeal::Game::print_chat("Hold the item on your cursor, or give its number or link: /keepcharge %s <item>",
                               args[1].c_str());
        return true;
      }
      id = cursor->ID;
    } else if (!parse_item_arg(args, 2, &id, &name)) {
      Zeal::Game::print_chat("Usage: /keepcharge add|remove <item id | item link>");
      return true;
    }
    const bool held = cursor && cursor->ID == id;
    set_listed(id, is(1, "add"), name.empty() && held ? clean_name(cursor->Name) : name, held ? cursor : nullptr);
  } else {
    Zeal::Game::print_chat(
        "Usage: /keepcharge [on|off] | potions [on|off] | expendable [on|off] | cursor [on|off] | add|remove "
        "[<item id | item link>] | list   (also /protect expendable <item id | item link | cursor>)");
  }
  return true;
}

KeepCharge::KeepCharge(ZealService *zeal) {
  zeal->hooks->Add("KeepChargeCast", 0x004C483B, KeepChargeCast, hook_type_detour);
  zeal->commands_hook->Add("/keepcharge", {},
                           "Keeps the last charge of potions, expendables or listed items "
                           "(on|off, expendable, cursor, add|remove, list).",
                           [this](std::vector<std::string> &args) { return parse_command(args); });
}
