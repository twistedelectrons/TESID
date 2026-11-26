const TRACK_STEPS = 16;
const CHANNELS = 3;
const SAMPLE_LOOKAHEAD_BARS = 4;
const SCHEDULER_INTERVAL_MS = 80;
const SID_CLOCK_HZ = 1_000_000;

const TESID_WAVEFORM_ALT_TRIANGLE_NES = 0x01;
const TESID_WAVEFORM_ALT_SAW_SINE = 0x02;
const TESID_WAVEFORM_ALT_SQUARE_BIG = 0x04;
const TESID_WAVEFORM_ALT_NOISE_NES = 0x08;

const VOICES = [
  {
    label: "Voice 1",
    base: 0x00,
    waveform: 0x20,
    attackDecay: 0x22,
    sustainRelease: 0x88,
    pulseWidth: 0x0800,
  },
  {
    label: "Voice 2",
    base: 0x07,
    waveform: 0x40,
    attackDecay: 0x12,
    sustainRelease: 0xb8,
    pulseWidth: 0x0900,
  },
  {
    label: "Voice 3",
    base: 0x0e,
    waveform: 0x10,
    attackDecay: 0x18,
    sustainRelease: 0xa6,
    pulseWidth: 0x0800,
  },
];

const DEFAULT_PATTERN = [
  ["C-3", "---", "C-3", "---", "G-2", "---", "C-3", "---", "A#2", "---", "G-2", "---", "F-2", "---", "G-2", "---"],
  ["E-4", "---", "G-4", "---", "D-4", "---", "E-4", "---", "F-4", "---", "D-4", "---", "C-4", "---", "D-4", "---"],
  ["C-5", "G-4", "E-4", "G-4", "A#4", "F-4", "D-4", "F-4", "A-4", "E-4", "C-4", "E-4", "G-4", "D-4", "B-3", "D-4"],
];

const dom = {
  trackerGrid: document.querySelector("#trackerGrid"),
  playButton: document.querySelector("#playButton"),
  stopButton: document.querySelector("#stopButton"),
  bpmInput: document.querySelector("#bpmInput"),
  modelSelect: document.querySelector("#modelSelect"),
  filterSelect: document.querySelector("#filterSelect"),
  altTriangle: document.querySelector("#altTriangle"),
  altSaw: document.querySelector("#altSaw"),
  altPulse: document.querySelector("#altPulse"),
  altNoise: document.querySelector("#altNoise"),
  statusText: document.querySelector("#statusText"),
  sampleRateText: document.querySelector("#sampleRateText"),
  queueText: document.querySelector("#queueText"),
  dropText: document.querySelector("#dropText"),
  errorText: document.querySelector("#errorText"),
};

const state = {
  audioContext: null,
  workletNode: null,
  ready: false,
  isPlaying: false,
  sampleRate: 48000,
  startContextTime: 0,
  lastScheduledSample: 0,
  schedulerId: 0,
  animationFrameId: 0,
  metrics: {
    pendingEvents: 0,
    droppedWrites: 0,
  },
};

function makeTrackerGrid() {
  dom.trackerGrid.innerHTML = "";
  const fragment = document.createDocumentFragment();

  const corner = document.createElement("div");
  corner.className = "grid-head";
  corner.textContent = "Channel";
  fragment.append(corner);

  for (let step = 0; step < TRACK_STEPS; step += 1) {
    const head = document.createElement("div");
    head.className = "grid-head";
    head.textContent = `${step + 1}`.padStart(2, "0");
    fragment.append(head);
  }

  for (let channel = 0; channel < CHANNELS; channel += 1) {
    const label = document.createElement("div");
    label.className = "channel-label";
    label.innerHTML = `<span>${VOICES[channel].label}</span><span>${["SAW", "PUL", "TRI"][channel]}</span>`;
    fragment.append(label);

    for (let step = 0; step < TRACK_STEPS; step += 1) {
      const input = document.createElement("input");
      input.className = "step-input";
      input.type = "text";
      input.maxLength = 3;
      input.autocapitalize = "characters";
      input.spellcheck = false;
      input.value = DEFAULT_PATTERN[channel][step];
      input.dataset.channel = `${channel}`;
      input.dataset.step = `${step}`;
      input.addEventListener("change", () => {
        input.value = normalizeNoteToken(input.value);
        if (state.isPlaying) {
          restartTransport();
        }
      });
      fragment.append(input);
    }
  }

  dom.trackerGrid.append(fragment);
}

