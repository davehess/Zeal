#include "named_pipe.h"

#include <cstring>

#include <Windows.h>
#include <winioctl.h>
#include <zone_map.h>

#include <cmath>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#include "assist_target.h"
#include "callbacks.h"
#include "chat.h"
#include "commands.h"
#include "entity_manager.h"
#include "game_addresses.h"
#include "game_functions.h"
#include "game_structures.h"
#include "hook_wrapper.h"
#include "item_display.h"
#include "labels.h"
#include "string_util.h"
#include "tick.h"
#include "zeal.h"

static constexpr const char *TICK_MESSAGE = "Tick";

const std::map<int, std::string> LabelNames = {
    {1, "Name"},
    {2, "Level"},
    {3, "Class"},
    {4, "Deity"},
    {5, "Strength"},
    {6, "Stamina"},
    {7, "Dexterity"},
    {8, "Agility"},
    {9, "Wisdom"},
    {10, "Intelligence"},
    {11, "Charisma"},
    {12, "SaveVsPoison"},
    {13, "SaveVsDisease"},
    {14, "SaveVsFire"},
    {15, "SaveVsCold"},
    {16, "SaveVsMagic"},
    {17, "CurrentHP"},
    {18, "MaxHP"},
    {19, "HPPerc"},
    {20, "ManaPerc"},
    {21, "STAPerc"},
    {22, "CurrentMitigation"},
    {23, "CurrentOffense"},
    {24, "Weight"},
    {25, "MaxWeight"},
    {26, "ExpPerc"},
    {27, "AltExpPerc"},
    {28, "TargetName"},
    {29, "TargetHPPerc"},
    {30, "GroupMember1Name"},
    {31, "GroupMember2Name"},
    {32, "GroupMember3Name"},
    {33, "GroupMember4Name"},
    {34, "GroupMember5Name"},
    {35, "GroupMember1HPPerc"},
    {36, "GroupMember2HPPerc"},
    {37, "GroupMember3HPPerc"},
    {38, "GroupMember4HPPerc"},
    {39, "GroupMember5HPPerc"},
    {40, "GroupPet1HPPerc"},
    {41, "GroupPet2HPPerc"},
    {42, "GroupPet3HPPerc"},
    {43, "GroupPet4HPPerc"},
    {44, "GroupPet5HPPerc"},
    {45, "Buff0"},
    {46, "Buff1"},
    {47, "Buff2"},
    {48, "Buff3"},
    {49, "Buff4"},
    {50, "Buff5"},
    {51, "Buff6"},
    {52, "Buff7"},
    {53, "Buff8"},
    {54, "Buff9"},
    {55, "Buff10"},
    {56, "Buff11"},
    {57, "Buff12"},
    {58, "Buff13"},
    {59, "Buff14"},
    {60, "Spell1XMLName0"},
    {61, "Spell2XMLName1"},
    {62, "Spell3XMLName2"},
    {63, "Spell4XMLName3"},
    {64, "Spell5XMLName4"},
    {65, "Spell6XMLName5"},
    {66, "Spell7XMLName6"},
    {67, "Spell8XMLName7"},
    {68, "PlayerPetName"},
    {69, "PlayerPetHPPerc"},
    {70, "PlayerCurrentHPMaxHP"},
    {71, "CurrentAAPoints"},
    {72, "CurrentAAPerc"},
    {73, "LastName"},
    {74, "Title"},
    {80, "Mana/MaxMana"},
    {81, "ExpPH"},
    {82, "TargetPetOwner"},
    {124, "Mana"},
    {125, "MaxMana"},
    {134, "CastingName"},
    {135, "Buff15"},
    {136, "Buff16"},
    {137, "Buff17"},
    {138, "Buff18"},
    {139, "Buff19"},
    {140, "Buff20"},
};
const std::map<int, std::string> GaugeNames = {
    {1, "HP"},
    {2, "Mana"},
    {3, "Stamina"},
    {4, "Experience"},
    {5, "AltExp"},
    {6, "Target"},
    {7, "Casting"},
    {8, "Breath"},
    {9, "Memorize"},
    {10, "Scribe"},
    {11, "Group1HP"},
    {12, "Group2HP"},
    {13, "Group3HP"},
    {14, "Group4HP"},
    {15, "Group5HP"},
    {16, "PetHP"},
    {17, "Group1PetHP"},
    {18, "Group2PetHP"},
    {19, "Group3PetHP"},
    {20, "Group4PetHP"},
    {21, "Group5PetHP"},
    {23, "ExpPerHR"},
    {24, "ServerTick"},
    {25, "SpellCooldown"},
    {26, "Spell0Recast"},
    {27, "Spell1Recast"},
    {28, "Spell2Recast"},
    {29, "Spell3Recast"},
    {30, "Spell4Recast"},
    {31, "Spell5Recast"},
    {32, "Spell6Recast"},
    {33, "Spell6Recast"},
};

static nlohmann::json toJson(const Vec3 &position) {
  nlohmann::json data = {{"x", position.x}, {"y", position.y}, {"z", position.z}};
  return data;
}

// How a player is rendered, as anyone looking at them sees it: race, gender, model size, face,
// hair and beard, and the worn equipment with its tints. Lets a consumer draw raid and group
// members as they look in game rather than guessing.
static nlohmann::json appearanceJson(const Zeal::GameStructures::Entity *entity) {
  nlohmann::json data = nlohmann::json::object();
  data["race"] = entity->Race;      // RACE_x
  data["gender"] = entity->Gender;  // GENDER_x
  data["texture"] = entity->Texture;
  data["size"] = entity->Height;  // Model height / scale.
  data["face"] = entity->Face;
  data["hair_style"] = entity->HairStyle;
  data["hair_color"] = entity->HairColor;
  data["beard_style"] = entity->BeardStyle;
  data["beard_color"] = entity->BeardColor;
  // Same layout as target_equipment: 7 material slots (head, chest, arms, wrist, hands, legs, feet)
  // followed by the primary and secondary item types.
  nlohmann::json equipment = nlohmann::json::array();
  for (int i = 0; i < 7; ++i) equipment.push_back(entity->EquipmentMaterialType[i]);
  equipment.push_back(entity->EquipmentPrimaryItemType);
  equipment.push_back(entity->EquipmentSecondaryItemType);
  data["equipment"] = equipment;
  // The tint of each of the 7 material slots, as the client stores it (0xRRGGBB in the low 24 bits).
  nlohmann::json colors = nlohmann::json::array();
  for (int i = 0; i < 7; ++i) colors.push_back(entity->EquipmentMaterialColor[i]);
  data["equipment_colors"] = colors;
  return data;
}

pipe_data::pipe_data(pipe_data_type _type, std::string _data) {
  data = _data;
  if (Zeal::Game::is_in_game() && Zeal::Game::get_self())
    character = Zeal::Game::get_self()->Name;
  else
    character = "";
  type = _type;
}

void log_hook(char *data) {
  ZealService *zeal = ZealService::get_instance();
  if (zeal->pipe && zeal->pipe->is_connected()) {
    pipe_data pd(pipe_data_type::log, data);
    zeal->pipe->write(pd.serialize().dump());
  }
  zeal->hooks->hook_map["logtextfile"]->original(log_hook)(data);
}

void NamedPipe::chat_msg(const char *data, int color_index) {
  if (!is_connected()) return;

  try {
    std::string sanitized_data(data);

    // sanitization: Remove non-printable characters
    sanitized_data.erase(
        std::remove_if(sanitized_data.begin(), sanitized_data.end(), [](unsigned char c) { return !std::isprint(c); }),
        sanitized_data.end());

    nlohmann::json jd = {{"type", color_index}, {"text", sanitized_data}};
    write(jd.dump(), pipe_data_type::log);
  } catch (const std::exception &e) {
  }
}

bool IsPipeConnected(HANDLE hPipe) {
  DWORD dwBytesAvailable, dwBytesLeftThisMessage, dwBytesMessage;
  BOOL bSuccess = PeekNamedPipe(hPipe, NULL, 0, NULL, &dwBytesAvailable, &dwBytesLeftThisMessage);
  if (!bSuccess) {
    // Error occurred while checking pipe state
    return false;
  }
  return dwBytesAvailable > 0;  // Return true if bytes are available for reading (pipe is connected)
}

