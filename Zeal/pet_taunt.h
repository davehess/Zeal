#pragma once
#include <Windows.h>

#include <string>
#include <vector>

#include "zeal_settings.h"

// Optionally turns the player's pet taunt off shortly after a new pet appears.
// Summoned pets are always created with taunt on and the pet taunt command is a toggle, so this
// sends the explicit (idempotent) "taunt off" pet command once per new pet.
class PetTaunt {
 public:
  explicit PetTaunt(class ZealService *zeal);
  ~PetTaunt() = default;

  // Disable copy.
  PetTaunt(PetTaunt const &) = delete;
  PetTaunt &operator=(PetTaunt const &) = delete;

  ZealSetting<bool> setting_auto_off = {false, "Zeal", "AutoPetTauntOff", false};

 private:
  void CallbackMainLoop();
  void ParseArgs(const std::vector<std::string> &args);
  void PrintState() const;
  void Reset();

  short pet_id_ = 0;         // Most recently observed pet spawn id (<= 0 means no pet).
  DWORD pet_seen_ms_ = 0;    // Game time (ms) when pet_id_ was first observed.
  int stage_ = 0;            // 0 = waiting for the first attempt, 1 = waiting for the retry.
  bool done_ = false;        // Nothing more to do for pet_id_ (command sent or gave up).
};
