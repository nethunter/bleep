#pragma once

namespace studio_ui::wifi_password_prompt {

using Done = void (*)(const char* password);
using Cancel = void (*)();

void show(const char* ssid, Done done, Cancel cancel = nullptr);
void close();
bool active();

}  // namespace studio_ui::wifi_password_prompt
