# SH20T integration preview

**Returning to stock.** A first attempt may roll back to Rewired-S. Keep the dongle powered and wait for the pending retries to finish. If Rewired-S is still running after two minutes, check the active slot and the remaining attempts before trying again. A browser certificate prompt can appear when opening the Sungrow HTTPS page.

This branch collects the portable changes from a WiNet-S2 installation with a protocol-3 SH20T and an SBH battery. The existing WiNet-S2 package remains the starting point. The bilingual UI groups measurements by device, separates the meter from the inverter, and shows control, bus activity and register profiles on dedicated pages. A meter shown through the inverter does not imply a separately addressable RS485 device.

## Configuration

Existing installations can keep the new write options off. Merge selected keys into the corresponding component in your device YAML. Do not duplicate component definitions.

```yaml
sungrow_control:
  ha_commands: false
  ems_heartbeat: false
sungrow_modbus_tcp:
  ha_read_fallback: false
sungrow_mqtt:
  control_commands: false
```

- `ha_commands` adds four protocol-3 Modbus TCP commands for start/stop, load mode, load switching and MPPT scan. They have constrained values and no read-back. Enable only on a trusted network with the intended clients.
- `ems_heartbeat` adds the hybrid 20-second lease value at wire address 13079. The external controller still has to send it. A write acknowledgement alone cannot establish that the inverter remained in external EMS mode.
- Both options default to false. The master write gate and Modbus client restrictions still apply. An empty write IP list does not restrict clients by address.
- `ha_read_fallback` enables a bounded compatibility path for Home Assistant reads. Additional reads can increase serial bus load. The daily energy mapping for protocol 3 is independent of this option. Other protocols retain the upstream TCP map.
- The example disables MQTT commands for telemetry-only use. The default is true for compatibility. To opt into raw SBH diagnostics with the standard MQTT package, add both lines below under the existing root `packages` key. The packages use the existing RS485 queue and unit 200. Validate the battery model before enabling them. Raw unsigned values have no inferred engineering units.

```yaml
  sbh_reads: !include common/bcu_diagnostics.yaml
  sbh_mqtt: !include common/sbh_extra_mqtt.yaml
```

For native ESPHome meter frequency and battery diagnostics, add `sbh_sensors: !include common/sh20t_sbh_sensors.yaml` under `packages`. This example assumes inverter index 0, battery index 1 and three modules. Check for duplicate entities if using other native packages.

The optional `sungrow_web.read_key_sha256` is unset by default. Treat the corresponding secret as diagnostic access. It can start a short RS485 trace. Logs, bus histories and exported settings may contain identifying information. Review before sharing.

## Trying register changes

Use the register editor to select a catalog entry, duplicate or edit it, review the diff and run a 60-second trial. Save only after checking the values. A TCP alias can replace a value consumed by another controller. Check clients before enabling aliases. Profile history lets you load a previous version as a draft. Regenerate the catalog with `python3 tools/gen_standard_catalog.py` when its inputs change.

## Verification scope

Run `make` with the dependencies described in the project Makefile. For the enabled write paths also run the following host tests from the project root.

```sh
make -C tests/control run BUILD=build/opt-in CXXFLAGS="-std=gnu++17 -O1 -g -Wall -Wextra -Werror -DUSE_SUNGROW_HA_COMMANDS -DUSE_SUNGROW_EMS_HEARTBEAT"
for t in profile_engine_test profile_store_test catalog_profile_test; do
  g++ -std=c++17 -Icomponents/sungrow_modbus -Itests -I/usr/include/cjson tests/$t.cpp -lcjson -o /tmp/$t && /tmp/$t || exit 1
done
```

The UI smoke test uses jsdom 26 and an esbuild CommonJS bundle of `components/sungrow_web/web/src/views/registers.ts` named `view.cjs` next to a copy of `tests/register_ui_smoke.cjs`. Run the copy with Node in a temporary directory.

The screenshots in [the gallery](https://github.com/NickStallman/Rewired-S/discussions/29) show the original field build. The public branch excludes the installation-specific updater, stock-slot guard, credentials, site YAML and Home Assistant dashboards. Existing upstream update behavior applies. Do not assume a second firmware image will be preserved during OTA.

## Field evidence and limits

I tested related builds on one WiNet-S2 with a protocol-3 SH20T and a three-module SBH battery. Home Assistant and evcc shared the gateway. The samples below cover different builds and observation windows.

| Observation | Result |
| --- | --- |
| Before adding compatibility reads | 704 rejected requests out of 19,060 |
| Earlier field build with compatibility reads, 4.4 hours | About 155,000 Modbus TCP requests with no increase in the error counter and 1,121 successful writes |
| Latest field build, first morning | One TCP timeout during the firmware change. No further dongle timeout or EMS error in the evcc log over the next 7 h 05 min. I counted 18 separate HTTP meter errors on the Home Assistant path. |
| Battery operation across the change, 35 consecutive 15-minute intervals | The battery charged from 5.0% to 98.9% (14.1 kWh), held for 90 minutes and then discharged. |

A short RAM history sample showed 64 successful replies across three clients over about three minutes. The history rolls over and cannot verify each request overnight. An earlier cloud stall took about 14.4 hours to appear. The latest observation is too short to establish long-term reliability.

I tested the public snapshot locally. ESPHome 2026.9.1 compiled the standard WiNet-S2 configuration and a second build with HA commands, heartbeat, read fallback and SBH MQTT diagnostics. Nine project configurations validated. The optional native SBH sensor example also passed configuration validation. The host suites passed, including 38 Modbus TCP tests, 42 control tests in each of the default and opt-in configurations and 680 cloud checks. The XML drift check skipped because the optional external reference files were absent. All 51 web tests, a jsdom register editing and history smoke test, profile storage and decoding tests, and 95 catalog profiles passed.

I have yet to flash this public snapshot. The upstream pull requests are independent changes against main. Results for one branch do not establish coverage of the others.
