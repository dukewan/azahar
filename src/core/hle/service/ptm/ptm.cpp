#include <algorithm>
#include <cstring>
// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/archives.h"
#include "common/common_paths.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/file_sys/archive_extsavedata.h"
#include "core/file_sys/errors.h"
#include "core/file_sys/file_backend.h"
#include "core/hle/applets/mii_selector.h"
#include "core/hle/kernel/shared_page.h"
#include "core/hle/service/mcu/mcu_rtc.h"
#include "core/hle/service/ptm/ptm.h"
#include "core/hle/service/ptm/ptm_gets.h"
#include "core/hle/service/ptm/ptm_play.h"
#include "core/hle/service/ptm/ptm_sets.h"
#include "core/hle/service/ptm/ptm_sysm.h"
#include "core/hle/service/ptm/ptm_u.h"
#include "input_common/main.h"

SERIALIZE_EXPORT_IMPL(Service::PTM::Module)
SERVICE_CONSTRUCT_DESERIALIZE_IMPL(Service::PTM::Module)

namespace Service::PTM {

/// Values for the default gamecoin.dat file
static const GameCoin default_game_coin = {0x4F00, 42, 0, 0, 0, 2014, 12, 29};

void Module::Interface::GetAdapterState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(ptm->battery_is_charging);

    LOG_DEBUG(Service_PTM, "(STUBBED) called");
}

void Module::Interface::GetShellState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(ptm->shell_open);
}

void Module::Interface::GetBatteryLevel(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(static_cast<u32>(ptm->charge_level));
}

void Module::Interface::GetBatteryChargeState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(ptm->battery_is_charging);
}

void Module::Interface::GetPedometerState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(ptm->pedometer_is_counting);

    LOG_DEBUG(Service_PTM, "(STUBBED) called");
}

void Module::Interface::GetStepHistory(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    u32 hours = rp.Pop<u32>();
    u64 start_time = rp.Pop<u64>();
    auto& buffer = rp.PopMappedBuffer();
    ASSERT_MSG(sizeof(u16) * hours == buffer.GetSize(),
               "Buffer for steps count has incorrect size");

    const u16_le steps_per_hour = Settings::values.steps_per_hour.GetValue();
    for (u32 i = 0; i < hours; ++i) {
        buffer.Write(&steps_per_hour, i * sizeof(u16), sizeof(u16));
    }

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 2);
    rb.Push(ResultSuccess);
    rb.PushMappedBuffer(buffer);

    LOG_WARNING(Service_PTM, "(STUBBED) called, from time(raw): 0x{:x}, for {} hours", start_time,
                hours);
}

void Module::Interface::GetTotalStepCount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push<u32>(0);

    LOG_WARNING(Service_PTM, "(STUBBED) called");
}

void Module::Interface::GetSoftwareClosedFlag(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(false);

    LOG_WARNING(Service_PTM, "(STUBBED) called");
}

void CheckNew3DS(IPC::RequestBuilder& rb) {
    const bool is_new_3ds = Settings::values.is_new_3ds.GetValue();

    rb.Push(ResultSuccess);
    rb.Push(is_new_3ds);

    LOG_DEBUG(Service_PTM, "called isNew3DS = 0x{:08x}", static_cast<u32>(is_new_3ds));
}

void Module::Interface::CheckNew3DS(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    Service::PTM::CheckNew3DS(rb);
}

void Module::Interface::SetInfoLEDPattern(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    auto pat = rp.PopRaw<MCU::InfoLedPattern>();

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);

    auto mcu_rtc = MCU::RTC::GetService(ptm->system);
    if (mcu_rtc) {
        mcu_rtc->UpdateInfoLEDPattern(pat);
        rb.Push(ResultSuccess);
    } else {
        rb.Push(ResultUnknown);
    }
}

void Module::Interface::SetInfoLEDPatternHeader(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    auto head = rp.PopRaw<MCU::InfoLedPattern::Header>();

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);

    auto mcu_rtc = MCU::RTC::GetService(ptm->system);
    if (mcu_rtc) {
        mcu_rtc->UpdateInfoLEDHeader(head);
        rb.Push(ResultSuccess);
    } else {
        rb.Push(ResultUnknown);
    }
}

void Module::Interface::GetInfoLEDStatus(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);

    auto mcu_rtc = MCU::RTC::GetService(ptm->system);
    if (mcu_rtc) {
        rb.Push(ResultSuccess);
        rb.Push(static_cast<u8>(mcu_rtc->GetInfoLEDStatusFinished()));
    } else {
        rb.Push(ResultUnknown);
        rb.Push(u8{});
    }
}

