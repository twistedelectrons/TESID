const SAMPLE_SCALE = 1 / 32768;
const DEFAULT_EVENT_CAPACITY = 32768;

class SidTrackerWorklet extends AudioWorkletProcessor {
  constructor(options) {
    super();

    this.maxBufferFrames = options.processorOptions?.maxBufferFrames ?? 256;
    this.eventCapacity = DEFAULT_EVENT_CAPACITY;
    this.eventTimes = new Uint32Array(this.eventCapacity);
    this.eventAddrs = new Uint8Array(this.eventCapacity);
    this.eventValues = new Uint8Array(this.eventCapacity);
    this.eventHead = 0;
    this.eventTail = 0;
    this.sampleCounter = 0;
    this.running = false;
    this.ready = false;
    this.pendingConfig = {
      model: 1,
      filterMode: 0,
      waveformAlternates: 0,
    };

    this.port.onmessage = (event) => {
      this.handleMessage(event.data);
    };

    SidTrackerWorklet.modulePromise()
      .then((module) => {
        this.module = module;
        this.sampleBufferPtr = module._malloc(this.maxBufferFrames * Int16Array.BYTES_PER_ELEMENT);
        this.sampleBuffer = new Int16Array(
          module.HEAP16.buffer,
          this.sampleBufferPtr,
          this.maxBufferFrames,
        );
        module._sid_init(sampleRate);
        this.applyConfig();
        this.ready = true;
        this.port.postMessage({ type: "ready" });
      })
      .catch(() => {
        this.port.postMessage({
          type: "error",
          message: "Failed to initialize the WASM SID engine.",
        });
      });
  }

  static modulePromise() {
    if (!SidTrackerWorklet.sharedModulePromise) {
      SidTrackerWorklet.sharedModulePromise = new Promise((resolve, reject) => {
        if (Module && Module.HEAP16 && typeof Module._sid_init === "function") {
          resolve(Module);
          return;
        }

        const previousAbort = Module.onAbort;
        const previousInit = Module.onRuntimeInitialized;

        Module.onAbort = (reason) => {
          if (typeof previousAbort === "function") {
            previousAbort(reason);
          }
          reject(new Error(String(reason ?? "WASM abort")));
        };

        Module.onRuntimeInitialized = () => {
          if (typeof previousInit === "function") {
            previousInit();
          }
          resolve(Module);
        };
      });
    }

    return SidTrackerWorklet.sharedModulePromise;
  }

  handleMessage(message) {
    if (message.type === "config") {
      this.pendingConfig = {
        model: message.model,
        filterMode: message.filterMode,
        waveformAlternates: message.waveformAlternates,
      };
      this.applyConfig();
      return;
    }

    if (message.type === "reset") {
      this.resetTransport();
      this.running = true;
      return;
    }

    if (message.type === "stop") {
      this.running = false;
      this.resetTransport();
      return;
    }

    if (message.type === "schedule") {
      this.enqueueEvents(message.times, message.addrs, message.values, message.count);
      return;
    }

    if (message.type === "metrics") {
      this.port.postMessage({
        type: "metrics",
        pendingEvents: this.pendingEventCount(),
        droppedWrites: this.module ? this.module._sid_dropped_writes() : 0,
      });
    }
  }

  applyConfig() {
    if (!this.ready && !this.module) {
      return;
    }

    this.module._sid_set_model(this.pendingConfig.model);
    this.module._sid_set_filter_mode(this.pendingConfig.filterMode);
    this.module._sid_set_waveform_alternates(this.pendingConfig.waveformAlternates);
  }

  resetTransport() {
    this.eventHead = 0;
    this.eventTail = 0;
    this.sampleCounter = 0;
    if (this.module) {
      this.module._sid_reset();
      this.applyConfig();
    }
  }

  enqueueEvents(times, addrs, values, count) {
    for (let i = 0; i < count; i += 1) {
      const nextTail = (this.eventTail + 1) % this.eventCapacity;
      if (nextTail === this.eventHead) {
        this.port.postMessage({
          type: "error",
          message: "Event queue overflow in AudioWorklet.",
        });
        return;
      }

      this.eventTimes[this.eventTail] = times[i];
      this.eventAddrs[this.eventTail] = addrs[i];
      this.eventValues[this.eventTail] = values[i];
      this.eventTail = nextTail;
    }
  }

  pendingEventCount() {
    if (this.eventTail >= this.eventHead) {
      return this.eventTail - this.eventHead;
    }
    return this.eventCapacity - this.eventHead + this.eventTail;
  }

  applyEventsAt(sampleTime) {
    while (this.eventHead !== this.eventTail) {
      const eventTime = this.eventTimes[this.eventHead];
      if (eventTime > sampleTime) {
        break;
      }

      this.module._sid_write(this.eventAddrs[this.eventHead], this.eventValues[this.eventHead]);
      this.eventHead = (this.eventHead + 1) % this.eventCapacity;
    }
  }

  nextEventTime() {
    if (this.eventHead === this.eventTail) {
      return null;
    }
    return this.eventTimes[this.eventHead];
  }

  process(inputs, outputs) {
    const channel = outputs[0][0];
    channel.fill(0);

    if (!this.ready || !this.running || !this.module) {
      return true;
    }

    const frames = channel.length;
    let written = 0;

    while (written < frames) {
      const currentSampleTime = this.sampleCounter + written;
      this.applyEventsAt(currentSampleTime);

      const nextEventTime = this.nextEventTime();
      let span = frames - written;
      if (nextEventTime !== null && nextEventTime > currentSampleTime) {
        span = Math.min(span, nextEventTime - currentSampleTime);
      }

      if (span <= 0) {
        span = 1;
      }

      this.module._sid_process(this.sampleBufferPtr, span);
      for (let i = 0; i < span; i += 1) {
        channel[written + i] = this.sampleBuffer[i] * SAMPLE_SCALE;
      }
      written += span;
    }

    this.sampleCounter += frames;
    return true;
  }
}

registerProcessor("sid-tracker-worklet", SidTrackerWorklet);