void NamedPipe::main_loop() {
  update_pipe_handles();  // Handle thread synchronization.
  auto_consider();
  write_aa();
  snapshot_write();  // Returns immediately unless /pipefile is on.

  if (!is_active() || pipe_delay.get() <= 0)  // Don't waste cpu time if not connected (or file output) or disabled.
    return;

  // With only the snapshot file consuming the data, there is no point in building it faster than the file is written.
  const ULONGLONG interval =
      is_connected() ? static_cast<ULONGLONG>(pipe_delay.get())
                     : (std::max)(static_cast<ULONGLONG>(pipe_delay.get()), pipe_file_fast.get() ? 250ULL : 1000ULL);
  static auto last_output = GetTickCount64();
  if (GetTickCount64() - last_output > interval) {
    const auto *raid_info = Zeal::Game::RaidInfo;
    if (raid_info->is_in_raid()) {
      const auto entity_manager = ZealService::get_instance()->entity_manager.get();  // Short-term ptr.
      nlohmann::json raid_array = nlohmann::json::array();
      for (int i = 0; i < Zeal::GameStructures::RaidInfo::kRaidMaxMembers; i++) {
        const Zeal::GameStructures::RaidMember &member = raid_info->MemberList[i];
        if (member.Name[0] == 0) continue;  // Empty slot.

        nlohmann::json raid_data = nlohmann::json::object();

        const auto &entity = entity_manager->Get(member.Name);
        if (entity) {
          raid_data["spawn_id"] = entity->SpawnId;
          raid_data["loc"] = toJson(entity->Position);
          raid_data["heading"] = entity->Heading;
          if (pipe_verbose.get()) {
            raid_data["appearance"] = appearanceJson(entity);
            raid_data["hp_current"] = entity->HpCurrent;
            raid_data["hp_max"] = entity->HpMax;
            raid_data["zone_id"] = entity->ZoneId;
          }
        }
        if (pipe_away.get()) raid_data["in_zone"] = (entity != nullptr);

        raid_data["group"] = (member.GroupNumber == Zeal::GameStructures::RaidMember::kRaidUngrouped)
                                 ? "0"
                                 : std::to_string(member.GroupNumber + 1);
        raid_data["name"] = member.Name;
        raid_data["level"] = member.PlayerLevel;
        raid_data["class"] = member.Class;
        raid_data["rank"] = (strcmp(member.Name, raid_info->LeaderName) == 0) ? "Raid Leader"
                            : member.IsGroupLeader                            ? "Group Leader"
                                                                              : "";

        raid_array.push_back(raid_data);
      }
      write(raid_array.dump(), pipe_data_type::raid);
    } else if (pipe_file.get()) {
      snapshot_clear(pipe_data_type::raid);  // Left the raid: don't leave the last roster in the file.
    }

    const auto *group_info = Zeal::Game::GroupInfo;
    if (group_info->is_in_group()) {
      nlohmann::json group_array = nlohmann::json::array();

      for (int i = 0; i < GAME_NUM_GROUP_MEMBERS; i++) {
        Zeal::GameStructures::Entity *member = group_info->EntityList[i];
        if ((strlen(group_info->Names[i]) > 0) && member) {
          nlohmann::json group_data = nlohmann::json::object();
          group_data["name"] = group_info->Names[i];
          group_data["spawn_id"] = member->SpawnId;
          group_data["loc"] = toJson(member->Position);
          group_data["heading"] = member->Heading;
          if (pipe_verbose.get()) {
            group_data["appearance"] = appearanceJson(member);
            group_data["hp_current"] = member->HpCurrent;
            group_data["hp_max"] = member->HpMax;
            group_data["class"] = member->Class;
            group_data["level"] = member->Level;
            group_data["zone_id"] = member->ZoneId;
          }
          if (pipe_away.get()) group_data["in_zone"] = true;

          group_array.push_back(group_data);
        } else if (pipe_away.get() && strlen(group_info->Names[i]) > 0) {
          // A named member with no entity is out of the zone: send the name only, so a consumer can tell
          // "left the zone" from "left the group".
          nlohmann::json away_data = nlohmann::json::object();
          away_data["name"] = group_info->Names[i];
          away_data["in_zone"] = false;
          group_array.push_back(away_data);
        } else {
          continue;
        }
      }
      write(group_array.dump(), pipe_data_type::group);
    } else if (pipe_file.get()) {
      snapshot_clear(pipe_data_type::group);
    }

    nlohmann::json label_array = nlohmann::json::array();
    for (auto &[id, name] : LabelNames) {
      nlohmann::json meta_data = nlohmann::json::object();
      nlohmann::json label_data = nlohmann::json::object();
      std::string value;
      if (id >= 45 && id <= 59 && Zeal::Game::get_char_info())  // buff
      {
        int spellId = Zeal::Game::get_char_info()->Buff[id - 45].SpellId;
        int buffTicks = 0;
        if (spellId != USHRT_MAX) buffTicks = Zeal::Game::get_char_info()->Buff[id - 45].Ticks;
        meta_data["ticks"] = buffTicks;
      }
      if (ZealService::get_instance()->labels_hook->GetLabel(id, value)) {
        label_data["type"] = id;
        label_data["value"] = value;
        label_data["meta"] = meta_data;
        label_array.push_back(label_data);
      }
    }
    nlohmann::json gauge_array = nlohmann::json::array();
    for (auto &[id, name] : GaugeNames) {
      nlohmann::json gauge_data = nlohmann::json::object();
      std::string text;
      int val = ZealService::get_instance()->labels_hook->GetGauge(id, text);
      gauge_data["type"] = id;
      gauge_data["text"] = text;
      gauge_data["value"] = val;
      gauge_array.push_back(gauge_data);
    }

    write(label_array.dump(), pipe_data_type::label);
    write(gauge_array.dump(), pipe_data_type::gauge);

    if (Zeal::Game::get_self()) {
      nlohmann::json player_data = nlohmann::json::object();
      player_data["zone"] = Zeal::Game::get_self()->ZoneId;
      player_data["location"] = toJson(Zeal::Game::get_self()->Position);
      player_data["heading"] = Zeal::Game::get_self()->Heading;
      player_data["autoattack"] = (bool)(*(BYTE *)0x7f6ffe);
      player_data["spawn_id"] = Zeal::Game::get_self()->SpawnId;
      // Spawn id of the current target and pet. Both keys are omitted when
      // there is no target / no pet, so a consumer tests for presence rather
      // than for a sentinel value.
      // PetID is a SHORT that holds -1 (not 0) when there is no pet, so it is
      // range checked rather than tested for truthiness. zone_map.cpp gets away
      // with a plain truthiness test only because get_entity_by_id() rejects a
      // negative id downstream; there is no such backstop here.
      const auto *target = Zeal::Game::get_target();
      if (target) {
        player_data["target_id"] = target->SpawnId;
        // Descriptors for the current target. A consumer that maps a spawn back to
        // a server database cannot do it by name alone: same-name spawns can be
        // backed by different database rows with different levels, classes and
        // loot. The spawn id does not resolve that either, since it identifies a
        // live entity rather than a database row. Level, class, race and position
        // are what actually separate them.
        // The name is included so that a consumer does not have to parse eqtype 28,
        // whose text is formatting dependent (see /labels showtargetspawnid).
        player_data["target_name"] = Zeal::Game::trim_name(target->Name);
        player_data["target_type"] = target->Type;  // EntityTypes
        player_data["target_level"] = target->Level;
        player_data["target_class"] = target->Class;  // ClassTypes
        player_data["target_race"] = target->Race;    // RACE_x
        // Appearance. Same-name spawns that share level, class and race can still be
        // backed by different database rows that render differently (body texture,
        // gender, model size), and all of that is visible on screen.
        player_data["target_texture"] = target->Texture;
        player_data["target_gender"] = target->Gender;  // GENDER_x
        player_data["target_size"] = target->Height;    // Model height / scale.
        // Worn equipment as rendered: 7 material slots (head, chest, arms, wrist, hands,
        // legs, feet) followed by the primary and secondary item types.
        nlohmann::json equipment = nlohmann::json::array();
        for (int i = 0; i < 7; ++i) equipment.push_back(target->EquipmentMaterialType[i]);
        equipment.push_back(target->EquipmentPrimaryItemType);
        equipment.push_back(target->EquipmentSecondaryItemType);
        player_data["target_equipment"] = equipment;
        // The target's position is only exported while it is close to the player
        // (server policy), so this can't be used to locate spawns across a zone.
        auto self = Zeal::Game::get_self();  // This is known to be non-null from above.
        float distance_sq = (target->Position.x - self->Position.x) * (target->Position.x - self->Position.x) +
                            (target->Position.y - self->Position.y) * (target->Position.y - self->Position.y) +
                            (target->Position.z - self->Position.z) * (target->Position.z - self->Position.z);
        if (distance_sq < 250.f * 250.f) player_data["target_loc"] = toJson(target->Position);
        // The target's own target, exactly as /assistbar shows it ("ToT:"). Omitted unless the bar is on in
        // assist mode and has a current answer for this target.
        const auto *assist_target = ZealService::get_instance()->assist_target.get();
        const auto *target_target = assist_target ? assist_target->GetTargetOfTarget() : nullptr;
        if (target_target) {
          player_data["target_target_id"] = target_target->SpawnId;
          player_data["target_target_name"] = Zeal::Game::trim_name(target_target->Name);
        }
      }
      const auto *actor_info = Zeal::Game::get_self()->ActorInfo;
      if (actor_info && actor_info->PetID > 0) {
        player_data["pet_id"] = actor_info->PetID;
        // No distance cap here (unlike target_loc): this is the player's own pet, and Zeal's map already draws it
        // at any distance.
        const auto *pet = Zeal::Game::get_entity_by_id(actor_info->PetID);
        if (pet) {
          player_data["pet_loc"] = toJson(pet->Position);
          player_data["pet_heading"] = pet->Heading;
        }
      }
      if (pipe_verbose.get()) {
        // Own movement speed as the percentage the map's speed text shows (ZoneMap::render_labels): the mount's
        // speed while riding, relative to the 0.7 base run speed, rounded the same way.
        const auto *mount = actor_info ? actor_info->Mount : nullptr;
        const float speed = mount ? mount->MovementSpeed : Zeal::Game::get_self()->MovementSpeed;
        player_data["run_speed"] = static_cast<int>(std::lround(speed * (100.f / 0.7f)));
      }
      // nlohmann::json data = { {"zone", Zeal::Game::get_self()->ZoneId}, {"location",
      // Zeal::Game::get_self()->Position.toJson() }, {"heading", Zeal::Game::get_self()->Heading}, {"autoattack",
      // (bool)(*(BYTE*)0x7f6ffe)} };
      write(player_data.dump(), pipe_data_type::player);
    }
    last_output = GetTickCount64();
  }
}

