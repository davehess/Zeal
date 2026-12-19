#include "pet_auto.h"

#include <cctype>
#include <climits>

#include "callbacks.h"
#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "string_util.h"
#include "zeal.h"

static constexpr DWORD kFirstAttemptMs = 1000;  // Give the server time to attach the new pet.
static constexpr DWORD kRetryAttemptMs = 2500;  // One retry if the pet entity was not found yet.
static constexpr BYTE kSpellEffectFamiliar = 108;  // SE_Familiar (server common/spdat.h).

PetAuto::PetAuto(ZealService *zeal) {
  zeal->callbacks->AddGeneric([this]() { CallbackMainLoop(); }, callback_type::MainLoop);
  zeal->callbacks->AddGeneric([this]() { Reset(); }, callback_type::EnterZone);
  zeal->callbacks->AddGeneric([this]() { Reset(); }, callback_type::CharacterSelect);

  zeal->commands_hook->Add("/petauto", {},
                           "Orders for a new pet: /petauto notaunt|hold|famdismiss [on|off]; /petauto shows them",
                           [this](std::vector<std::string> &args) {
                             ParseArgs(args);
                             return true;
                           });
}

void PetAuto::Reset() {
  pet_id_ = 0;
  pet_seen_ms_ = 0;
  stage_ = 0;
  done_ = false;
}

void PetAuto::PrintState() const {
  Zeal::Game::print_chat("Pet auto: notaunt %s, hold %s, famdismiss %s", setting_no_taunt.get() ? "ON" : "OFF",
                         setting_hold.get() ? "ON" : "OFF", setting_fam_dismiss.get() ? "ON" : "OFF");
}

// args[2] is on, off or absent (toggle). False on anything else.
bool PetAuto::ParseOnOff(ZealSetting<bool> &setting, const std::vector<std::string> &args) {
  if (args.size() == 2) {
    setting.toggle();
  } else if (args.size() == 3 && Zeal::String::compare_insensitive(args[2], "on")) {
    setting.set(true);
  } else if (args.size() == 3 && Zeal::String::compare_insensitive(args[2], "off")) {
    setting.set(false);
  } else {
    return false;
  }
  if (setting.get()) {  // Turning one on also covers the pet you already have.
    stage_ = 0;
    done_ = false;
  }
  return true;
}

void PetAuto::ParseArgs(const std::vector<std::string> &args) {
  if (args.size() == 1) {
    PrintState();
    return;
  }
  bool ok = false;
  if (Zeal::String::compare_insensitive(args[1], "notaunt"))
    ok = ParseOnOff(setting_no_taunt, args);
  else if (Zeal::String::compare_insensitive(args[1], "hold"))
    ok = ParseOnOff(setting_hold, args);
  else if (Zeal::String::compare_insensitive(args[1], "famdismiss"))
    ok = ParseOnOff(setting_fam_dismiss, args);
  if (ok) {
    PrintState();
    return;
  }
  Zeal::Game::print_chat("Usage: /petauto [notaunt|hold|famdismiss [on|off]]");
}

// True when one of the player's buffs carries the familiar effect. A familiar can only be summoned with no other pet
// out, and its buff is what re-creates it at zone-in, so while that buff is up the player's pet is the familiar.
bool PetAuto::HasFamiliarBuff() {
  const auto *self = Zeal::Game::get_self();
  const auto *char_info = self ? self->CharInfo : nullptr;
  const auto *spell_mgr = Zeal::Game::get_spell_mgr();
  if (!char_info || !spell_mgr) return false;
  for (size_t i = 0; i < GAME_NUM_BUFFS; ++i) {
    const WORD spell_id = char_info->Buff[i].SpellId;
    if (spell_id == USHRT_MAX || spell_id == 0 || spell_id >= GAME_NUM_SPELLS) continue;
    const auto *spell = spell_mgr->Spells[spell_id];
    if (!spell) continue;
    for (int e = 0; e < 12; ++e)
      if (spell->Attrib[e] == kSpellEffectFamiliar) return true;
  }
  return false;
}

// True when the pet is named as the player's familiar. The server names one "<owner>`s_familiar" (EQMacEmu
// zone/pets.cpp, petnaming 1), and the spawn name can carry trailing digits. Compared case-insensitively with
// the underscore read as a space and either apostrophe accepted.
static bool is_named_own_familiar(const Zeal::GameStructures::Entity *pet) {
  const auto *self = Zeal::Game::get_self();
  if (!pet || !self) return false;
  auto normalize = [](const char *raw) {
    std::string out;
    for (const char *c = raw; *c; ++c) {
      char ch = *c;
      if (ch == '_') ch = ' ';
      if (ch == '\'') ch = '`';
      out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    while (!out.empty() && std::isdigit(static_cast<unsigned char>(out.back()))) out.pop_back();
    return out;
  };
  const std::string owner = normalize(self->Name);
  return !owner.empty() && normalize(pet->Name) == owner + "`s familiar";
}

void PetAuto::CallbackMainLoop() {
  const auto *self = Zeal::Game::get_self();
  if (!self || !self->ActorInfo) {  // Zoning or character select.
    Reset();
    return;
  }

  // PetID is a SHORT that is -1 or 0 when there is no pet.
  const short pet_id = self->ActorInfo->PetID;
  if (pet_id <= 0) {
    Reset();
    return;
  }

  const DWORD now = Zeal::Game::get_game_time();
  if (pet_id != pet_id_) {  // New pet: start the settle timer.
    pet_id_ = pet_id;
    pet_seen_ms_ = now;
    stage_ = 0;
    done_ = false;
    return;
  }
  if (done_) return;

  const DWORD elapsed = now - pet_seen_ms_;
  if (elapsed < kFirstAttemptMs) return;
  const bool no_taunt = setting_no_taunt.get();
  const bool hold = setting_hold.get();
  const bool fam_dismiss = setting_fam_dismiss.get();
  if (!no_taunt && !hold && !fam_dismiss) {  // All off: leave this pet alone.
    done_ = true;
    return;
  }
  if (stage_ == 1 && elapsed < kRetryAttemptMs) return;

  // The server applies a pet command to whatever the player's pet is now, so there is no owner check (a charmed mob
  // may not carry our spawn id as its owner). Waiting for the entity is only a sign the client has the pet attached.
  const auto *pet = Zeal::Game::get_entity_by_id(pet_id);
  if (pet) {
    if (fam_dismiss && HasFamiliarBuff() && is_named_own_familiar(pet)) {
      Zeal::Game::pet_command(Zeal::GameEnums::PetCommand::GoAway, 0);  // The familiar goes; its buff stays.
    } else {
      if (no_taunt) Zeal::Game::pet_command(Zeal::GameEnums::PetCommand::TauntOff, 0);
      if (hold) Zeal::Game::pet_command(Zeal::GameEnums::PetCommand::Hold, 0);
    }
    done_ = true;
    return;
  }

  if (stage_ == 0)
    stage_ = 1;  // Entity not found yet: retry once.
  else
    done_ = true;  // Give up on this pet.
}
