#pragma once
#include <Windows.h>

#include <string>
#include <vector>

#include "zeal_settings.h"

// Optional orders for a new pet (summoned or charmed), sent once shortly after it appears and again after zoning:
// - taunt off: summoned pets are created taunting and /pet taunt is a toggle, so this sends the explicit (idempotent)
//   "taunt off" command instead.
// - hold: the explicit "hold" command (also idempotent). The server honours it only with the Pet Discipline AA, and
//   /pet attack or /pet guard me releases it, as for a hold you give by hand.
class PetTaunt {
 public:
  explicit PetTaunt(class ZealService *zeal);
  ~PetTaunt() = default;

  // Disable copy.
  PetTaunt(PetTaunt const &) = delete;
  PetTaunt &operator=(PetTaunt const &) = delete;

  ZealSetting<bool> setting_auto_off = {false, "Zeal", "AutoPetTauntOff", false};
  ZealSetting<bool> setting_auto_hold = {false, "Zeal", "AutoPetHold", false};

 private:
  void CallbackMainLoop();
  void ParseArgs(const std::vector<std::string> &args);
  bool ParseOnOff(ZealSetting<bool> &setting, const std::vector<std::string> &args);
  void PrintState() const;
  void Reset();

  short pet_id_ = 0;         // Most recently observed pet spawn id (<= 0 means no pet).
  DWORD pet_seen_ms_ = 0;    // Game time (ms) when pet_id_ was first observed.
  int stage_ = 0;            // 0 = waiting for the first attempt, 1 = waiting for the retry.
  bool done_ = false;        // Nothing more to do for pet_id_ (orders sent or gave up).
};