std::string ArgsToString(const std::vector<std::string> &vec, const std::string &delimiter) {
  if (vec.size() <= 1) {
    return "";
  }

  std::string result = vec[1];
  for (size_t i = 2; i < vec.size(); ++i) {
    result += delimiter + vec[i];
  }
  return result;
}

struct PipeData {
  OVERLAPPED overlapped;
  HANDLE pipe;

  PipeData(HANDLE h) {
    pipe = h;
    ZeroMemory(&overlapped, sizeof(OVERLAPPED));
    // overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
  }
};

void CALLBACK WriteCompletion(DWORD dwErrorCode, DWORD dwNumberOfBytesTransfered, LPOVERLAPPED lpOverlapped) {
  PipeData *pData = reinterpret_cast<PipeData *>(lpOverlapped);
  delete pData;
}

bool IsValidHandle(HANDLE h) {
  return (h != INVALID_HANDLE_VALUE) && (GetFileType(h) != FILE_TYPE_UNKNOWN || GetLastError() == NO_ERROR);
}

bool WriteDataWithRetry(HANDLE h, const std::string &data, OVERLAPPED *pData,
                        LPOVERLAPPED_COMPLETION_ROUTINE WriteCompletion) {
  const int maxRetries = 3;
  int attempt = 0;
  if (IsValidHandle(h)) {
    // DWORD bytesAvailable;
    // DWORD totalBytes;
    // DWORD bytesLeftThisMessage;
    // if (PeekNamedPipe(h, NULL, 0, NULL, &bytesAvailable, &bytesLeftThisMessage)) {
    //	std::cout << "Bytes available in pipe: " << bytesAvailable << std::endl;
    //	while (bytesAvailable > 1024*16) {
    //		PeekNamedPipe(h, NULL, 0, NULL, &bytesAvailable, &bytesLeftThisMessage);
    //		Sleep(1); // Slow down if pipe is too full
    //	}
    // }
    while (attempt < maxRetries) {
      if (WriteFileEx(h, data.c_str(), static_cast<DWORD>(data.length()), pData, WriteCompletion)) {
        return true;
      } else {
        DWORD errorCode = GetLastError();
        char *errorMsg = nullptr;
        FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, errorCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                       reinterpret_cast<LPSTR>(&errorMsg), 0, nullptr);

        if (errorCode != 232)  // the pipe is being closed -- when closing the other end abruptly
        {
          if (errorMsg) {
            Zeal::Game::print_chat("WriteFileEx failed on attempt %i with error %u: %s", attempt + 1, errorCode,
                                   errorMsg);
            Zeal::Game::print_chat("Parameters [%i] [%s] [%i] [%i]", h, data.c_str(), data.length(), pData);
            LocalFree(errorMsg);  // Free the buffer allocated by FormatMessage
          } else {
            Zeal::Game::print_chat("WriteFileEx failed on attempt %i with error %u", attempt + 1, errorCode);
          }
        }

        Sleep(10);
        attempt++;
      }
    }
  }

  return false;
}

void NamedPipe::write(std::string data, pipe_data_type data_type) {
  // Never chat/log lines or custom (/pipe) text in the snapshot file.
  if (pipe_file.get() && data_type != pipe_data_type::log && data_type != pipe_data_type::custom)
    snapshot_record(data, data_type);
  pipe_data pd(data_type, data);
  write(pd.serialize().dump());
}

void NamedPipe::write(std::string data) {
  for (auto &h : pipe_handles) {
    PipeData *pData = new PipeData(h);

    if (h != INVALID_HANDLE_VALUE) {
      if (!WriteDataWithRetry(h, data, reinterpret_cast<LPOVERLAPPED>(pData), WriteCompletion)) {
        DisconnectNamedPipe(h);
        CloseHandle(h);
        h = INVALID_HANDLE_VALUE;
        delete pData;
      }
    }
  }
  pipe_handles.erase(
      std::remove_if(pipe_handles.begin(), pipe_handles.end(), [](HANDLE x) { return x == INVALID_HANDLE_VALUE; }),
      pipe_handles.end());
}

void NamedPipe::write(const char *format, ...) {
  va_list argptr;
  char buffer[512];
  va_start(argptr, format);
  vsnprintf(buffer, 511, format, argptr);
  va_end(argptr);
  write(std::string(buffer));
}

void NamedPipe::write_death(const Zeal::Packets::Death_Struct &death) {
  nlohmann::json death_data = nlohmann::json::object();
  death_data["spawn_id"] = death.spawn_id;
  const auto *ent = Zeal::Game::get_entity_by_id(static_cast<short>(death.spawn_id));
  if (ent) {
    death_data["name"] = std::string(Zeal::Game::trim_name(ent->Name));
    death_data["type"] = ent->Type;  // EntityTypes
    death_data["level"] = ent->Level;
  }
  // killer_id is 0 when the server reports no killer (e.g. a damage over time tick).
  death_data["killer_id"] = death.killer_id;
  const auto *killer = death.killer_id ? Zeal::Game::get_entity_by_id(static_cast<short>(death.killer_id)) : nullptr;
  if (killer) death_data["killer_name"] = std::string(Zeal::Game::trim_name(killer->Name));
  write(death_data.dump(), pipe_data_type::death);
}