void Module::Interface::SetBatteryEmptyLEDPattern(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    u32 pattern = rp.Pop<u32>();

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);

    auto mcu_rtc = MCU::RTC::GetService(ptm->system);
    if (mcu_rtc) {
        mcu_rtc->UpdateInfoLEDEmptyBatteryPattern(pattern);
        rb.Push(ResultSuccess);
    } else {
        rb.Push(ResultUnknown);
    }
}

void Module::Interface::GetSystemTime(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    auto& share_page = ptm->system.Kernel().GetSharedPageHandler();
    const u64 console_time = share_page.GetSystemTimeSince2000();

    IPC::RequestBuilder rb = rp.MakeBuilder(3, 0);
    rb.Push(ResultSuccess);
    rb.Push(console_time);
}

static void WriteGameCoinData(GameCoin gamecoin_data) {
    const std::string& nand_directory = FileUtil::GetUserPath(FileUtil::UserPath::NANDDir);
    FileSys::ArchiveFactory_ExtSaveData extdata_archive_factory(nand_directory,
                                                                FileSys::ExtSaveDataType::Shared);

    FileSys::Path archive_path(ptm_shared_extdata_id);
    auto archive_result = extdata_archive_factory.Open(archive_path, 0);
    std::unique_ptr<FileSys::ArchiveBackend> archive;

    FileSys::Path gamecoin_path("/gamecoin.dat");
    // If the archive didn't exist, create the files inside
    if (archive_result.Code() == FileSys::ResultNotFormatted) {
        // Format the archive to create the directories
        extdata_archive_factory.FormatAsExtData(archive_path, FileSys::ArchiveFormatInfo(), 0, 0, 0,
                                                std::nullopt);
        // Open it again to get a valid archive now that the folder exists
        archive = extdata_archive_factory.Open(archive_path, 0).Unwrap();
        // Create the game coin file
        archive->CreateFile(gamecoin_path, sizeof(GameCoin));
    } else {
        ASSERT_MSG(archive_result.Succeeded(), "Could not open the PTM SharedExtSaveData archive!");
        archive = std::move(archive_result).Unwrap();
    }

    FileSys::Mode open_mode = {};
    open_mode.write_flag.Assign(1);
    // Open the file and write the default gamecoin information
    auto gamecoin_result = archive->OpenFile(gamecoin_path, open_mode);
    if (gamecoin_result.Succeeded()) {
        auto gamecoin = std::move(gamecoin_result).Unwrap();
        gamecoin->Write(0, sizeof(GameCoin), true, false,
                        reinterpret_cast<const u8*>(&gamecoin_data));
        gamecoin->Close();
    }
}

static GameCoin ReadGameCoinData() {
    const std::string& nand_directory = FileUtil::GetUserPath(FileUtil::UserPath::NANDDir);
    FileSys::ArchiveFactory_ExtSaveData extdata_archive_factory(nand_directory,
                                                                FileSys::ExtSaveDataType::Shared);

    FileSys::Path archive_path(ptm_shared_extdata_id);
    auto archive_result = extdata_archive_factory.Open(archive_path, 0);
    if (!archive_result.Succeeded()) {
        LOG_ERROR(Service_PTM, "Could not open the PTM SharedExtSaveData archive!");
        return default_game_coin;
    }

    FileSys::Path gamecoin_path("/gamecoin.dat");
    FileSys::Mode open_mode = {};
    open_mode.read_flag.Assign(1);

    auto gamecoin_result = (*archive_result)->OpenFile(gamecoin_path, open_mode);
    if (!gamecoin_result.Succeeded()) {
        LOG_ERROR(Service_PTM, "Could not open the game coin data file!");
        return default_game_coin;
    }

    auto gamecoin = std::move(gamecoin_result).Unwrap();
    GameCoin gamecoin_data;
    gamecoin->Read(0, sizeof(GameCoin), reinterpret_cast<u8*>(&gamecoin_data));
    gamecoin->Close();
    return gamecoin_data;
}

