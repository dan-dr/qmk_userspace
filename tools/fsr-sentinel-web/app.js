import { ALGORITHM_HELP, paramHelpFor } from "./param-help.mjs";

const FSR_PREFIX = 0x91;
const CMD = {
  GET_INFO: 0x01,
  GET_PARAM: 0x02,
  SET_PARAM: 0x03,
  GET_ALL: 0x04,
  RESET_DEFAULTS: 0x05,
  GET_ALGORITHM: 0x06,
  SET_ALGORITHM: 0x07,
};
const REPORT_SIZE = 32;
const FILTERS = [{ vendorId: 0xa8f8, usagePage: 0xff60, usage: 0x61 }];
const FRONTEND_NAMES = [
  "raw", "causal mean", "causal median", "slew limited", "exponential",
];

const els = {
  connect: document.getElementById("connect"),
  refresh: document.getElementById("refresh"),
  reset: document.getElementById("reset"),
  algorithm: document.getElementById("algorithm"),
  algorithmHelp: document.getElementById("algorithm-help"),
  status: document.getElementById("status"),
  meta: document.getElementById("meta"),
  metaVersion: document.getElementById("meta-version"),
  metaCount: document.getElementById("meta-count"),
  metaDevice: document.getElementById("meta-device"),
  installedCount: document.getElementById("installed-count"),
  params: document.getElementById("params"),
};

/** @type {HIDDevice | null} */
let device = null;
/** @type {Map<number, {id: number, key: string, paramCount: number}>} */
let algorithms = new Map();
/** @type {Map<number, object>} */
let schema = new Map();
let activeAlgorithm = 1;
let inflight = Promise.resolve();

function setStatus(text) {
  els.status.textContent = text;
}

function setConnected(connected) {
  els.refresh.disabled = !connected;
  els.reset.disabled = !connected;
  els.algorithm.disabled = !connected;
  els.connect.textContent = connected ? "Disconnect" : "Connect";
}

function readI16(bytes, offset) {
  return (bytes[offset] | (bytes[offset + 1] << 8)) << 16 >> 16;
}

function writeI16(bytes, offset, value) {
  bytes[offset] = value & 0xff;
  bytes[offset + 1] = (value >> 8) & 0xff;
}

function readCString(bytes, offset) {
  let end = offset;
  while (end < bytes.length && bytes[end] !== 0) end += 1;
  return new TextDecoder().decode(bytes.subarray(offset, end));
}

function queue(task) {
  inflight = inflight.then(task, task);
  return inflight;
}

function sendCommand(command, payload = []) {
  return queue(async () => {
    if (!device?.opened) throw new Error("Not connected");
    const request = new Uint8Array(REPORT_SIZE);
    request[0] = FSR_PREFIX;
    request[1] = command;
    request.set(payload, 2);
    const response = new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        device.removeEventListener("inputreport", onReport);
        reject(new Error("Timed out waiting for HID reply"));
      }, 1500);
      function onReport(event) {
        const bytes = new Uint8Array(event.data.buffer);
        if (bytes[0] !== FSR_PREFIX || bytes[1] !== command) return;
        clearTimeout(timer);
        device.removeEventListener("inputreport", onReport);
        resolve(bytes);
      }
      device.addEventListener("inputreport", onReport);
    });
    await device.sendReport(0, request);
    return response;
  });
}

function parseParam(bytes) {
  return {
    algorithm: bytes[2],
    index: bytes[3],
    ok: bytes[4] === 1,
    min: readI16(bytes, 5),
    max: readI16(bytes, 7),
    defaultValue: readI16(bytes, 9),
    value: readI16(bytes, 11),
    key: readCString(bytes, 13),
  };
}

async function loadAlgorithms(count) {
  algorithms = new Map();
  els.algorithm.replaceChildren();
  for (let index = 0; index < count; index += 1) {
    const bytes = await sendCommand(CMD.GET_ALGORITHM, [index]);
    if (bytes[3] !== 1) throw new Error(`Algorithm ${index} unavailable`);
    const item = {
      id: bytes[4],
      paramCount: bytes[5],
      key: readCString(bytes, 6),
    };
    algorithms.set(item.id, item);
    const option = document.createElement("option");
    option.value = String(item.id);
    option.textContent = item.key.replaceAll("_", " ");
    els.algorithm.append(option);
  }
}