// Sent for each spell action packet (type 231). The server sends one to the caster, the target and the
// clients near the target for every cast attempt, resists included, and a second one with the success flag
// only to the caster and the target. The chat log's spell landed messages carry no spawn ids, so this is what
// lets a consumer tell apart two spawns with the same name.
void NamedPipe::write_spell_action(const Zeal::Packets::Action_Struct &action) {
  const int mode = pipe_spells.get();
  if (mode <= 0) return;
  const auto *spell = Zeal::Game::get_spell_from_id(action.spell);
  if (!spell) return;
  if (mode == 1 && spell->SpellType != 0) return;  // Detrimental only.

  nlohmann::json spell_data = nlohmann::json::object();
  spell_data["spell_id"] = action.spell;
  spell_data["source_id"] = action.source;
  spell_data["target_id"] = action.target;
  spell_data["success"] = action.buff_unknown == 0x04;
  const auto *source = Zeal::Game::get_entity_by_id(static_cast<short>(action.source));
  if (source) spell_data["source_name"] = std::string(Zeal::Game::trim_name(source->Name));
  const auto *target = Zeal::Game::get_entity_by_id(static_cast<short>(action.target));
  if (target) spell_data["target_name"] = std::string(Zeal::Game::trim_name(target->Name));
  write(spell_data.dump(), pipe_data_type::spell);
}

void NamedPipe::update_pipe_spells(const std::string &mode) {
  static const char *names[] = {"off", "detrimental", "all"};
  bool changed = true;
  if (mode == "off")
    pipe_spells.set(0);
  else if (mode == "detrimental")
    pipe_spells.set(1);
  else if (mode == "all")
    pipe_spells.set(2);
  else {
    changed = false;
    if (!mode.empty()) Zeal::Game::print_chat("usage: /pipespells [all | detrimental | off]");
  }
  const int value = pipe_spells.get();
  const char *name = (value >= 0 && value <= 2) ? names[value] : "off";
  Zeal::Game::print_chat("pipe spells %s %s", changed ? "is now" : "is", name);
}

// Sent when an item display window is filled (an item link was clicked, or an item was inspected
// from an inventory, bank, loot or merchant slot).
void NamedPipe::write_item(int item_id, const std::string &name) {
  if (!is_active()) return;
  nlohmann::json item_data = {{"item_id", item_id}, {"name", name}};
  write(item_data.dump(), pipe_data_type::item);
}

void NamedPipe::write_consider(const Zeal::Packets::Consider_Struct &consider) {
  const auto *ent = Zeal::Game::get_entity_by_id(static_cast<short>(consider.targetid));
  if (!ent || ent->Type != Zeal::GameEnums::EntityTypes::NPC) return;  // Players always con as ally.

  // The server swaps the four worst standings before sending (apprehensive and scowls, dubious and
  // threatening), so the client's order is 6 scowls, 7 threatening, 8 dubious, 9 apprehensive.
  // Undo that so that faction runs from 1 (ally) to 9 (scowls) and a higher number is always worse.
  int faction = static_cast<int>(consider.faction);
  if (faction >= 6 && faction <= 9) faction = 15 - faction;

  nlohmann::json consider_data = nlohmann::json::object();
  consider_data["spawn_id"] = consider.targetid;
  consider_data["name"] = std::string(Zeal::Game::trim_name(ent->Name));
  consider_data["faction"] = faction;
  write(consider_data.dump(), pipe_data_type::consider);
}

// With /pipecasts on, sent when another spawn begins casting. It carries only what the client's own
// "<name> begins to cast a spell." message shows: who is casting. The spell and cast time in the
// packet are deliberately not sent.
void NamedPipe::write_cast(const Zeal::Packets::BeginCast_Struct &cast) {
  const auto *self = Zeal::Game::get_self();
  if (self && cast.caster_id == self->SpawnId) return;  // Own casts are already in the chat log.
  auto *ent = Zeal::Game::get_entity_by_id(static_cast<short>(cast.caster_id));
  if (!ent) return;  // Only spawns the client knows (and can name).
  // Knowing a spawn is not showing it: the client keeps invisible and untargetable spawns too. Use the
  // client's own visibility test (CDisplay::IsInvisible plus the actor's invisible flag) so an unseen
  // caster is never named.
  if (!Zeal::Game::is_targetable(ent)) return;

  nlohmann::json cast_data = nlohmann::json::object();
  cast_data["caster_id"] = cast.caster_id;
  cast_data["caster_name"] = std::string(Zeal::Game::trim_name(ent->Name));
  cast_data["caster_type"] = ent->Type;  // EntityTypes
  write(cast_data.dump(), pipe_data_type::cast);
}

bool NamedPipe::parse_pipecasts_command(const std::vector<std::string> &args) {
  if (args.size() > 1) {
    if (args[1] == "on") {
      pipe_casts.set(true);
    } else if (args[1] == "off") {
      pipe_casts.set(false);
    }
  } else {
    pipe_casts.set(!pipe_casts.get());
  }
  Zeal::Game::print_chat("pipe casts is now %s", pipe_casts.get() ? "on" : "off");
  return true;
}

// With /pipeconsider on, considers each new NPC target so that its faction standing reaches the pipe
// without the player having to /consider it. The reply is kept out of chat (see handle_consider).
// At most one automatic consider per spawn is in flight: re-targeting a spawn whose reply is still
// pending (quick A, B, A switching, or the target briefly reading as none) doesn't send another.
void NamedPipe::auto_consider() {
  bool enabled = pipe_consider.get() && is_active() && Zeal::Game::is_in_game();
  auto *target = enabled ? Zeal::Game::get_target() : nullptr;
  int target_id = target ? target->SpawnId : 0;
  if (target_id == last_target_id) return;
  last_target_id = target_id;
  if (!target || target == Zeal::Game::get_self() || target->Type != Zeal::GameEnums::EntityTypes::NPC) return;

  ULONGLONG now = GetTickCount64();
  std::erase_if(auto_considers, [now](const auto &request) { return now - request.second > kAutoConsiderTimeoutMs; });
  if (auto_considers.count(target_id)) return;  // Still waiting on the reply to the last one.
  auto_considers[target_id] = now;
  Zeal::Game::do_consider(target, " ");
}

// With /pipeaa on, sends the player's own trained AA ranks (as shown in the AA window) at most once every
// kAAIntervalMs, and only when they changed or a pipe client connected since the last check.
void NamedPipe::write_aa() {
  if (!pipe_aa.get()) return;
  if (!is_active()) {
    last_aa_clients = 0;
    return;
  }
  ULONGLONG now = GetTickCount64();
  if (now - last_aa_check < kAAIntervalMs) return;
  last_aa_check = now;

  auto *char_info = Zeal::Game::get_char_info();
  auto *self = Zeal::Game::get_self();
  if (!Zeal::Game::is_in_game() || !char_info || !self) return;

  // Name is unverified: it assumes AltAdvManager::abilities[] shares GetAbility()'s index (both cover 0-226). To
  // confirm in game: id 94 should read "Jam Fest" and id 192 "Ayonae's Tutelage" (see item_display.cpp).
  const auto *alt_adv_mgr = Zeal::GameStructures::AltAdvManager::get_manager();
  nlohmann::json aa_array = nlohmann::json::array();
  for (int aa_id = 1; aa_id <= 226; ++aa_id) {  // GetAbility()'s valid range.
    int rank = char_info->GetAbility(aa_id);
    if (rank <= 0) continue;
    nlohmann::json aa = {{"id", aa_id}, {"rank", rank}};
    const auto *ability = alt_adv_mgr ? alt_adv_mgr->abilities[aa_id] : nullptr;
    if (ability && ability->LabelId != 0xffffffff) {
      const char *label = Zeal::Game::get_string(ability->LabelId);
      if (label && label[0]) aa["name"] = label;
    }
    aa_array.push_back(aa);
  }

  std::string data = aa_array.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  // Messages are tagged with the character's name, so a different character resends even an identical list.
  if (data == last_aa_data && self->Name == last_aa_character && pipe_handles.size() <= last_aa_clients) {
    last_aa_clients = pipe_handles.size();
    return;
  }
  last_aa_clients = pipe_handles.size();
  last_aa_data = data;
  last_aa_character = self->Name;
  write(data, pipe_data_type::aa);
}

