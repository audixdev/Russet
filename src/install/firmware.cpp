// SPDX-License-Identifier: GPL-3.0-or-later
#include "install/firmware.hpp"

namespace russet {

const Firmware& supported_firmware() {
  // URL and members as in x86Sim's tools/launcher/core/src/retail/mod.rs, at the commit UPSTREAM.md names
  static const Firmware firmware{
      .version = "27.3.1",
      .build = "26C91",
      .device = "MacBookAir10,1",
      .url = "https://updates.cdn-apple.com/2026FallFCS/b4fd2908-58c9-4027-b19b-0a631089ba22/"
             "UniversalMac_27.3.1_26C91_Restore.ipsw",
      .ipsw_size = 25'731'481'818,
      .members =
          {
              {"Firmware/all_flash/DeviceTree.j313ap.im4p", 43'148, 43'217},
              {"141-78526-093.dmg", 33'372'814, 52'428'800},
              {"141-78703-092.dmg.aea", 2'415'919'104, 2'415'919'104},
              {"141-78788-090.dmg.aea", 11'274'289'152, 11'274'289'152},
          },
      .system_image = "141-78788-090.dmg.aea",
      .prepared_size = 30'000'000'000,
      .room_for_use = 21'000'000'000,
  };
  return firmware;
}

}  // namespace russet