async function loadSchema(algorithm, count) {
  schema = await fetchSchema(algorithm, count);
}

async function fetchSchema(algorithm, count) {
  const result = new Map();
  for (let index = 0; index < count; index += 1) {
    const reply = parseParam(
      await sendCommand(CMD.GET_PARAM, [algorithm, index]),
    );
    if (!reply.ok) throw new Error(`Parameter ${index} unavailable`);
    result.set(index, reply);
  }
  return result;
}

function renderAlgorithmHelp(algorithmKey) {
  if (!els.algorithmHelp) return;
  const text = ALGORITHM_HELP[algorithmKey] ?? "";
  els.algorithmHelp.textContent = text;
  els.algorithmHelp.hidden = !text;
}

function renderParams(values) {
  const algorithmKey = algorithms.get(activeAlgorithm)?.key;
  renderAlgorithmHelp(algorithmKey);
  els.params.replaceChildren();
  for (const [index, meta] of schema) {
    const row = document.createElement("div");
    row.className = "param";
    const label = document.createElement("label");
    label.htmlFor = `live-param-${meta.key}`;
    const title = document.createElement("span");
    title.textContent = meta.key.replaceAll("_", " ");
    const key = document.createElement("span");
    key.className = "key";
    key.textContent = meta.key;
    label.append(title, key);
    const input = meta.key === "frontend"
      ? document.createElement("select")
      : document.createElement("input");
    input.id = `live-param-${meta.key}`;
    input.name = meta.key;
    if (input instanceof HTMLSelectElement) {
      FRONTEND_NAMES.forEach((name, value) => {
        const option = document.createElement("option");
        option.value = String(value);
        option.textContent = name;
        input.append(option);
      });
    } else {
      input.type = "number";
      input.min = String(meta.min);
      input.max = String(meta.max);
      input.step = "1";
    }
    input.value = String(values[index] ?? meta.value);
    input.addEventListener("change", () => {
      void applyParam(index, Number(input.value), row, input);
    });
    const range = document.createElement("span");
    range.className = "range";
    range.textContent = `${meta.min}…${meta.max} (default ${meta.defaultValue})`;
    const controls = document.createElement("div");
    controls.className = "param-controls";
    controls.append(input, range);
    row.append(label, controls);
    const help = paramHelpFor(algorithmKey, meta.key);
    if (help) {
      const blurb = document.createElement("p");
      blurb.className = "param-help";
      blurb.textContent = help.summary;
      const effects = document.createElement("p");
      effects.className = "param-effects";
      const raise = document.createElement("span");
      raise.className = "effect raise";
      raise.textContent = `Raise: ${help.raise}`;
      const lower = document.createElement("span");
      lower.className = "effect lower";
      lower.textContent = `Lower: ${help.lower}`;
      effects.append(raise, lower);
      row.append(blurb, effects);
    }
    els.params.append(row);
  }
}

async function applyParam(index, value, row, input) {
  row.classList.remove("error", "dirty");
  try {
    const payload = new Uint8Array(4);
    payload[0] = activeAlgorithm;
    payload[1] = index;
    writeI16(payload, 2, value);
    const reply = parseParam(await sendCommand(CMD.SET_PARAM, payload));
    if (!reply.ok) throw new Error(`Rejected ${schema.get(index)?.key}`);
    input.value = String(reply.value);
    row.classList.add("dirty");
    setStatus(`Set ${reply.key} = ${reply.value}. Detector reset; EEPROM save in ~0.5s.`);
  } catch (error) {
    row.classList.add("error");
    setStatus(error.message);
  }
}

