# FSR Sentinel live params (WebHID)

Browser UI for reading and writing FSR Sentinel runtime parameters over QMK
**WebHID** Raw HID (usage page `0xFF60`, usage `0x61`). This is the same
transport Argos/VIA use, not WebUSB.

## Run

From this directory:

```bash
./run.sh
```

That serves the repository root on `http://127.0.0.1:8766` (needed for ES
modules and WebHID) and opens
`http://127.0.0.1:8766/tools/fsr-sentinel-web/`. If that port is already serving,
it just opens the page. Override with `PORT=9000 ./run.sh` if needed.

Manual equivalent:

```bash
cd /Users/dan/Projects/keebs/qmk_userspace
python3 -m http.server 8766 --bind 127.0.0.1
```

Connect the **FSR / trackball half** over USB, then choose **Connect**. The
feel buttons stay the same across v1–v3 and Atlas; motion assist hides on
detectors that ignore the trackball. Each click writes a small coordinated
nudge through the existing parameter protocol. Raw parameters stay below.

## Protocol

Prefix `0x91`. See `modules/ddyo/fsr_layer/fsr_sentinel_hid.h`.

The UI discovers live algorithms and parameters with `GET_INFO`,
`GET_ALGORITHM`, and `GET_PARAM`. This checkout exposes four choices: v1, v2,
v3, and experimental `atlas_phase_v1`. Atlas Phase has 17 editable parameters
and defaults to raw input. Median is an optional front end, not a fixed stage.
Adding a firmware registry entry is enough; there is no duplicated live
algorithm list in the web app. Legacy `GET_ALL` returns at most 14 values;
`GET_ALL_PAGE` exposes larger schemas without overflowing a 32-byte report.

GP26 is the combined signal from three parallel RP-C5ST-0.1G sensors under the
trackball. GP28 may host an optional FSR400 thumb witness (`FSR_WITNESS_ENABLE`);
it is disabled in the current ddyo keymap and is not a detector input.

Every change resets the detector and forces release. About 0.5s after the last
edit, firmware writes the active algorithm and all parameter blocks to the FSR
half’s EEPROM. Reboot restores that snapshot (schema/CRC mismatch falls back to
compile-time defaults and v1).
