#pragma once

#include "core/ble/ble_types.h"
#include "devices/canon_ble/protocol.h"

namespace canon_ble {

inline bool matchesAdvertisement(
    const studio::ble::Advertisement& advertisement) {
  return studio::ble::advertisesService(advertisement,
                                        kHandshakeServiceUuid) ||
         studio::ble::manufacturerCompanyId(advertisement) == 0x01A9u ||
         studio::ble::advertisementNameContains(advertisement, "EOS") ||
         studio::ble::advertisementNameContains(advertisement, "R6") ||
         studio::ble::advertisementNameContains(advertisement, "PowerShot");
}

inline bool isPairingModeAdvertisement(
    const studio::ble::Advertisement& advertisement) {
  uint16_t companyId = 0;
  const uint8_t* data = nullptr;
  size_t length = 0;
  return studio::ble::manufacturerData(advertisement, companyId, data,
                                       length) &&
         companyId == 0x01A9u && length >= 6 && data[0] == 0x01 &&
         data[3] == 0x00 && data[4] == 0x00;
}

}  // namespace canon_ble