async function refreshAll() {
  const info = await sendCommand(CMD.GET_INFO);
  const version = info[2];
  const algorithmCount = info[3];
  activeAlgorithm = info[4];
  if (algorithms.size !== algorithmCount) await loadAlgorithms(algorithmCount);
  const active = algorithms.get(activeAlgorithm);
  if (!active) throw new Error(`Unknown active algorithm ${activeAlgorithm}`);
  if (schema.size !== active.paramCount || schema.get(0)?.algorithm !== activeAlgorithm) {
    await loadSchema(activeAlgorithm, active.paramCount);
  }
  const values = [...schema.values()].map((meta) => meta.value);
  els.algorithm.value = String(activeAlgorithm);
  els.meta.hidden = false;
  els.metaVersion.textContent = `schema v${version}`;
  els.metaCount.textContent = `${active.paramCount} parameters`;
  els.installedCount.textContent = `${algorithmCount} installed`;
  els.metaDevice.textContent = device
    ? `${device.productName || "keyboard"} (${device.vendorId.toString(16)}:${device.productId.toString(16)})`
    : "";
  renderParams(values);
  setStatus(`Synced ${active.key}`);
}

async function changeAlgorithm() {
  const selected = Number(els.algorithm.value);
  try {
    const reply = await sendCommand(CMD.SET_ALGORITHM, [selected]);
    if (reply[3] !== 1) throw new Error(`Rejected algorithm ${selected}`);
    activeAlgorithm = reply[2];
    schema = new Map();
    await refreshAll();
    setStatus(`Selected ${algorithms.get(activeAlgorithm)?.key}. Touch released; EEPROM save in ~0.5s.`);
  } catch (error) {
    setStatus(error.message);
  }
}

async function connect() {
  if (!("hid" in navigator)) {
    setStatus("WebHID unavailable. Use Chrome or Edge on localhost.");
    return;
  }
  if (device) {
    await device.close();
    device = null;
    setConnected(false);
    return;
  }
  try {
    const devices = await navigator.hid.requestDevice({ filters: FILTERS });
    if (!devices.length) return;
    device = devices[0];
    await device.open();
    setConnected(true);
    await refreshAll();
  } catch (error) {
    device = null;
    setConnected(false);
    setStatus(error.message);
  }
}

async function resetDefaults() {
  await sendCommand(CMD.RESET_DEFAULTS, [activeAlgorithm]);
  schema = new Map();
  await refreshAll();
  setStatus("Defaults restored. Detector reset; EEPROM save in ~0.5s.");
}

async function applyAtlasConfig(values) {
  if (!device?.opened) throw new Error("Connect the keyboard before applying a candidate");
  const atlas = [...algorithms.values()].find((item) => item.key === "atlas_phase_v1");
  if (!atlas) throw new Error("Connected firmware does not expose Atlas Phase v1");
  if (!Array.isArray(values) || values.length !== atlas.paramCount) {
    throw new Error(`Atlas Phase v1 requires ${atlas.paramCount} parameters`);
  }
  const atlasSchema = await fetchSchema(atlas.id, atlas.paramCount);
  for (let index = 0; index < values.length; index += 1) {
    const value = values[index];
    const meta = atlasSchema.get(index);
    if (!Number.isInteger(value) || !meta || value < meta.min || value > meta.max) {
      throw new Error(`${meta?.key ?? `parameter ${index}`} is outside firmware bounds`);
    }
  }
  const selected = await sendCommand(CMD.SET_ALGORITHM, [atlas.id]);
  if (selected[3] !== 1 || selected[2] !== atlas.id) {
    throw new Error("Firmware rejected Atlas Phase v1 selection");
  }
  activeAlgorithm = atlas.id;
  for (let index = 0; index < values.length; index += 1) {
    const payload = new Uint8Array(4);
    payload[0] = atlas.id;
    payload[1] = index;
    writeI16(payload, 2, values[index]);
    const reply = parseParam(await sendCommand(CMD.SET_PARAM, payload));
    if (!reply.ok || reply.value !== values[index]) {
      throw new Error(`Firmware rejected ${atlasSchema.get(index).key}`);
    }
  }
  schema = new Map();
  await refreshAll();
  setStatus("Applied 17 Atlas Phase v1 parameters. Touch released; EEPROM save in ~0.5s.");
}

window.fsrSentinel = Object.freeze({ applyAtlasConfig });

els.connect.addEventListener("click", () => void connect());
els.refresh.addEventListener("click", () => void refreshAll());
els.reset.addEventListener("click", () => void resetDefaults());
els.algorithm.addEventListener("change", () => void changeAlgorithm());
setConnected(false);
