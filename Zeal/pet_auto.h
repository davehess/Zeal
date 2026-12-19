#pragma once
#include <Windows.h>

#include <string>
#include <vector>

#include "zeal_settings.h"

// /petauto: optional orders for a new pet (summoned or charmed), sent once about a second after it appears, and again
// after zoning (the server re-creates a familiar, and re-attaches a pet, on every zone-in).
// - notaunt: the explicit "taunt off" command (summoned pets are created taunting; /pet taunt is a toggle).
// - hold: the explicit "hold" command. The server honours it only with the Pet Discipline AA, and /pet attack or
//   /pet guard me releases it, as for a hold you give by hand.
// - famdismiss: "get lost" for a wizard's familiar, and only when the pet IS the familiar: a buff with the familiar
//   effect is up AND the pet is named "<you>`s familiar". The buff stays; the server summons the familiar again at
//   the next zone-in, so this repeats.
// Every order is explicit and idempotent, never a toggle.
class PetAuto {
 public:
  explicit PetAuto(class ZealService *zeal);
  ~PetAuto() = default;

  // Disable copy.
  PetAuto(PetAuto const &) = delete;
  PetAuto &operator=(PetAuto const &) = delete;

  // Per character: a necromancer and a magician on one account rarely want the same pet orders.
  ZealSetting<bool> setting_no_taunt = {false, "Zeal", "AutoPetTauntOff", true};
  ZealSetting<bool> setting_hold = {false, "Zeal", "AutoPetHold", true};
  ZealSetting<bool> setting_fam_dismiss = {false, "Zeal", "AutoPetFamiliarDismiss", true};

 private:
  void CallbackMainLoop();
  void ParseArgs(const std::vector<std::string> &args);
  bool ParseOnOff(ZealSetting<bool> &setting, const std::vector<std::string> &args);
  void PrintState() const;
  void Reset();
  static bool HasFamiliarBuff();

  short pet_id_ = 0;         // Most recently observed pet spawn id (<= 0 means no pet).
  DWORD pet_seen_ms_ = 0;    // Game time (ms) when pet_id_ was first observed.
  int stage_ = 0;            // 0 = waiting for the first attempt, 1 = waiting for the retry.
  bool done_ = false;        // Nothing more to do for pet_id_ (orders sent or gave up).
};