function normalizeNoteToken(value) {
  const upper = value.trim().toUpperCase();
  if (upper === "" || upper === "---") {
    return "---";
  }

  const compact = upper.replace(/\s+/g, "");
  const match = compact.match(/^([A-G])([#-]?)(\d)$/);
  if (!match) {
    return "---";
  }

  const accidental = match[2] === "#" ? "#" : "-";
  return `${match[1]}${accidental}${match[3]}`;
}

function parseNoteToken(token) {
  const normalized = normalizeNoteToken(token);
  if (normalized === "---") {
    return null;
  }

  const noteName = normalized.slice(0, 2);
  const octave = Number.parseInt(normalized.slice(2), 10);
  const semitoneTable = {
    "C-": 0,
    "C#": 1,
    "D-": 2,
    "D#": 3,
    "E-": 4,
    "F-": 5,
    "F#": 6,
    "G-": 7,
    "G#": 8,
    "A-": 9,
    "A#": 10,
    "B-": 11,
  };

  const semitone = semitoneTable[noteName];
  if (semitone === undefined) {
    return null;
  }

  return (octave + 1) * 12 + semitone;
}

function midiToSidFrequency(midiNote) {
  const noteHz = 440 * 2 ** ((midiNote - 69) / 12);
  return Math.max(0, Math.min(65535, Math.round((noteHz * 16777216) / SID_CLOCK_HZ)));
}

function getPatternMatrix() {
  const pattern = Array.from({ length: CHANNELS }, () => Array(TRACK_STEPS).fill("---"));
  for (const input of dom.trackerGrid.querySelectorAll(".step-input")) {
    const channel = Number.parseInt(input.dataset.channel, 10);
    const step = Number.parseInt(input.dataset.step, 10);
    pattern[channel][step] = normalizeNoteToken(input.value);
  }
  return pattern;
}

function computeWaveformAlternates() {
  let alternates = 0;
  if (dom.altTriangle.checked) {
    alternates |= TESID_WAVEFORM_ALT_TRIANGLE_NES;
  }
  if (dom.altSaw.checked) {
    alternates |= TESID_WAVEFORM_ALT_SAW_SINE;
  }
  if (dom.altPulse.checked) {
    alternates |= TESID_WAVEFORM_ALT_SQUARE_BIG;
  }
  if (dom.altNoise.checked) {
    alternates |= TESID_WAVEFORM_ALT_NOISE_NES;
  }
  return alternates;
}

function postConfig() {
  if (!state.workletNode) {
    return;
  }

  state.workletNode.port.postMessage({
    type: "config",
    model: Number.parseInt(dom.modelSelect.value, 10),
    filterMode: Number.parseInt(dom.filterSelect.value, 10),
    waveformAlternates: computeWaveformAlternates(),
  });
}

function buildBarEvents(barStartSample) {
  const bpm = Number.parseFloat(dom.bpmInput.value) || 132;
  const sampleRate = state.sampleRate;
  const pattern = getPatternMatrix();
  const samplesPerBeat = (sampleRate * 60) / bpm;
  const samplesPerStep = Math.max(1, Math.round(samplesPerBeat / 4));
  const gateLength = Math.max(1, Math.floor(samplesPerStep * 0.82));

  const events = [];
  events.push({ time: barStartSample, addr: 0x18, value: 0x0f });

  for (const voice of VOICES) {
    events.push({ time: barStartSample, addr: voice.base + 2, value: voice.pulseWidth & 0xff });
    events.push({ time: barStartSample, addr: voice.base + 3, value: (voice.pulseWidth >> 8) & 0x0f });
    events.push({ time: barStartSample, addr: voice.base + 5, value: voice.attackDecay });
    events.push({ time: barStartSample, addr: voice.base + 6, value: voice.sustainRelease });
    events.push({ time: barStartSample, addr: voice.base + 4, value: voice.waveform });
  }

  for (let channel = 0; channel < CHANNELS; channel += 1) {
    const voice = VOICES[channel];
    for (let step = 0; step < TRACK_STEPS; step += 1) {
      const stepStart = barStartSample + step * samplesPerStep;
      const midiNote = parseNoteToken(pattern[channel][step]);

      if (midiNote === null) {
        events.push({ time: stepStart, addr: voice.base + 4, value: voice.waveform });
        continue;
      }

      const sidFrequency = midiToSidFrequency(midiNote);
      const gateOffTime = stepStart + gateLength;

      events.push({ time: stepStart, addr: voice.base + 4, value: voice.waveform });
      events.push({ time: stepStart, addr: voice.base + 0, value: sidFrequency & 0xff });
      events.push({ time: stepStart, addr: voice.base + 1, value: (sidFrequency >> 8) & 0xff });
      events.push({ time: stepStart, addr: voice.base + 4, value: voice.waveform | 0x01 });
      events.push({ time: gateOffTime, addr: voice.base + 4, value: voice.waveform });
    }
  }

  events.sort((left, right) => {
    if (left.time !== right.time) {
      return left.time - right.time;
    }
    return left.addr - right.addr;
  });

  return { events, samplesPerStep };
}

function sendScheduledEvents(events) {
  if (!state.workletNode || events.length === 0) {
    return;
  }

  const times = new Uint32Array(events.length);
  const addrs = new Uint8Array(events.length);
  const values = new Uint8Array(events.length);

  for (let i = 0; i < events.length; i += 1) {
    times[i] = events[i].time >>> 0;
    addrs[i] = events[i].addr & 0xff;
    values[i] = events[i].value & 0xff;
  }

  state.workletNode.port.postMessage(
    {
      type: "schedule",
      count: events.length,
      times,
      addrs,
      values,
    },
    [times.buffer, addrs.buffer, values.buffer],
  );
}

function scheduleAhead() {
  if (!state.isPlaying) {
    return;
  }

  const bpm = Number.parseFloat(dom.bpmInput.value) || 132;
  const samplesPerBeat = (state.sampleRate * 60) / bpm;
  const samplesPerStep = Math.max(1, Math.round(samplesPerBeat / 4));
  const barLength = samplesPerStep * TRACK_STEPS;
  const elapsedSeconds = Math.max(0, state.audioContext.currentTime - state.startContextTime);
  const consumedSamples = Math.floor(elapsedSeconds * state.sampleRate);
  const scheduleTarget = consumedSamples + barLength * SAMPLE_LOOKAHEAD_BARS;

  while (state.lastScheduledSample < scheduleTarget) {
    const { events } = buildBarEvents(state.lastScheduledSample);
    sendScheduledEvents(events);
    state.lastScheduledSample += barLength;
  }

  state.workletNode.port.postMessage({ type: "metrics" });
}

function updatePlayhead() {
  if (!state.isPlaying) {
    dom.trackerGrid.querySelectorAll(".step-input.active").forEach((input) => {
      input.classList.remove("active");
    });
    state.animationFrameId = 0;
    return;
  }

  const bpm = Number.parseFloat(dom.bpmInput.value) || 132;
  const samplesPerBeat = (state.sampleRate * 60) / bpm;
  const samplesPerStep = Math.max(1, Math.round(samplesPerBeat / 4));
  const elapsedSeconds = Math.max(0, state.audioContext.currentTime - state.startContextTime);
  const consumedSamples = Math.floor(elapsedSeconds * state.sampleRate);
  const activeStep = Math.floor(consumedSamples / samplesPerStep) % TRACK_STEPS;

  for (const input of dom.trackerGrid.querySelectorAll(".step-input")) {
    const step = Number.parseInt(input.dataset.step, 10);
    input.classList.toggle("active", step === activeStep);
  }

  state.animationFrameId = window.requestAnimationFrame(updatePlayhead);
}

function refreshStatus() {
  dom.queueText.textContent = `Queued events: ${state.metrics.pendingEvents}`;
  dom.dropText.textContent = `Dropped SID writes: ${state.metrics.droppedWrites}`;
}

async function ensureAudioEngine() {
  if (state.ready) {
    return;
  }

  if (!state.audioContext) {
    state.audioContext = new AudioContext({ latencyHint: "interactive" });
    state.sampleRate = state.audioContext.sampleRate;
    dom.sampleRateText.textContent = `Sample rate: ${state.sampleRate}`;
  }

  if (!state.workletNode) {
    await state.audioContext.audioWorklet.addModule(
      new URL("../wasm/dist/sid-worklet.js", import.meta.url),
    );

    state.workletNode = new AudioWorkletNode(state.audioContext, "sid-tracker-worklet", {
      numberOfOutputs: 1,
      outputChannelCount: [1],
      processorOptions: {
        maxBufferFrames: 256,
      },
    });

    state.workletNode.connect(state.audioContext.destination);

    state.workletNode.port.onmessage = (event) => {
      const { data } = event;
      if (data.type === "ready") {
        state.ready = true;
        dom.statusText.textContent = "AudioWorklet and WASM engine are ready.";
        dom.playButton.disabled = false;
        postConfig();
      } else if (data.type === "metrics") {
        state.metrics.pendingEvents = data.pendingEvents;
        state.metrics.droppedWrites = data.droppedWrites;
        refreshStatus();
      } else if (data.type === "error") {
        dom.errorText.textContent = data.message;
      }
    };
  }
}

async function startTransport() {
  dom.errorText.textContent = "";
  await ensureAudioEngine();
  await state.audioContext.resume();

  if (!state.ready) {
    return;
  }

  state.workletNode.port.postMessage({ type: "reset" });
  postConfig();

  state.isPlaying = true;
  state.lastScheduledSample = 0;
  state.startContextTime = state.audioContext.currentTime;
  scheduleAhead();

  window.clearInterval(state.schedulerId);
  state.schedulerId = window.setInterval(scheduleAhead, SCHEDULER_INTERVAL_MS);

  if (state.animationFrameId === 0) {
    state.animationFrameId = window.requestAnimationFrame(updatePlayhead);
  }

  dom.playButton.disabled = true;
  dom.stopButton.disabled = false;
  dom.statusText.textContent = "Sequencer running with sample-timestamped SID writes.";
}

function stopTransport() {
  if (state.workletNode) {
    state.workletNode.port.postMessage({ type: "stop" });
  }

  state.isPlaying = false;
  state.lastScheduledSample = 0;
  window.clearInterval(state.schedulerId);
  state.schedulerId = 0;
  state.metrics.pendingEvents = 0;
  refreshStatus();
  dom.playButton.disabled = !state.ready;
  dom.stopButton.disabled = true;
  dom.statusText.textContent = "Sequencer stopped.";
}

async function restartTransport() {
  if (!state.isPlaying) {
    postConfig();
    return;
  }

  stopTransport();
  await startTransport();
}

function bindUi() {
  dom.playButton.addEventListener("click", () => {
    startTransport().catch((error) => {
      dom.errorText.textContent =
        `Unable to start the web audio engine: ${error?.message ?? error}`;
    });
  });

  dom.stopButton.addEventListener("click", () => {
    stopTransport();
  });

  for (const element of [
    dom.bpmInput,
    dom.modelSelect,
    dom.filterSelect,
    dom.altTriangle,
    dom.altSaw,
    dom.altPulse,
    dom.altNoise,
  ]) {
    element.addEventListener("change", () => {
      restartTransport().catch((error) => {
        dom.errorText.textContent =
          `Could not reconfigure the tracker engine: ${error?.message ?? error}`;
      });
    });
  }
}

makeTrackerGrid();
bindUi();
ensureAudioEngine().catch((error) => {
  dom.statusText.textContent = "WASM engine not available yet.";
  dom.errorText.textContent =
    `Engine initialization failed: ${error?.message ?? error}`;
});