// 游典: the console's Mii database (CFL_DB.dat in the shared extdata 0xF000000B) with a personal Mii.
// On a 3DS one is made in Mii Maker before any game; here there was none, and a game that wants the
// player's own Mii stopped on 「没有找到 Mii … 请按下 HOME 键返回」 (Super Mario Maker for 3DS) — the
// Azahar app's own users meet it too. The standard Mii Azahar's Mii selector already returns goes in
// the first slot (the personal Mii's), favourited as a personal Mii always is, the file's CRC16
// (XMODEM: poly 0x1021, init 0) of its first 0xC81E bytes at 0xC81E made again. A database with a
// personal Mii already is left alone; a missing one is made as a game would make it, empty but for that.
static void EnsurePersonalMii() {
    constexpr std::size_t file_size = 0x4BD20;
    constexpr std::size_t crc_at = 0xC81E;
    constexpr std::size_t slot0 = 0x8;
    const std::string& nand_directory = FileUtil::GetUserPath(FileUtil::UserPath::NANDDir);
    FileSys::ArchiveFactory_ExtSaveData factory(nand_directory, FileSys::ExtSaveDataType::Shared);
    auto archive_result = factory.Open(FileSys::Path(ptm_shared_extdata_id), 0);
    if (!archive_result.Succeeded()) {
        return;
    }
    auto archive = std::move(archive_result).Unwrap();
    const FileSys::Path path("/CFL_DB.dat");

    std::vector<u8> db(file_size, 0);
    bool exists = false;
    {
        FileSys::Mode read_mode{};
        read_mode.read_flag.Assign(1);
        auto file_result = archive->OpenFile(path, read_mode);
        if (file_result.Succeeded()) {
            auto file = std::move(file_result).Unwrap();
            if (file->GetSize() != file_size) {
                return; // not one this knows
            }
            file->Read(0, file_size, db.data());
            file->Close();
            exists = true;
        }
    }
    if (exists) {
        if (std::memcmp(db.data(), "CFOG", 4) != 0) {
            return;
        }
        if (std::any_of(db.begin() + slot0, db.begin() + slot0 + sizeof(Mii::MiiData),
                        [](u8 b) { return b != 0; })) {
            return; // a personal Mii already
        }
    } else {
        // As CFL makes it empty: the Mii table, the hidden Miis' list (3000 empty nodes), CFRA.
        const u8 cfog[] = {'C', 'F', 'O', 'G', 0x00, 0x01, 0x00, 0x00};
        std::memcpy(db.data(), cfog, sizeof(cfog));
        const u8 cfhe[] = {'C', 'F', 'H', 'E', 0xFF, 0xFF, 0xFF, 0xFF};
        std::memcpy(db.data() + 0x23F8, cfhe, sizeof(cfhe));
        for (std::size_t i = 0; i < 3000; ++i) {
            const std::size_t node = 0x2400 + i * 0xE;
            db[node + 10] = 0xFF;
            db[node + 11] = 0x7F;
            db[node + 12] = 0xFF;
            db[node + 13] = 0x7F;
        }
        const u8 cfra[] = {'C', 'F', 'R', 'A'};
        std::memcpy(db.data() + 0xC820, cfra, sizeof(cfra));
        db[0xE4BE] = 'O';
        db[0xE4BF] = 'S';
        if (archive->CreateFile(path, file_size).IsError()) {
            return;
        }
    }

    Mii::MiiData mii = HLE::Applets::MiiSelector::GetStandardMiiResult().selected_mii_data;
    mii.mii_pos.raw = 0x00; // page 0, slot 0
    mii.mii_details.favorite.Assign(1);
    mii.mii_name = {u'P', u'l', u'a', u'y', u'e', u'r', 0, 0, 0, 0};
    std::memcpy(db.data() + slot0, &mii, sizeof(mii));

    u16 crc = 0;
    for (std::size_t i = 0; i < crc_at; ++i) {
        crc ^= static_cast<u16>(db[i]) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000) ? static_cast<u16>((crc << 1) ^ 0x1021) : static_cast<u16>(crc << 1);
        }
    }
    db[crc_at] = static_cast<u8>(crc >> 8);
    db[crc_at + 1] = static_cast<u8>(crc & 0xFF);

    FileSys::Mode write_mode{};
    write_mode.write_flag.Assign(1);
    auto out_result = archive->OpenFile(path, write_mode);
    if (!out_result.Succeeded()) {
        return;
    }
    auto out = std::move(out_result).Unwrap();
    out->Write(0, file_size, true, false, db.data());
    out->Close();
    LOG_WARNING(Service_PTM, "Mii database: a personal Mii put in ({})", exists ? "it had none" : "made");
}

