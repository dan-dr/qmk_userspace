# FSR Sentinel live params (WebHID)

Browser UI for reading and writing FSR Sentinel runtime parameters over QMK
**WebHID** Raw HID (usage page `0xFF60`, usage `0x61`). This is the same
transport Argos/VIA use, not WebUSB.

## Run

Serve the repository root over localhost. Serving the root lets the experiment
catalogue stream the ignored local analysis CSVs as well as the web assets:

```bash
cd /Users/dan/Projects/keebs/qmk_userspace
python3 -m http.server 8766 --bind 127.0.0.1
```

Open `http://127.0.0.1:8766/tools/fsr-sentinel-web/`.

The page has two independent areas:

- live firmware algorithms discovered over WebHID
- the complete final Atlas v3 catalogue: 344,076 selectable configurations
  from 15 families, each with editable family, front-end, cadence, gap, motion,
  and `p0` through `p9` fields

Use **Load final Atlas v3 run** for the canonical final evidence. Use **Load
other run CSVs** for any other `broad-full-development.csv` and
`local-full-development.csv` pair. Edited candidates export as JSON and remain
unvalidated until replayed.

For `bidirectional_excursion_latch` rows, **Apply to keyboard** translates the
editable configuration to the 17 Atlas Phase fields, validates every value
against the connected firmware schema, then selects experimental Atlas and
writes the complete configuration. Other analysis families have no exact
firmware mapping, so their apply button stays disabled. Preflight validation
happens before selection or writes, preventing an invalid import from partially
changing the device.

For live firmware control, connect the **FSR / trackball half** over USB, then
choose **Connect**.

## Protocol

Prefix `0x91`. See `modules/ddyo/fsr_layer/fsr_sentinel_hid.h`.

The UI discovers live algorithms and parameters with `GET_INFO`,
`GET_ALGORITHM`, and `GET_PARAM`. This checkout exposes four choices: v1, v2,
v3, and experimental `atlas_phase_v1`. Atlas Phase has 17 editable parameters
and defaults to raw input. Median is an optional front end, not a fixed stage.
Adding a firmware registry entry is enough; there is no duplicated live
algorithm list in the web app. Legacy `GET_ALL` returns at most 14 values;
`GET_ALL_PAGE` exposes larger schemas without overflowing a 32-byte report.

Manual CSV imports are validated before display. Missing columns, invalid
numbers, unknown families or front ends, missing `p0` through `p9`, duplicate
IDs, and unsupported multiline records fail visibly instead of becoming
zero-valued candidates.

GP26 is the combined signal from three parallel RP-C5ST-0.1G sensors under the
trackball. GP28 may host an optional FSR400 thumb witness (`FSR_WITNESS_ENABLE`);
it is disabled in the current ddyo keymap and is not a detector input.

Every change resets the detector and forces release. About 0.5s after the last
edit, firmware writes the active algorithm and all parameter blocks to the FSR
half’s EEPROM. Reboot restores that snapshot (schema/CRC mismatch falls back to
compile-time defaults and v1).
