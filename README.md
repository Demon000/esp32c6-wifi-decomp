# esp32c6-wifi-decomp

A matching decompilation of the ESP32-C6 Wi-Fi libraries `libpp`,
`libnet80211`, `libcore`, `libcoexist` and `libphy`.
The C sources reproduce all 3,041 vendor functions with the configured
toolchains. Function instruction bytes, sections and resolved relocations match.
Some implementations require GCC register constraints and empty asm templates.
Their computation remains in C.

Espressif publishes these libraries in object form only, under the
Apache-2.0 licence. This repository holds no vendor binary. `tools/setup.py`
fetches the archives from pinned public URLs and checks their SHA-256.

## Target

| library | source | objects | compiler |
| --- | --- | --- | --- |
| libpp, libnet80211, libcore | espressif/esp-hosted-linux 477d5e5a, esp/esp_driver/lib/esp32c6 | 105 | esp-2022r1 GCC 11.2.0 |
| libcoexist | espressif/esp-coex-lib ddc56fa5 | 11 | esp-2022r1 GCC 11.2.0 |
| libphy | espressif/esp-phy-lib 5695f4f3 | 21 | GCC 8.2.0 reconstructed from Espressif source |

The PHY objects record crosstool-NG esp-2020r1-50-g5c6d8df. That binary
remains unavailable. Setup builds a C compiler from pinned Espressif GCC
source and uses the esp-2022r1 assembler and C headers. PHY matches must
pass the same byte and relocation checks. Compiler metadata differs, so
a function match does not establish a whole-object match.

Each vendor object records its compiler in `.comment`. The flags that
reproduce it are `-Os -march=rv32imc -mabi=ilp32 -msmall-data-limit=0
-ffunction-sections -fdata-sections`. No vendor object has a small data
section, although many hold variables of a few bytes, hence the small data
limit of 0.

The libnet80211 and libpp objects build with GCC's defaults for `-Os`.
`targets.json` holds the URLs, hashes and flags. The PHY configuration
keeps the GCC 8 flags separate.

## Setup

    python3 tools/setup.py

It downloads the toolchain and the archives with curl, verifies them, and
extracts the vendor objects to `build/orig/<library>/`. Building the PHY
compiler needs host GCC, G++, Make, Bison, Flex, and the GMP, MPFR and MPC
development packages. Use `tools/setup.py --help` to build only a selected
toolchain. Setup also fetches the ESP-IDF include directories that
`targets.json` lists into
`vendor/esp-idf/`, by commit, and applies `patches/esp-idf/`. Python needs
pyelftools.

## ESP-IDF headers

The sources include the ESP-IDF headers the libraries were built against.
esp-hosted-linux 477d5e5a records ESP-IDF fff9895c for its libraries in
`esp/esp_driver/.env`, and the esp_coex submodule of that ESP-IDF commit is
the esp-coex-lib commit of libcoexist. Where an ESP-IDF declaration
disagrees with the vendor code, a patch in `patches/esp-idf/` changes it.

`config/sdkconfig.h` is the configuration ESP-IDF generates for the
network_adapter project of esp-hosted-linux 477d5e5a, with
`config/sdkconfig.defaults` added. That file enables external coexistence
and coexistence GPIO debugging, whose declarations libcoexist implements.
To generate it again with the ESP-IDF tools installed:

    git -C <esp-idf> worktree add /tmp/idf fff9895c82d744c7237be8847347bdd1b07c6643
    git -C <esp-hosted-linux> archive 477d5e5a esp/esp_driver/network_adapter | tar -x -C /tmp
    cd /tmp/esp/esp_driver/network_adapter
    IDF_PATH=/tmp/idf ESP_IDF_VERSION=6.1 IDF_COMPONENT_MANAGER=0 python /tmp/idf/tools/idf.py \
        -B /tmp/build -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;<repo>/config/sdkconfig.defaults" \
        set-target esp32c6
    cp /tmp/build/config/sdkconfig.h <repo>/config/

The configuration step stops afterwards because the project's archives are
missing, which does not affect `sdkconfig.h`.

## Build and verification

```bash
python3 tools/match.py
```

`tools/match.py` compiles each source with the pinned compiler and flags.
A function matches when its section name, instruction bytes and resolved
relocations equal the vendor's. The comparison resolves local labels by
target offset and merged diagnostic strings by contents.
The build applies the configured `objcopy` postprocessing.
Use `--help` for individual sources and instruction differences.

The tool also compares complete objects and reports structural differences.
Those diagnostics remain separate from the exact function matches.
Its exit status remains nonzero when whole-object differences exist.
A function match does not establish whole-file ELF identity or hardware validation.

```bash
python3 tools/relink.py --build <esp-idf-build-directory> --target <app>.elf
```

`tools/relink.py` compares firmware links using the application's existing
link command. Its control link must reproduce the existing ELF.
It then replaces matched archive members and compares allocated sections
and symbols between the control and candidate images.
By default, it selects objects that pass the complete object comparison.

## Conventions

Each source file corresponds to one vendor object in `src/<library>/<object>.c`.
Shared types live in `include/`.
Register definitions use the `_M` and `_S` macros in `include/wifi_mac_reg.h`.
`WIFI_IRAM_SECTION(n)` retains the required IRAM section.
Keep compiler constraints when removing them changes the accepted instructions
or resolved references.
