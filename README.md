# esp32c6-wifi-decomp

A matching decompilation of the ESP32-C6 Wi-Fi libraries: `libpp`,
`libnet80211`, `libcore`, `libcoexist` and `libphy`. The C sources compile
with the configured toolchains to the same function bytes, relocations and
sections as the vendor objects, and they read as driver code: named fields,
named registers, recovered types.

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

The GCC 11 vendor code never uses what GCC could prove about a callee in
the same file. mac_tx_set_len() reloads memory after calling mac_tx_get_rts_rate(),
which writes none, and mac_tx_set_txop_q() reloads a field after each call
to hal_mac_fill_hwtxop(). Yet it merges identical constant tables:
hal_he_common.o holds CSWTCH.27 as an alias inside CSWTCH.25, which takes
`-fipa-icf-variables`. The vendor did inline global functions
(hal_mac_tx_set_ppdu() contains mac_tx_set_legacysig()). The flags in
`targets.json` therefore turn off the IPA passes that
`-flive-patching=inline-clone` turns off, except the merging of identical
variables. Which of those passes the vendor turned off is not settled;
`-fno-ipa-pure-const -fno-ipa-modref -fno-ipa-icf-functions` alone
reproduces every match except stores to statics that the incomplete
sources never read. `targets.json` holds the URLs, hashes and
flags. The PHY configuration keeps the GCC 8 flags separate.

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

## Working on a function

    python3 tools/rank.py [--image firmware.elf]
    python3 tools/match.py [src/<library>/<object>.c] [--diff <function>]

`rank.py` writes the work order to `docs/`. functions.csv lists every
function, with work backed by a specific reference first, then by call
depth (leaves before callers) and score. objects.csv and ranking.md order
whole objects the same way. `--image` marks the functions a given firmware
links.

`match.py` compiles each source and compares every function it defines with
the vendor object. A function matches when its section name, bytes and
relocations are equal. Relocations against local labels are compared by
target offset, so label numbering does not matter. `--diff` prints a
normalised instruction diff. Once a source defines every function of its
object, `match.py` also compares the whole object: sections in order with
their flags and contents, relocations and symbols. Like the vendor's, the
compiled object is run through `objcopy --strip-unneeded`, followed by
any `postprocess` options of its library in `targets.json`.

    python3 tools/relink.py --build <esp-idf build dir> --target <app>.elf

`relink.py` proves a finished object in a real firmware. It takes the link
command from the build, links once with the vendor archives as a control,
which must reproduce the existing ELF, and once with copies in which every
completely matched object replaces the vendor member in place. Every
allocated section and every symbol of the two images must be equal.

    python3 tools/accessors.py <library>/<object> --block NAME=0xBASE [--write]

`accessors.py` writes the branch-free register accessors of one object. It
evaluates each function bit by bit, recognises bit sets and clears, field
writes and field reads, and names each field after the function that
touches it. It keeps only the functions that match and writes
`src/<library>/<object>.c` and `include/<object>_reg.h` for hand editing.
`--help` lists the options for register names and interrupt registers.

    python3 tools/fieldrefs.py <symbol>
    python3 tools/insert.py <src/library/object.c> <function.c>...
    python3 tools/callsig.py <function>...

`callsig.py` estimates how many arguments the callers in the vendor
objects pass to a function, and whether they use its result. Use it for
the prototypes of functions that no header or log describes.
`fieldrefs.py` lists, for each offset of a global, the vendor functions that
load or store it, which helps to name the fields of a structure.
`insert.py` puts a function from its own file into a source at its place in
the vendor order, replacing an existing definition of the same name.

    python3 tools/draft.py <library>/<object>
    python3 tools/try.py [--diff] <source.c> <function> <variant.c>...

`draft.py` writes Ghidra pseudo-C and function metadata for selected vendor
objects into a new directory under `build/drafts/`. It uses Ghidra's
headless analyser (`GHIDRA_HOME`, default /opt/ghidra). Drafts are starting
points for readable C and still need matching checks.
`try.py` compiles the source once per variant file, each holding a
replacement definition of the function, and says which variants match.
`--diff` adds the instruction diff of each variant that differs.
`try.py` adds the flags in `MATCH_EXTRA_CFLAGS` for compiler experiments.

## Broader passes

    python3 tools/batch.py inventory --state "$HOME/.local/state/esp32c6-wifi-decomp/batch.json"