Module::Module(Core::System& system_) : system(system_) {
    // Open the SharedExtSaveData archive 0xF000000B and create the gamecoin.dat file if it
    // doesn't exist
    const std::string& nand_directory = FileUtil::GetUserPath(FileUtil::UserPath::NANDDir);
    FileSys::ArchiveFactory_ExtSaveData extdata_archive_factory(
        nand_directory, FileSys::ExtSaveDataType::Shared);
    const FileSys::Path archive_path(ptm_shared_extdata_id);
    const auto archive_result = extdata_archive_factory.Open(archive_path, 0);
    // If the archive didn't exist, write the default game coin file
    if (archive_result.Code() == FileSys::ResultNotFormatted) {
        WriteGameCoinData(default_game_coin);
    }
    EnsurePersonalMii();

    constexpr u64 update_nanoseconds =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::seconds(1)).count();

    update_shared_page_event = system.CoreTiming().RegisterEvent(
        "PTM::UpdateSharedPage",
        [this, update_nanoseconds](std::uintptr_t user_data, s64 cycles_late) {
            UpdateSharedPage();

            system.CoreTiming().ScheduleEvent(nsToCycles(update_nanoseconds) - cycles_late,
                                              update_shared_page_event);
        });
    system.CoreTiming().ScheduleEvent(0, update_shared_page_event);
}

Module::Module(Core::System& system_, Service::DeserializeTag) : system(system_) {
    constexpr u64 update_nanoseconds =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::seconds(1)).count();

    update_shared_page_event = system.CoreTiming().RegisterEvent(
        "PTM::UpdateSharedPage",
        [this, update_nanoseconds](std::uintptr_t user_data, s64 cycles_late) {
            UpdateSharedPage();

            system.CoreTiming().ScheduleEvent(nsToCycles(update_nanoseconds) - cycles_late,
                                              update_shared_page_event);
        });
}

template <class Archive>
void Module::serialize(Archive& ar, const unsigned int) {
    DEBUG_SERIALIZATION_POINT;
    ar & shell_open;
    ar & battery_charger_connected;
    ar & battery_is_charging;
    ar & charge_level;
    ar & pedometer_is_counting;
}
SERIALIZE_IMPL(Module)

u16 Module::GetPlayCoins() {
    return ReadGameCoinData().total_coins;
}

void Module::SetPlayCoins(u16 play_coins) {
    GameCoin game_coin = ReadGameCoinData();
    game_coin.total_coins = play_coins;
    // TODO: This may introduce potential race condition if the game is reading the
    // game coin data at the same time
    WriteGameCoinData(game_coin);
}

void Module::UpdateSharedPage() {
    switch (Settings::values.battery_state_source.GetValue()) {
    case Settings::BatteryLevelSource::System:
        // NOTE: The 3DS battery levels are not linear:
        // 1: 5~1%, 2: 10~6%, 3: 30~11%, 4: 60~31%, 5: 100~61%
        // However, this is not practical for modern devices,
        // so we deliberately use a linear mapping here.
        charge_level =
            static_cast<ChargeLevels>(InputCommon::GetSystemBatteryState().percentage * 4 + 1);
        break;
    case Settings::BatteryLevelSource::Fixed:
        charge_level = static_cast<ChargeLevels>(
            std::min<u8>(Settings::values.battery_level.GetValue() + 1, 5));
        break;
    }

    switch (Settings::values.battery_state_source.GetValue()) {
    case Settings::BatteryLevelSource::System:
        battery_is_charging = InputCommon::GetSystemBatteryState().charging;
        break;
    case Settings::BatteryLevelSource::Fixed:
        battery_is_charging = Settings::values.battery_charging.GetValue();
        break;
    }
    // Charging and charger connected is in sync for now.
    // TODO(PabloMK7): Determine when they may differ.
    battery_charger_connected = battery_is_charging;

    SharedPage::BatteryState battery_state{};
    battery_state.is_adapter_connected.Assign(battery_charger_connected);
    battery_state.is_charging.Assign(battery_is_charging);
    battery_state.charge_level.Assign(static_cast<u8>(charge_level));
    system.Kernel().GetSharedPageHandler().SetBatteryState(battery_state);
}

Module::Interface::Interface(std::shared_ptr<Module> ptm, const char* name, u32 max_session)
    : ServiceFramework(name, max_session), ptm(std::move(ptm)) {}

void InstallInterfaces(Core::System& system) {
    auto& service_manager = system.ServiceManager();
    auto ptm = std::make_shared<Module>(system);
    std::make_shared<PTM_Gets>(ptm)->InstallAsService(service_manager);
    std::make_shared<PTM_Play>(ptm)->InstallAsService(service_manager);
    std::make_shared<PTM_Sets>(ptm)->InstallAsService(service_manager);
    std::make_shared<PTM_S>(ptm)->InstallAsService(service_manager);
    std::make_shared<PTM_Sysm>(ptm)->InstallAsService(service_manager);
    std::make_shared<PTM_U>(ptm)->InstallAsService(service_manager);
}

} // namespace Service::PTM