bool NamedPipe::parse_pipeaa_command(const std::vector<std::string> &args) {
  if (args.size() > 1 && args[1] == "on")
    pipe_aa.set(true);
  else if (args.size() > 1 && args[1] == "off")
    pipe_aa.set(false);
  else if (args.size() <= 1)
    pipe_aa.set(!pipe_aa.get());
  if (!pipe_aa.get()) last_aa_data.clear();  // Turning it back on sends the ranks again.
  Zeal::Game::print_chat("pipe aa is now %s", pipe_aa.get() ? "on" : "off");
  return true;
}

// Returns true when the reply answers a consider sent by auto_consider(), in which case the client does
// not process it, so the consider message isn't printed to chat. Replies to the player's own considers
// are left alone. Replies carry nothing that says who asked, so a manual consider racing an automatic
// one may swap which of the two (identical) replies is kept out of chat, but exactly one still prints.
bool NamedPipe::handle_consider(const Zeal::Packets::Consider_Struct &consider) {
  if (is_active()) write_consider(consider);
  auto request = auto_considers.find(consider.targetid);
  if (request == auto_considers.end()) return false;
  bool ours = GetTickCount64() - request->second <= kAutoConsiderTimeoutMs;
  auto_considers.erase(request);
  return ours;
}

// Own melee swings and hits on us (/pipemelee). The damage packet carries no hand, so the server's animation packet that
// precedes each swing is remembered: off hand swings always use animation 6 (dual wield) and main hand swings
// use 1 kick, 2 piercing, 3 2H slash, 4 2H weapon, 5 1H weapon, 8 hand to hand, 11 round kick.
// Note: with "my misses" hidden in the player's chat filters the server sends no miss packets at all
// (server attack.cpp), so misses are then absent from the pipe; nothing can be done about that client side.
void NamedPipe::note_animation(const Zeal::Packets::Animation_Struct &anim) {
  const auto *self = Zeal::Game::get_self();
  if (!self || anim.spawnid != self->SpawnId) return;
  switch (anim.action) {
    case 1: case 2: case 3: case 4: case 5: case 6: case 8: case 11:
      last_anim_tick = GetTickCount64();
      last_anim_action = anim.action;
      break;
    default:
      break;
  }
}

// Skills that are special attacks rather than a swing of a weapon in a hand, by name; null for anything else.
static const char *special_attack_name(int skill) {
  using namespace Zeal::GameEnums;
  switch (skill) {
    case SkillKick: return "kick";
    case SkillRoundKick: return "round_kick";
    case SkillFlyingKick: return "flying_kick";
    case SkillEagleStrike: return "eagle_strike";
    case SkillTigerClaw: return "tiger_claw";
    case SkillDragonPunch: return "dragon_punch";  // Also the Iksar tail rake.
    case SkillBackstab: return "backstab";
    case SkillBash: return "bash";
    default: return nullptr;
  }
}

static bool is_two_handed(const Zeal::GameStructures::GAMEITEMINFO *item) {
  if (!item || item->Type != 0) return false;
  return item->Common.Skill == Zeal::GameEnums::ItemTypes::ItemType2HSlash ||
         item->Common.Skill == Zeal::GameEnums::ItemTypes::ItemType2HBlunt ||
         item->Common.Skill == Zeal::GameEnums::ItemTypes::ItemType2HPiercing;
}

void NamedPipe::write_melee(const Zeal::Packets::Damage_Struct &dmg) {
  const auto *self = Zeal::Game::get_self();
  if (!self) return;
  // Outgoing: we swing (source is us, which also excludes pets). Incoming: something hits or misses us.
  // The server sends the same damage packet to the target, so both directions arrive as this one packet.
  const bool outgoing = dmg.source == self->SpawnId;
  const bool incoming = !outgoing && dmg.target == self->SpawnId;
  if (!outgoing && !incoming) return;
  if (dmg.spellid >= 0 || dmg.type == 231) return;      // Spell, proc or DoT damage (-1 means no spell).

  const char *result = "hit";
  if (dmg.damage <= 0) {
    switch (dmg.damage) {
      case 0: result = "miss"; break;
      case -1: result = "block"; break;
      case -2: result = "parry"; break;
      case -3: result = "riposte"; break;
      case -4: result = "dodge"; break;
      case -5: result = "invulnerable"; break;
      default: return;  // Unknown code.
    }
  }

  const ULONGLONG now = GetTickCount64();
  // A special attack is labelled by its skill and has no hand. Its own animation (a kick's, a backstab's) is consumed
  // here so it can't be mistaken for the next swing's.
  const char *special = outgoing ? special_attack_name(dmg.type) : nullptr;
  if (special) last_anim_tick = 0;
  // A special that follows our own press of that skill is the pressed one; any other (a Technique of Master Wu extra,
  // a riposte kick) was triggered by the server. The pressed attack's packet arrives before any extra it triggers.
  bool pressed = false;
  if (special && dmg.type >= 0 && dmg.type < kPressSkills) {
    pressed = press_tick[dmg.type] && now - press_tick[dmg.type] <= kPressMatchMs;
    press_tick[dmg.type] = 0;
  }
  // The hand is only known for our own swings (the animation we remember is ours). It is never inferred from the
  // damage type: with no animation it falls back to the weapon setup, else stays unknown.
  const bool anim_match = outgoing && !special && last_anim_tick && now - last_anim_tick <= 100;
  const char *hand = "unknown";
  const char *hand_src = "unknown";
  if (special) {
    hand = "none";
    hand_src = "skill";
  } else if (anim_match) {
    hand = last_anim_action == 6 ? "secondary" : "primary";
    hand_src = "animation";
  } else if (outgoing) {
    const auto *char_info = Zeal::Game::get_char_info();
    if (char_info && (!char_info->Inventory.Secondary || is_two_handed(char_info->Inventory.Primary))) {
      hand = "primary";
      hand_src = "weapon";
    }
  }

  nlohmann::json melee = nlohmann::json::object();
  melee["event"] = "damage";
  melee["source_id"] = dmg.source;
  melee["target_id"] = dmg.target;
  const auto *target = Zeal::Game::get_entity_by_id(static_cast<short>(dmg.target));
  if (target) melee["target"] = std::string(Zeal::Game::trim_name(target->Name));
  const auto *source = Zeal::Game::get_entity_by_id(static_cast<short>(dmg.source));
  if (source) melee["source"] = std::string(Zeal::Game::trim_name(source->Name));
  melee["direction"] = outgoing ? "out" : "in";
  melee["skill_type"] = dmg.type;
  melee["damage"] = dmg.damage > 0 ? dmg.damage : 0;
  melee["result"] = result;
  melee["miss"] = dmg.damage <= 0;
  melee["hand"] = hand;
  melee["hand_src"] = hand_src;
  melee["special"] = special ? nlohmann::json(special) : nlohmann::json(nullptr);
  melee["pressed"] = special ? nlohmann::json(pressed) : nlohmann::json(nullptr);
  // The weapon in the swinging hand (null for an unknown hand, a special attack, hand to hand or incoming).
  const auto *weapon_char = Zeal::Game::get_char_info();
  const Zeal::GameStructures::GAMEITEMINFO *weapon = nullptr;
  if (weapon_char && outgoing && !strcmp(hand, "primary")) weapon = weapon_char->Inventory.Primary;
  if (weapon_char && outgoing && !strcmp(hand, "secondary")) weapon = weapon_char->Inventory.Secondary;
  if (weapon && weapon->Type == 0) {
    melee["weapon_id"] = weapon->ID;
    melee["weapon_dmg"] = weapon->Common.Damage;
    melee["weapon_delay"] = weapon->Common.AttackDelay;
  } else {
    melee["weapon_id"] = nullptr;
    melee["weapon_dmg"] = nullptr;
    melee["weapon_delay"] = nullptr;
  }
  melee["t"] = now;
  if (anim_match) {
    melee["anim"] = last_anim_action;
  } else {
    melee["anim"] = nullptr;
  }
  if (outgoing) last_anim_tick = 0;  // One animation covers one swing.
  write(melee.dump(), pipe_data_type::melee);
}

// ---- /pipefile snapshot ------------------------------------------------------------------------------
// Browsers can't open a named pipe, but they can read a folder the player picks. While /pipefile is on, the
// messages the pipe already carries are mirrored into Logs/zeal_live_<name>.json: the latest of each state type
// and a ring of recent events. Nothing here is built or written while the setting is off.

