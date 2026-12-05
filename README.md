# esp32c6-wifi-decomp

A matching C decompilation of the ESP32-C6 Wi-Fi libraries `libpp`,
`libnet80211`, `libcore`, `libcoexist` and `libphy`.
The sources reproduce every function in the pinned archives using the
toolchains below. Some functions use GCC register constraints and empty
assembly templates to reproduce the vendor compiler output.

Espressif distributes these libraries as object archives under Apache-2.0.
The repository does not include vendor binaries. `tools/setup.py` downloads
the archives and verifies their SHA-256 hashes.

## Target

| Libraries | Source | Compiler |
| --- | --- | --- |
| libpp, libnet80211, libcore | espressif/esp-hosted-linux 477d5e5a, esp/esp_driver/lib/esp32c6 | esp-2022r1 GCC 11.2.0 |
| libcoexist | espressif/esp-coex-lib ddc56fa5 | esp-2022r1 GCC 11.2.0 |
| libphy | espressif/esp-phy-lib 5695f4f3 | GCC 8.2.0 built from Espressif source |

The PHY objects record `crosstool-NG esp-2020r1-50-g5c6d8df` in `.comment`.
Setup builds GCC 8.2.0 from pinned Espressif source and uses the esp-2022r1
assembler and C headers. The rebuilt compiler writes a different version string.

`targets.json` records the download URLs, hashes, compiler flags and
`objcopy` operations.

## Setup

Install Python 3, pyelftools, Git and curl. Building the PHY compiler also
requires GCC, G++, Make, Bison, Flex and the GMP, MPFR and MPC development
packages.

```bash
python3 tools/setup.py
```

The script installs the toolchains in `toolchain/` and extracts the vendor
objects to `build/orig/<library>/`. It fetches the pinned ESP-IDF headers
into `vendor/esp-idf/` and applies `patches/esp-idf/`.
See `tools/setup.py --help` to select a toolchain.

## ESP-IDF headers

`esp/esp_driver/.env` in esp-hosted-linux 477d5e5a records the ESP-IDF
commit fff9895c used for its libraries. That commit's esp_coex submodule
also identifies the libcoexist revision. The patches adjust declarations
and structure layouts to match the library ABI.

`config/sdkconfig.h` comes from the network_adapter project in
esp-hosted-linux 477d5e5a with `config/sdkconfig.defaults` added.
The defaults enable external coexistence and coexistence GPIO debugging.
Regenerate the header from an ESP-IDF environment with the following commands.

```bash
git -C <esp-idf> worktree add /tmp/idf fff9895c82d744c7237be8847347bdd1b07c6643
git -C <esp-hosted-linux> archive 477d5e5a esp/esp_driver/network_adapter | tar -x -C /tmp
cd /tmp/esp/esp_driver/network_adapter
IDF_PATH=/tmp/idf ESP_IDF_VERSION=6.1 IDF_COMPONENT_MANAGER=0 python /tmp/idf/tools/idf.py \
    -B /tmp/build -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;<repo>/config/sdkconfig.defaults" \
    set-target esp32c6
cp /tmp/build/config/sdkconfig.h <repo>/config/
```

ESP-IDF generates `sdkconfig.h` before reporting the project's missing archives.

## Build and verification

```bash
python3 tools/match.py
```

`tools/match.py` compiles each source with the pinned compiler and applies
the configured `objcopy` operations. It checks each function's section name,
instruction bytes and resolved relocations against the vendor object.
It resolves local labels by target offset and merged diagnostic strings
by contents.

The tool also compares complete objects. It returns nonzero if any object
differs, even when every function matches.
These comparisons do not test hardware behavior.

To compare firmware links, use an existing ESP-IDF build.

```bash
python3 tools/relink.py --build <esp-idf-build-directory> --target <app>.elf
```

`tools/relink.py` reruns the application's link command to produce a control
ELF. The control must match the existing ELF. It then substitutes matched
archive members and compares allocated sections and symbols.
By default, it uses only objects that pass the complete object comparison.

## Conventions

Each source in `src/<library>/<object>.c` corresponds to one vendor object.
Shared types live in `include/`. Register definitions in
`include/wifi_mac_reg.h` use `_M` for field masks and `_S` for shifts.
Use `WIFI_IRAM_SECTION(n)` to retain each function's original IRAM section.
Preserve compiler constraints that affect instruction bytes or relocation targets.
