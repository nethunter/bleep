#include "devices/insta360/protocol.h"

#include <cctype>
#include <cstring>

namespace insta360 {
namespace {

bool begins(const char* value, const char* prefix) {
  return value &&
         std::strncmp(value, prefix, std::strlen(prefix)) == 0;
}

bool equalsIgnoreCase(const char* left, const char* right) {
  if (left == nullptr || right == nullptr) return false;
  while (*left != '\0' && *right != '\0') {
    if (std::tolower(static_cast<unsigned char>(*left)) !=
        std::tolower(static_cast<unsigned char>(*right))) {
      return false;
    }
    ++left;
    ++right;
  }
  return *left == '\0' && *right == '\0';
}

bool isAsciiAlnum(char value) {
  return (value >= '0' && value <= '9') ||
         (value >= 'A' && value <= 'Z') ||
         (value >= 'a' && value <= 'z');
}

}  // namespace

bool supportsRemoteProtocol(const char* name, RemoteProtocol protocol) {
  const bool shared = begins(name, "X3 ") || begins(name, "X4 ") ||
                      begins(name, "X4 Air ") || begins(name, "X5 ") ||
                      begins(name, "Ace Pro 2 ") || begins(name, "GO 3S ") ||
                      begins(name, "Insta360 GO 3S ");
  if (protocol == RemoteProtocol::Mini) {
    return shared || begins(name, "X6 ") || begins(name, "GO Ultra ") ||
           begins(name, "Insta360 GO Ultra ");
  }
  return shared || begins(name, "ONE X2 ") || begins(name, "Ace Pro ") ||
         begins(name, "Ace ") || begins(name, "ONE RS ") ||
         begins(name, "ONE R ") || begins(name, "RS ") ||
         begins(name, "ONE ") || begins(name, "GO 3 ") ||
         begins(name, "Insta360 GO 3 ");
}

bool matchesCameraName(const char* name) {
  return supportsRemoteProtocol(name, RemoteProtocol::Gps) ||
         supportsRemoteProtocol(name, RemoteProtocol::Mini);
}
bool isGoUltra(const char* name) {
  return name &&
         (std::strstr(name, "GO Ultra") || std::strstr(name, "GO ULTRA"));
}

bool isGenericDisplayName(const char* name) {
  return equalsIgnoreCase(name, "Insta360") ||
         equalsIgnoreCase(name, "Insta360 Remote") ||
         equalsIgnoreCase(name, "Insta360 GPS Remote") ||
         equalsIgnoreCase(name, "Insta360 Mini Remote");
}

bool canonicalDisplayName(const char* cameraName, char* output,
                          size_t capacity) {
  if (output == nullptr || capacity == 0 || !matchesCameraName(cameraName)) {
    return false;
  }
  size_t modelLen = std::strlen(cameraName);
  const char* space = std::strrchr(cameraName, ' ');
  if (space != nullptr && space > cameraName && std::strlen(space + 1) == 6) {
    bool allAlnum = true;
    for (size_t i = 0; i < 6; ++i) {
      if (!isAsciiAlnum(space[1 + i])) {
        allAlnum = false;
        break;
      }
    }
    if (allAlnum) {
      modelLen = static_cast<size_t>(space - cameraName);
    }
  }
  if (begins(cameraName, "Insta360 ")) {
    const size_t copyLen =
        modelLen < capacity - 1 ? modelLen : capacity - 1;
    std::memcpy(output, cameraName, copyLen);
    output[copyLen] = '\0';
  } else {
    static constexpr char kPrefix[] = "Insta360 ";
    static constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;
    const size_t prefixCopy =
        kPrefixLen < capacity - 1 ? kPrefixLen : capacity - 1;
    std::memcpy(output, kPrefix, prefixCopy);
    const size_t remaining = capacity - 1 - prefixCopy;
    const size_t modelCopy = modelLen < remaining ? modelLen : remaining;
    std::memcpy(output + prefixCopy, cameraName, modelCopy);
    output[prefixCopy + modelCopy] = '\0';
  }
  return output[0] != '\0';
}

bool decodeCameraSerial(const uint8_t* data, size_t len, char (&serial)[7]) {
  if (data == nullptr || len != 12 || data[0] != 0xfe || data[1] != 0xef ||
      data[2] != 0xfe || data[3] != 0x07 || data[4] != 0x00 ||
      data[5] != 0x06) {
    return false;
  }
  for (size_t i = 0; i < 6; ++i) {
    if (!isAsciiAlnum(static_cast<char>(data[6 + i]))) {
      return false;
    }
  }
  std::memcpy(serial, data + 6, 6);
  serial[6] = '\0';
  return true;
}

bool isPowerOffAccepted(const uint8_t* data, size_t len) {
  return data != nullptr && len == sizeof(kPowerOffAccepted) &&
         std::memcmp(data, kPowerOffAccepted, len) == 0;
}

bool buildWakeAdvertisementData(
    const char* cameraName,
    uint8_t (&advertisement)[kWakeAdvertisementDataLength],
    uint8_t (&scanResponse)[kWakeScanResponseDataLength]) {
  if (!matchesCameraName(cameraName)) return false;
  const char* serial = std::strrchr(cameraName, ' ');
  if (serial == nullptr || serial == cameraName || std::strlen(++serial) != 6) {
    return false;
  }
  for (size_t i = 0; i < 6; ++i) {
    if (!isAsciiAlnum(serial[i])) {
      return false;
    }
  }

  const uint8_t captured[kWakeAdvertisementDataLength] = {
      0x02, 0x01, 0x06, 0x1b, 0xff, 0x4c, 0x00, 0x02,
      0x15, 0x09, 'O',  'R',  'B',  'I',  'T',  0x09,
      0xff, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0xe4, 0x01};
  std::memcpy(advertisement, captured, sizeof(captured));
  std::memcpy(advertisement + 19, serial, 6);
  const uint8_t capturedScanResponse[kWakeScanResponseDataLength] = {
      0x02, 0x0a, 0x00};
  std::memcpy(scanResponse, capturedScanResponse,
              sizeof(capturedScanResponse));
  return true;
}

namespace {

bool isDurationText(const uint8_t* data, size_t len) {
  if (data == nullptr || len < 2 || data[0] < '0' || data[0] > '9' ||
      (data[len - 1] != 'm' && data[len - 1] != 'h')) {
    return false;
  }
  for (size_t i = 0; i < len; ++i) {
    if ((data[i] < '0' || data[i] > '9') && data[i] != 'h' &&
        data[i] != 'm') {
      return false;
    }
  }
  return true;
}

bool isPhotoCountText(const uint8_t* data, size_t len) {
  if (data == nullptr || len < 2 || data[0] != ' ') return false;
  for (size_t i = 1; i < len; ++i) {
    if ((data[i] < '0' || data[i] > '9') && data[i] != '+') return false;
  }
  return true;
}

bool isCountdownText(const uint8_t* data, size_t len) {
  if (data == nullptr || len < 1 || len > 2) return false;
  for (size_t i = 0; i < len; ++i) {
    if (data[i] < '0' || data[i] > '9') return false;
  }
  return true;
}

}  // namespace

bool decodeCaptureStatus(const uint8_t* data, size_t len,
                         CaptureStatus& status) {
  if (data == nullptr || len < 6 || data[0] != 0xfe || data[1] != 0xef ||
      data[2] != 0xfe) {
    return false;
  }
  CaptureStatus decoded;
  if (data[3] == 0x10 && data[4] == 0x80 && data[5] == 0x0d &&
      len == 19 && data[6] == 0x01 && data[8] == 0x46 && data[9] == 0x01 &&
      data[10] == '.' && data[13] == ':' && data[16] == ':') {
    decoded.mode = CaptureMode::Video;
    decoded.phase = CapturePhase::Active;
  } else if (data[3] == 0x10 && data[4] == 0x80 && len > 10 &&
             data[5] == len - 6 && data[6] == 0x01 && data[8] == 0x46 &&
             data[9] == 0x01 && isDurationText(data + 10, len - 10)) {
    decoded.mode = CaptureMode::Video;
    decoded.phase = CapturePhase::Idle;
  } else if (data[3] == 0x10 && data[4] == 0x80 && len > 11 &&
             data[5] == len - 6 && data[6] == 0x01 && data[8] == 0x46 &&
             data[9] == 0x01 && isPhotoCountText(data + 10, len - 10)) {
    decoded.mode = CaptureMode::Photo;
    decoded.phase = CapturePhase::Idle;
  } else if (data[3] == 0x10 && data[4] == 0x80 && len > 10 &&
             data[5] == len - 6 && data[6] == 0x01 && data[8] == 0x2c &&
             data[9] == 0x02 && isCountdownText(data + 10, len - 10)) {
    decoded.mode = CaptureMode::Photo;
    decoded.phase = CapturePhase::Starting;
  } else if (data[3] == 0x55 && len == 13 && data[4] == 0x00 &&
             data[5] == 0x07 && data[6] == 0x00) {
    decoded.mode = CaptureMode::Video;
    switch (data[7]) {
      case 0x00: decoded.phase = CapturePhase::Idle; break;
      case 0x01: decoded.phase = CapturePhase::Starting; break;
      case 0x02: decoded.phase = CapturePhase::Active; break;
      case 0x04: decoded.phase = CapturePhase::Stopping; break;
      default: return false;
    }
  } else if (data[3] == 0x55 && len == 13 && data[4] == 0x00 &&
             data[5] == 0x07 && data[6] == 0x01) {
    decoded.mode = CaptureMode::Photo;
    switch (data[7]) {
      case 0x00: decoded.phase = CapturePhase::Idle; break;
      case 0x01: decoded.phase = CapturePhase::Starting; break;
      case 0x02: decoded.phase = CapturePhase::Active; break;
      case 0x05: decoded.phase = CapturePhase::Saving; break;
      default: return false;
    }
  } else {
    return false;
  }
  status = decoded;
  return true;
}
}  // namespace insta360