static long long unix_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// Zeal/EQ character names are letters only, but keep the file name safe whatever the memory holds.
static std::string snapshot_file_name(const char *character) {
  std::string name;
  for (const char *p = character; *p && name.size() < 64; ++p)
    name += (std::isalnum(static_cast<unsigned char>(*p)) || *p == '_') ? *p : '_';
  return (Zeal::Game::get_game_path() / "Logs" / ("zeal_live_" + name + ".json")).string();
}

void NamedPipe::set_pipe_file(bool enable) {
  if (enable == pipe_file.get()) return;
  pipe_file.set(enable);
  if (!enable) snapshot_remove_file();  // So a page can tell the feed is gone.
  snapshot_retry_after = 0;
  snapshot_announced = false;
  snapshot_no_logs_announced = false;
}

void NamedPipe::snapshot_close() {
  if (snapshot_handle != INVALID_HANDLE_VALUE) CloseHandle(snapshot_handle);
  snapshot_handle = INVALID_HANDLE_VALUE;
}

// Once per turn-on: what it costs, and a warning when the EverQuest drive is a spinning disk (constant writes there
// cause stutter). The drive check needs no admin rights: the volume is opened with no access, only to ask about it.
void NamedPipe::snapshot_announce(const std::string &path, size_t bytes) {
  snapshot_announced = true;
  const double per_hour = 3600000.0 / (pipe_file_fast.get() ? 250.0 : 1000.0);
  const double mb = bytes * per_hour / 1000000.0;
  Zeal::Game::print_chat("Pipe file on: Logs/%s, about %.0f MB an hour at most, kept in memory where Windows allows.",
                         std::filesystem::path(path).filename().string().c_str(), mb < 1.0 ? 1.0 : mb);
  char full[MAX_PATH] = {};
  bool known = false, spinning = false;
  if (GetFullPathNameA(path.c_str(), MAX_PATH, full, nullptr) && full[1] == ':') {
    const std::string volume = std::string("\\\\.\\") + full[0] + ":";
    HANDLE vol = CreateFileA(volume.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (vol != INVALID_HANDLE_VALUE) {
      STORAGE_PROPERTY_QUERY query = {StorageDeviceSeekPenaltyProperty, PropertyStandardQuery};
      DEVICE_SEEK_PENALTY_DESCRIPTOR seek = {};
      DWORD got = 0;
      known = DeviceIoControl(vol, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &seek, sizeof(seek), &got,
                              nullptr) && got >= sizeof(seek);
      spinning = known && seek.IncursSeekPenalty;
      CloseHandle(vol);
    }
  }
  if (spinning)
    Zeal::Game::print_chat("This is a hard disk drive: constant writes can cause stutter. Mimic's local bridge needs no file.");
  else if (!known)
    Zeal::Game::print_chat("Drive type unknown: on a hard disk drive constant writes can cause stutter.");
}

// Keeps the newest message of each state type and a bounded ring of events (log and custom never get here).
void NamedPipe::snapshot_record(const std::string &data, pipe_data_type data_type) {
  try {
    nlohmann::json parsed = nlohmann::json::parse(data, nullptr, false);
    if (parsed.is_discarded()) parsed = data;  // Not json: keep the text so the file stays one valid document.
    switch (data_type) {
      case pipe_data_type::player:
      case pipe_data_type::raid:
      case pipe_data_type::group:
      case pipe_data_type::label:
      case pipe_data_type::gauge:
        snapshot_state[data_type] = std::move(parsed);
        break;
      case pipe_data_type::melee:  // Types 11, 12 and 13 are events, never latest-state.
      case pipe_data_type::cast:
      case pipe_data_type::aa:
      default:
        snapshot_events.push_back({static_cast<int>(data_type), unix_ms(), std::move(parsed)});
        while (snapshot_events.size() > kSnapshotMaxEvents) snapshot_events.pop_front();
        break;
    }
    snapshot_dirty = true;
  } catch (...) {
  }
}

void NamedPipe::snapshot_clear(pipe_data_type data_type) {
  if (snapshot_state.erase(data_type)) snapshot_dirty = true;
}

void NamedPipe::snapshot_remove_file() {
  try {
    std::string path = snapshot_path;
    if (path.empty()) {  // Nothing written yet this session: still remove a leftover from an earlier one.
      const auto *self = Zeal::Game::is_in_game() ? Zeal::Game::get_self() : nullptr;
      if (self) path = snapshot_file_name(self->Name);
    }
    snapshot_close();
    if (!path.empty()) {
      DeleteFileA(path.c_str());
      DeleteFileA((path + ".tmp").c_str());
    }
  } catch (...) {
  }
  snapshot_path.clear();
  snapshot_state.clear();
  snapshot_events.clear();
  snapshot_dirty = false;
}

void NamedPipe::snapshot_write() {
  if (!pipe_file.get() || !snapshot_dirty) return;  // The only cost while the feature is off.
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG interval = pipe_file_fast.get() ? 250 : 1000;
  if (now - snapshot_last_write < interval || now < snapshot_retry_after) return;
  const auto *self = Zeal::Game::is_in_game() ? Zeal::Game::get_self() : nullptr;
  if (!self) return;

  try {
    const std::string path = snapshot_file_name(self->Name);
    if (!snapshot_path.empty() && path != snapshot_path) {
      // A different character logged in: drop the old file and the old character's data.
      snapshot_close();
      DeleteFileA(snapshot_path.c_str());
      snapshot_path.clear();
      snapshot_events.clear();
      snapshot_state.clear();
      snapshot_dirty = false;  // The next loop's messages are for the new character.
      return;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(std::filesystem::path(path).parent_path(), ec) || ec) {
      snapshot_retry_after = now + kSnapshotRetryMs;  // No Logs folder: create nothing, try again later.
      if (!snapshot_no_logs_announced) {
        snapshot_no_logs_announced = true;
        Zeal::Game::print_chat(
            "Pipe file: no Logs folder yet. Turn on /log once (or create the Logs folder) and it starts writing.");
      }
      return;
    }

    auto state_or_null = [this](pipe_data_type type) {
      auto it = snapshot_state.find(type);
      return it == snapshot_state.end() ? nlohmann::json(nullptr) : it->second;
    };
    nlohmann::json doc = nlohmann::json::object();
    doc["v"] = 1;
    doc["zeal"] = ZEAL_VERSION;
    doc["character"] = std::string(self->Name);
    doc["at"] = unix_ms();
    doc["seq"] = ++snapshot_seq;
    doc["player"] = state_or_null(pipe_data_type::player);
    doc["raid"] = state_or_null(pipe_data_type::raid);
    doc["group"] = state_or_null(pipe_data_type::group);
    doc["gauges"] = state_or_null(pipe_data_type::gauge);
    doc["labels"] = state_or_null(pipe_data_type::label);
    nlohmann::json events = nlohmann::json::array();
    for (const auto &e : snapshot_events) events.push_back({{"type", e.type}, {"at", e.at}, {"data", e.data}});
    doc["events"] = std::move(events);
    const std::string text = doc.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

    // Open once and overwrite in place. No flush: the temporary attribute asks Windows to keep the data in memory.
    // A reader can catch a half-written file; it just reads again (the page keys on "seq").
    if (snapshot_handle == INVALID_HANDLE_VALUE)
      snapshot_handle = CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    DWORD written = 0;
    const bool ok = snapshot_handle != INVALID_HANDLE_VALUE &&
                    SetFilePointer(snapshot_handle, 0, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                    WriteFile(snapshot_handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                    written == text.size() && SetEndOfFile(snapshot_handle);
    if (ok) {
      snapshot_path = path;
      snapshot_dirty = false;
      snapshot_last_write = now;
      if (!snapshot_announced) snapshot_announce(path, text.size());
    } else {
      snapshot_close();
      snapshot_retry_after = now + kSnapshotRetryMs;
    }
  } catch (...) {
    snapshot_retry_after = now + kSnapshotRetryMs;
  }
}

// Skill presses (/pipemelee). Using a skill sends the server a request, whether or not any chat message follows
// (feign death, a hide or sneak that fails, a taunt), so the outgoing request is the press and the moment a reuse
// timer starts. Opcodes as the client sends them.
namespace {
struct SkillPress {
  UINT opcode;
  int skill;
  const char *name;
};
constexpr UINT kCombatAbilityOpcode = 0x4160;  // Kick, bash, backstab, the monk specials, throwing.
const SkillPress kSkillPresses[] = {
    {0x40ac, Zeal::GameEnums::SkillFeignDeath, "feign_death"},
    {0x4186, Zeal::GameEnums::SkillHide, "hide"},
    {0x4185, Zeal::GameEnums::SkillSneak, "sneak"},
    {0x413b, Zeal::GameEnums::SkillTaunt, "taunt"},
    {0x419d, Zeal::GameEnums::SkillMend, "mend"},
    {0x40aa, Zeal::GameEnums::SkillDisarm, "disarm"},
    {0x419c, Zeal::GameEnums::SkillIntimidation, "instill_doubt"},
    {0x4125, Zeal::GameEnums::SkillBegging, "begging"},
    {0x40ad, Zeal::GameEnums::SkillPickPockets, "pick_pockets"},
    {0x4094, Zeal::GameEnums::SkillForage, "forage"},
    {0x4188, Zeal::GameEnums::SkillSenseTraps, "sense_traps"},
    {0x41f3, Zeal::GameEnums::SkillDisarmTraps, "disarm_traps"},
    {0x4093, Zeal::GameEnums::SkillBindWound, "bind_wound"},
    {0x418f, Zeal::GameEnums::SkillFishing, "fishing"},
    {0x424b, -1, "shield"},      // Warrior /shield: not a skill. { uint16 target; }
    {0x41e6, -1, "discipline"},  // { uint8 disc_id; ... }; disc_id 0 is a "when can I use one" query.
};
}  // namespace

void NamedPipe::write_press(UINT opcode, const char *buffer, UINT len) {
  int skill = -1;
  const char *name = nullptr;
  int target_id = 0;
  int disc_id = 0;
  if (opcode == kCombatAbilityOpcode) {
    if (len < 12) return;  // { uint16 target; uint16 unknown; uint32 atk; uint32 skill; }
    target_id = *reinterpret_cast<const uint16_t *>(buffer);
    skill = static_cast<int>(*reinterpret_cast<const uint32_t *>(buffer + 8));
    name = special_attack_name(skill);
    if (!name && skill == Zeal::GameEnums::SkillThrowing) name = "throwing";
  } else {
    for (const auto &press : kSkillPresses) {
      if (press.opcode != opcode) continue;
      skill = press.skill;
      name = press.name;
      break;
    }
    if (!name) return;
    if ((opcode == 0x413b || opcode == 0x424b) && len >= 2)  // Taunt's and /shield's target.
      target_id = *reinterpret_cast<const uint16_t *>(buffer);
    if (opcode == 0x41e6) {
      if (len < 1) return;
      disc_id = static_cast<unsigned char>(buffer[0]);
      if (!disc_id) return;  // A query, not a use.
    }
  }
  const ULONGLONG now = GetTickCount64();
  if (skill >= 0 && skill < kPressSkills) press_tick[skill] = now;

  nlohmann::json press = nlohmann::json::object();
  press["event"] = "press";
  press["skill_type"] = skill >= 0 ? nlohmann::json(skill) : nlohmann::json(nullptr);
  press["skill"] = name ? nlohmann::json(name) : nlohmann::json(nullptr);
  if (disc_id) press["disc_id"] = disc_id;
  const auto *target = target_id ? Zeal::Game::get_entity_by_id(static_cast<short>(target_id)) : nullptr;
  press["target_id"] = target_id ? nlohmann::json(target_id) : nlohmann::json(nullptr);
  press["target"] = target ? nlohmann::json(std::string(Zeal::Game::trim_name(target->Name))) : nlohmann::json(nullptr);
  press["t"] = now;
  write(press.dump(), pipe_data_type::melee);
}

void NamedPipe::update_delay(unsigned new_delay) {
  pipe_delay.set(new_delay);
  Zeal::Game::print_chat("pipe delay is now set to %i", pipe_delay.get());
}

// Adds the handle to the thread protected transfer queue.
void NamedPipe::add_new_pipe_handle(const HANDLE &handle) {
  std::scoped_lock lock(pipe_handle_mutex);
  pipe_handle_queue.push_back(handle);
}

// Copies handles from thread protected queue to main thread vector.
void NamedPipe::update_pipe_handles() {
  std::scoped_lock lock(pipe_handle_mutex);
  for (auto &h : pipe_handle_queue) pipe_handles.push_back(h);
  pipe_handle_queue.clear();
}

bool NamedPipe::parse_pipemelee_command(const std::vector<std::string> &args) {
  if (args.size() > 1) {
    if (args[1] == "on") {
      pipe_melee.set(true);
    } else if (args[1] == "off") {
      pipe_melee.set(false);
    }
  } else {
    pipe_melee.set(!pipe_melee.get());
  }
  Zeal::Game::print_chat("pipe melee is now %s", pipe_melee.get() ? "on" : "off");
  return true;
}

bool NamedPipe::parse_pipeaway_command(const std::vector<std::string> &args) {
  if (args.size() > 1) {
    if (args[1] == "on") {
      pipe_away.set(true);
    } else if (args[1] == "off") {
      pipe_away.set(false);
    }
  } else {
    pipe_away.set(!pipe_away.get());
  }
  Zeal::Game::print_chat("pipe out-of-zone members is now %s", pipe_away.get() ? "on" : "off");
  return true;
}

NamedPipe::NamedPipe(ZealService *zeal) {
  zeal->tick->AddTickCallback([this]() { chat_msg(TICK_MESSAGE, 0); });
  zeal->chat_hook->add_print_chat_callback([this](const char *data, int color_index) { chat_msg(data, color_index); });
  zeal->callbacks->AddGeneric([this]() { main_loop(); });
  zeal->callbacks->AddGeneric([this]() { auto_considers.clear(); }, callback_type::EnterZone);
  // Camping to character select: remove the file so a page can tell the feed is gone (it comes back in game).
  zeal->callbacks->AddGeneric([this]() {
    if (pipe_file.get()) snapshot_remove_file();
  }, callback_type::CharacterSelect);
  zeal->item_displays->add_set_item_callback([this](const Zeal::GameStructures::GAMEITEMINFO *item) {
    write_item(item->ID, std::string(item->Name, strnlen(item->Name, sizeof(item->Name))));
  });
  zeal->commands_hook->Add("/pipedelay", {}, "delay between the pipe loop output in milliseconds",
                           [this](std::vector<std::string> &args) {
                             if (args.size() > 1) {
                               int del = 100;
                               Zeal::String::tryParse(args[1], &del);
                               update_delay(del);
                             } else {
                               Zeal::Game::print_chat("an argument is required for ms delay");
                             }
                             return true;  // return true to stop the game from processing any further on this command,
                                           // false if you want to just add features to an existing cmd
                           });
  zeal->commands_hook->Add("/pipeverbose", {}, "toggle verbose pipe output with additional fields",
                           [this](std::vector<std::string> &args) {
                             if (args.size() > 1) {
                               if (args[1] == "on") {
                                 pipe_verbose.set(true);
                               } else if (args[1] == "off") {
                                 pipe_verbose.set(false);
                               }
                             } else {
                               pipe_verbose.set(!pipe_verbose.get());
                             }
                             Zeal::Game::print_chat("pipe verbose is now %s", pipe_verbose.get() ? "on" : "off");
                             return true;
                           });
  zeal->commands_hook->Add("/pipefile", {}, "toggle writing Logs/zeal_live_<name>.json (pipe state snapshot, no chat)",
                           [this](std::vector<std::string> &args) {
                             const std::string arg = args.size() > 1 ? args[1] : "";
                             if (arg == "on" || arg == "fast") {
                               pipe_file_fast.set(arg == "fast");  // "on" goes back to once a second.
                               set_pipe_file(true);
                             } else if (arg == "off")
                               set_pipe_file(false);
                             else if (arg.empty())
                               set_pipe_file(!pipe_file.get());
                             Zeal::Game::print_chat("pipe file is %s%s",
                                                    pipe_file.get() ? (pipe_file_fast.get() ? "on, 4 a second" : "on, once a second") : "off",
                                                    !arg.empty() && arg != "on" && arg != "off" && arg != "fast"
                                                        ? " (usage: /pipefile [on | fast | off])"
                                                        : "");
                             return true;
                           });
  zeal->commands_hook->Add("/pipespells", {}, "sets which spell actions go over the pipe: all, detrimental or off",
                           [this](std::vector<std::string> &args) {
                             update_pipe_spells(args.size() > 1 ? args[1] : "");
                             return true;
                           });
  zeal->commands_hook->Add("/pipe", {}, "outputs text to a pipe", [this](std::vector<std::string> &args) {
    std::string full_str = ArgsToString(args, " ");
    Zeal::Game::DoPercentConvert(full_str);
    nlohmann::json data = {{"text", full_str}};
    write(data.dump(), pipe_data_type::custom);
    return true;  // return true to stop the game from processing any further on this command,
                  // false if you want to just add features to an existing cmd
  });
  // Death events. The server sends OP_Death to every client in the zone, but a "has been slain" chat
  // message only shows up for some of those deaths, so a log reader misses most kills in a large raid.
  // Handled before the client processes the packet so that the entities still carry their live names.
  zeal->callbacks->AddPacket(
      [this](UINT opcode, char *buffer, UINT len) {
        if (opcode == Zeal::Packets::DeathDamage && len >= sizeof(Zeal::Packets::Death_Struct) && is_active())
          write_death(*reinterpret_cast<Zeal::Packets::Death_Struct *>(buffer));
        // Spell actions, for tying a spell landed chat message to the spawn it landed on (type 231 is a spell).
        if (opcode == Zeal::Packets::Action && len >= sizeof(Zeal::Packets::Action_Struct) && is_active()) {
          const auto *action = reinterpret_cast<const Zeal::Packets::Action_Struct *>(buffer);
          if (action->type == 231) write_spell_action(*action);
        }
        // Melee swings and hits on us: the animation packet precedes the damage packet (see write_melee).
        if (pipe_melee.get() && is_active()) {
          if (opcode == Zeal::Packets::Animation && len >= sizeof(Zeal::Packets::Animation_Struct) &&
              reinterpret_cast<const Zeal::Packets::Animation_Struct *>(buffer)->unknown10 == 16256)
            note_animation(*reinterpret_cast<const Zeal::Packets::Animation_Struct *>(buffer));
          else if (opcode == Zeal::Packets::Damage && len >= sizeof(Zeal::Packets::Damage_Struct))
            write_melee(*reinterpret_cast<const Zeal::Packets::Damage_Struct *>(buffer));
        }
        return false;  // continue processing
      },
      callback_type::WorldMessage);
  // Skill presses: the requests we send the server (see write_press).
  zeal->callbacks->AddPacket(
      [this](UINT opcode, char *buffer, UINT len) {
        if (pipe_melee.get() && is_active()) write_press(opcode, buffer, len);
        return false;  // Never blocks the request.
      },
      callback_type::SendMessage_);
  zeal->commands_hook->Add("/pipeconsider", {}, "toggle considering each new NPC target for the pipe, without chat",
                           [this](std::vector<std::string> &args) {
                             if (args.size() > 1) {
                               if (args[1] == "on") {
                                 pipe_consider.set(true);
                               } else if (args[1] == "off") {
                                 pipe_consider.set(false);
                               }
                             } else {
                               pipe_consider.set(!pipe_consider.get());
                             }
                             Zeal::Game::print_chat("pipe consider is now %s", pipe_consider.get() ? "on" : "off");
                             return true;
                           });
  zeal->commands_hook->Add("/pipemelee", {}, "toggle pipe messages for your own melee hits and misses",
                           [this](std::vector<std::string> &args) { return parse_pipemelee_command(args); });
  zeal->commands_hook->Add("/pipecasts", {}, "toggle sending who began casting (never the spell) to the pipe",
                           [this](std::vector<std::string> &args) { return parse_pipecasts_command(args); });
  zeal->callbacks->AddPacket(
      [this](UINT opcode, char *buffer, UINT len) {
        if (!pipe_casts.get()) return false;  // Off by default: nothing else runs.
        if (opcode == Zeal::Packets::BeginCast && len >= sizeof(Zeal::Packets::BeginCast_Struct) && is_active())
          write_cast(*reinterpret_cast<Zeal::Packets::BeginCast_Struct *>(buffer));
        return false;  // continue processing
      },
      callback_type::WorldMessage);
  zeal->commands_hook->Add("/pipeaway", {}, "toggle listing out of zone raid and group members on the pipe",
                           [this](std::vector<std::string> &args) { return parse_pipeaway_command(args); });
  zeal->commands_hook->Add("/pipeaa", {}, "toggle sending your own AA ranks over the pipe",
                           [this](std::vector<std::string> &args) { return parse_pipeaa_command(args); });
  // Consider replies. The server only sends the faction standing in reply to a consider, and it reflects
  // the player's state at that moment (illusions, invisibility, faction buffs, being engaged).
  zeal->callbacks->AddPacket(
      [this](UINT opcode, char *buffer, UINT len) {
        if (opcode != Zeal::Packets::Consider || len < sizeof(Zeal::Packets::Consider_Struct)) return false;
        return handle_consider(*reinterpret_cast<Zeal::Packets::Consider_Struct *>(buffer));
      },
      callback_type::WorldMessage);
  // zeal->hooks->Add("logtextfile", 0x5240dc, log_hook, hook_type_detour); //receiving this via print chat so we can
  // get color indexes
  name += std::to_string(GetCurrentProcessId());
  pipe_thread = std::thread([this]() {
    while (!end_thread) {
      HANDLE pipe_handle = CreateNamedPipeA(name.c_str(), PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED,
                                            PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_READMODE_BYTE, PIPE_UNLIMITED_INSTANCES,
                                            32768, 32768, NMPWAIT_USE_DEFAULT_WAIT, NULL);
      if (pipe_handle != INVALID_HANDLE_VALUE) {
        OVERLAPPED overlapped;
        memset(&overlapped, 0, sizeof(overlapped));
        overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        if (overlapped.hEvent == NULL) {
          MessageBoxA(0, "Unable to create pipe event", "Pipe error", 0);
          CloseHandle(pipe_handle);
          end_thread = true;
          continue;
        }
        // Connect named pipe with overlapped I/O
        if (ConnectNamedPipe(pipe_handle, &overlapped)) {
          // Connection succeeded immediately
          add_new_pipe_handle(pipe_handle);
        } else {
          // Check if connection is pending
          DWORD error = GetLastError();
          if (error == ERROR_IO_PENDING) {
            // Wait for the connection with a timeout
            DWORD result = WaitForSingleObject(overlapped.hEvent, 500);
            if (result == WAIT_OBJECT_0) {
              // Connection completed successfully
              add_new_pipe_handle(pipe_handle);
            } else if (result == WAIT_TIMEOUT) {
              // Timeout occurred, cancel the pending operation
              CancelIo(pipe_handle);
              CloseHandle(pipe_handle);
            } else {
              // Handle error
              CloseHandle(pipe_handle);
            }
          } else if (error == ERROR_PIPE_CONNECTED) {
            // A client connected between CreateNamedPipe and ConnectNamedPipe.
            add_new_pipe_handle(pipe_handle);
          } else {
            MessageBoxA(0, "Unhandled error in named pipe", "Pipe error", 0);
            // Handle error
            CloseHandle(pipe_handle);
          }
        }

        // Cleanup
        CloseHandle(overlapped.hEvent);
      }
    }
  });
  pipe_thread.detach();
}

NamedPipe::~NamedPipe() {
  snapshot_close();  // Unloading: remove this session's file without asking the game anything.
  if (!snapshot_path.empty()) DeleteFileA(snapshot_path.c_str());
  end_thread = true;
  if (pipe_thread.joinable()) pipe_thread.join();

  update_pipe_handles();  // Just in case copy over queued handles for cleanup.
  for (auto &h : pipe_handles) {
    DisconnectNamedPipe(h);
    CloseHandle(h);
  }
}