The inventory checks accepted sources in an isolated snapshot and indexes
every vendor function. It groups remaining functions by object and records
callers, callees, direct data relocations, and related objects. Groups with
more unmatched bytes come first. Shared-data weights decrease as more
objects reference the same symbol. Indirect calls remain unresolved.

Keep the state file outside the source repository. Record previous attempt
counts and evidence with `batch.py record` before trying candidates.
Untriaged functions have unknown history. Parked functions require new
evidence before another attempt. `--baseline` can reuse a validated report
when its source and header hashes still agree with the tree.

With explicit approval, use `record --additional-trials` for functions
whose historical count remains unknown. The ledger counts new trials
separately and preserves the unknown prior total. Known exhausted functions
remain blocked. See `record --help` for authorization rules.

    python3 tools/draft.py --inventory build/batch/inventory.json --types libphy=include/phy_api.h

This exports drafts for every remaining object in one Ghidra session.
`--types` supplies verified headers for a library. The target compiler
preprocesses them and evaluates alignment and offset expressions. Ghidra
imports the declarations and records applied types and parsed structure
sizes alongside each draft. It saves the original preprocessed headers
and a parser profile that omits inline bodies and annotations unrelated
to the ABI. Keep caller-specific declarations in separate
profiles when vendor evidence requires different signatures.

`batch.py check` takes an inventory, state file, and candidate manifest.
Each manifest entry identifies an object, a complete proposed source, and
the functions being attempted. Candidate paths are relative to the
manifest. A manifest can contain several objects in a dependency group.

```json
{
  "objects": [
    {
      "object": "libphy/phy_debug",
      "source": "candidates/phy_debug.c",
      "functions": ["phy_reg_check"]
    }
  ]
}
```

The checker saves candidates, headers, logs, and results in isolated
directories under `build/batch/`. It rejects differing definitions, lost
matches, undeclared additions, differing data, and lost whole-object
matches. Each function permits three distinct candidates. Replaying the
same source with the same header context does not consume another attempt.
Checks never edit accepted sources. Review matching definitions before
integrating them and repeat full validation after shared header changes.

Use each tool's `--help` for its arguments. Run the tool tests after setup
with `python3 -m unittest discover -s tests -v`. The Ghidra test runs when
Ghidra is installed.

## Conventions

One source file per vendor object, `src/<library>/<object>.c`, so that a
completed file can replace the vendor object in its archive. Its functions
then link to the vendor's sections in the vendor's order.

Matching is required, not sufficient. Code must read as the driver it was:

- Name struct fields, registers and constants. Raw offsets, masks and
  padding stay only where the meaning is not yet known.
- Take names from evidence: vendor symbol names, log format strings in the
  objects, ESP-IDF headers, and the references below. A guessed name is a
  guess until evidence confirms it.
- Shared types go in `include/`. Registers use the `_M` and `_S` field
  macros in `include/wifi_mac_reg.h`.
- IRAM functions sit in `.wifi0iram.<n>` sections, where n is the vendor's
  `__COUNTER__` value; use `WIFI_IRAM_SECTION(n)`.

## References

`references/references.json` pins each source of prior knowledge to a
commit, says what it provides, and lists the vendor objects it covers.
`tools/rank.py` puts that work first. In short:

- FreeBSD net80211 (8.0 or later) is the base of much of libnet80211: 108
  function names in common, most in ieee80211_ht (A-MPDU and block ack),
  ieee80211_output and ieee80211_input. OpenBSD net80211 names five more,
  including the 802.11w SA Query handlers. `tools/bsd_names.py` regenerates
  the name lists.
- okhsunrog/esp32c6-open-mac reimplements most of hal_mac_tx in Rust and
  models the lmac transmit path.
- mikroverk/esp32sim maps the C6 MAC registers and the RX control header.
- espressif/esp-wifi-drv, Espressif's open mac80211 driver for the ESP32-E22,
  shares the MAC codebase family: RX control header, TX descriptor, A-MPDU
  and rate control structures.
- ESP-IDF's open headers name the OS adapter slots, the private statistics
  APIs and the supplicant interface.
- fughilli/esp32-reverse, esp32-open-mac, the ESP8266 open_esplibs and
  lcgamboa's QEMU cover the PHY notes, the classic ESP32 MAC, the ESP8266
  lineage and emulation.

## Status

Complete objects, byte-identical to the vendor's and proven by relinking:
libpp/hal_mac_rx. `docs/ranking.md` has the current counts.
