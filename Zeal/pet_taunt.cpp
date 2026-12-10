#include "pet_taunt.h"

#include "callbacks.h"
#include "commands.h"
#include "game_functions.h"
#include "game_structures.h"
#include "string_util.h"
#include "zeal.h"

static constexpr DWORD kFirstAttemptMs = 1000;  // Give the server time to attach the new pet.
static constexpr DWORD kRetryAttemptMs = 2500;  // One retry if the pet entity was not found yet.

PetTaunt::PetTaunt(ZealService *zeal) {
  zeal->callbacks->AddGeneric([this]() { CallbackMainLoop(); }, callback_type::MainLoop);
  zeal->callbacks->AddGeneric([this]() { Reset(); }, callback_type::EnterZone);
  zeal->callbacks->AddGeneric([this]() { Reset(); }, callback_type::CharacterSelect);

  zeal->commands_hook->Add("/pettaunt", {}, "New pet orders: /pettaunt auto [on|off] (taunt off), /pettaunt hold [on|off]",
                           [this](std::vector<std::string> &args) {
                             ParseArgs(args);
                             return true;
                           });
}

void PetTaunt::Reset() {
  pet_id_ = 0;
  pet_seen_ms_ = 0;
  stage_ = 0;
  done_ = false;
}

void PetTaunt::PrintState() const {
  Zeal::Game::print_chat("Auto pet taunt off: %s, auto pet hold: %s", setting_auto_off.get() ? "ON" : "OFF",
                         setting_auto_hold.get() ? "ON" : "OFF");
}

// args[2] is on, off or absent (toggle). False on anything else.
bool PetTaunt::ParseOnOff(ZealSetting<bool> &setting, const std::vector<std::string> &args) {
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

void PetTaunt::ParseArgs(const std::vector<std::string> &args) {
  if (args.size() == 1) {
    PrintState();
    return;
  }
  bool ok = false;
  if (Zeal::String::compare_insensitive(args[1], "auto"))
    ok = ParseOnOff(setting_auto_off, args);
  else if (Zeal::String::compare_insensitive(args[1], "hold"))
    ok = ParseOnOff(setting_auto_hold, args);
  if (ok) {
    PrintState();
    return;
  }
  Zeal::Game::print_chat("Usage: /pettaunt [auto [on|off]] | [hold [on|off]]");
}

void PetTaunt::CallbackMainLoop() {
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
  const bool taunt_off = setting_auto_off.get();
  const bool hold = setting_auto_hold.get();
  if (!taunt_off && !hold) {  // Both off: leave this pet alone.
    done_ = true;
    return;
  }
  if (stage_ == 1 && elapsed < kRetryAttemptMs) return;

  // Summoned and charmed pets alike: the server applies a pet command to whatever the player's pet is now. Both
  // orders are explicit and idempotent, never toggles: "taunt off" (14) and "hold" (12). A charmed mob starts not
  // taunting but can be switched on with /pet taunt, so it gets the same treatment. Waiting for the entity is only a
  // sign that the client has the pet attached; no owner check, since a charmed mob may not carry our spawn id as its
  // owner. Hold needs the Pet Discipline AA; without it the server ignores the order.
  const auto *pet = Zeal::Game::get_entity_by_id(pet_id);
  if (pet) {
    if (taunt_off) Zeal::Game::pet_command(Zeal::GameEnums::PetCommand::TauntOff, 0);
    if (hold) Zeal::Game::pet_command(Zeal::GameEnums::PetCommand::Hold, 0);
    done_ = true;
    return;
  }

  if (stage_ == 0)
    stage_ = 1;  // Entity not found yet: retry once.
  else
    done_ = true;  // Give up on this pet.
}
