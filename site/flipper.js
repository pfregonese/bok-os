/* Plays the real Bok OS UI, compiled to WebAssembly (tools/web/web.c), on <canvas> elements. */
(() => {
  const BUTTONS = { up: 0, down: 1, left: 2, right: 3, ok: 4, back: 5 };
  const KEYS = { ArrowUp: "up", ArrowDown: "down", ArrowLeft: "left", ArrowRight: "right", Enter: "ok", Escape: "back" };
  const RUNNING = 0, OFF = 1, RESTART = 2, UPDATE = 3;
  const calm = matchMedia("(prefers-reduced-motion: reduce)");
  const INK = [0x14, 0x0a, 0x00], ORANGE = [0xff, 0x8c, 0x14], CREAM = [0xff, 0xf4, 0xe3];
  const mix = (a, b, t) => a.map((v, i) => Math.round(v + (b[i] - v) * t));

  /* ---- sound: off until asked for ---- */
  let audio = null;
  function playTune(audio, memory, ptr, volume) {
    if (!audio) return;
    const notes = new Uint16Array(memory.buffer, ptr, 64);
    let at = audio.currentTime;
    for (let i = 0; i < 64 && notes[i + 1]; i += 2) {
      const length = notes[i + 1] / 1000;
      if (notes[i]) {
        const osc = audio.createOscillator(), gain = audio.createGain();
        osc.type = "square";
        osc.frequency.value = notes[i];
        gain.gain.value = 0.015 * volume;
        osc.connect(gain).connect(audio.destination);
        osc.start(at);
        osc.stop(at + length);
      }
      at += length;
    }
  }

  const machines = [];

  class Machine {
    constructor(module, canvas, options) {
      Object.assign(this, { module, canvas, options });
      this.ctx = canvas.getContext("2d");
      this.image = this.ctx.createImageData(128, 64);
      this.visible = false;
      this.awakeUntil = 0;
      this.pressedAt = {};
      new IntersectionObserver(([e]) => { this.visible = e.isIntersecting; }).observe(canvas);
      machines.push(this);
    }

    /* A fresh start, as after a power cycle. */
    start(splash) {
      const held = this.held || {};
      const instance = new WebAssembly.Instance(this.module, {
        env: {
          tune: (ptr, volume) => this.options.audio && playTune(this.options.audio(), this.wasm.memory, ptr, volume),
          buzz: (ms) => this.options.onBuzz && this.options.onBuzz(ms),
        },
      });
      this.wasm = instance.exports;
      const t = new Date();
      this.wasm.clock(t.getFullYear(), t.getMonth() + 1, t.getDate(), this.options.hour ?? t.getHours(), t.getMinutes(), t.getSeconds());
      if (this.options.battery) this.wasm.battery(...this.options.battery);
      for (const name in held) if (held[name]) this.wasm.press(BUTTONS[name], 1);
      this.wasm.start(Math.floor(Math.random() * 1e6), splash && !calm.matches ? 1 : 0, calm.matches ? 1 : 0);
      this.state = RUNNING;
      this.index = 0;
      this.booting = this.wasm.frames() > 0;
      if (!this.booting) this.advance();
      this.offset = performance.now() - this.wasm.frame_ms(0);
      this.draw(0);
      this.options.onState && this.options.onState(RUNNING);
    }

    /* One pass of the firmware's GUI loop. */
    advance() {
      try {
        this.wasm.step();
      } catch (trap) { /* "restart" and "update mode" never return */ }
      this.index = 0;
      this.state = this.wasm.state();
    }

    tick(now) {
      if (!this.visible || this.state !== RUNNING && this.index >= this.wasm.frames() && this.settled) return;
      if (calm.matches && now > this.awakeUntil && !this.focused) { this.offset = null; return; }
      const end = () => this.index >= this.wasm.frames();
      if (this.offset === null || now - this.offset - this.wasm.now() > 300) { /* was paused: don't race to catch up */
        this.offset = now - (end() ? this.wasm.now() : this.wasm.frame_ms(this.index));
      }
      let show = -1;
      for (let guard = 0; guard < 12; guard++) {
        const time = now - this.offset;
        while (!end() && this.wasm.frame_ms(this.index) <= time) show = this.index++;
        if (!end() || time < this.wasm.now()) break;
        if (show >= 0) { this.draw(show); show = -1; }
        this.booting = false;
        if (this.state !== RUNNING) return this.settle();
        this.advance();
      }
      if (show >= 0) this.draw(show);
    }

    settle() {
      if (this.state === RESTART) return this.start(true);
      this.settled = true;
      this.ctx.fillStyle = "#6B4A2B"; /* no backlight */
      this.ctx.fillRect(0, 0, 128, 64);
      this.options.onState && this.options.onState(this.state);
    }

    draw(i) {
      const fb = new Uint8Array(this.wasm.memory.buffer, this.wasm.frame_fb(i), 1024);
      const light = this.wasm.backlight(), normal = 178;
      const paper = light <= normal ? mix([0x6b, 0x4a, 0x2b], ORANGE, 0.25 + 0.75 * light / normal) : mix(ORANGE, CREAM, (light - normal) / 400);
      const px = this.image.data;
      for (let y = 0, o = 0; y < 64; y++) {
        for (let x = 0; x < 128; x++, o += 4) {
          const c = fb[(y >> 3) * 128 + x] >> (y & 7) & 1 ? INK : paper;
          px[o] = c[0]; px[o + 1] = c[1]; px[o + 2] = c[2]; px[o + 3] = 255;
        }
      }
      this.ctx.putImageData(this.image, 0, 0);
    }

    press(name) {
      this.held = this.held || {};
      if (this.held[name]) return;
      this.held[name] = true;
      this.pressedAt[name] = performance.now();
      this.awakeUntil = performance.now() + 5000;
      if (this.state !== RUNNING) {
        if (this.settled && (this.state === UPDATE || name === "back")) { this.settled = false; this.start(true); }
        return;
      }
      if (this.booting) { /* OK skips the startup animation, as on the device */
        if (name === "ok") this.index = this.wasm.frames();
        this.offset = performance.now() - this.wasm.now();
        if (name === "ok") this.held[name] = false;
        if (name !== "ok") this.offset = performance.now() - this.wasm.frame_ms(Math.min(this.index, this.wasm.frames() - 1));
        return;
      }
      this.wasm.press(BUTTONS[name], 1);
    }

    release(name) {
      if (!this.held || !this.held[name]) return;
      /* Very quick taps still need to last long enough to be noticed. */
      const wait = Math.max(0, 70 - (performance.now() - this.pressedAt[name]));
      setTimeout(() => { this.held[name] = false; this.wasm.press(BUTTONS[name], 0); }, wait);
    }

    tap(name) {
      this.press(name);
      this.release(name);
    }
  }

  function loop(now) {
    if (!document.hidden) for (const m of machines) m.tick(now);
    requestAnimationFrame(loop);
  }

  /* ---- the playable Flipper ---- */
  function setUpFlipper(module) {
    const flipper = document.getElementById("flipper"), status = document.getElementById("status");
    const buttons = Object.fromEntries([...flipper.querySelectorAll("[data-button]")].map((b) => [b.dataset.button, b]));
    const messages = {
      [RUNNING]: "",
      [OFF]: "It's off. Press Back to turn it on.",
      [UPDATE]: "Update mode: a real Flipper waits here for new firmware. Press any button to restart.",
    };
    const m = new Machine(module, document.getElementById("screen"), {
      audio: () => audio,
      onState: (s) => { status.textContent = messages[s] || ""; },
      onBuzz: (ms) => {
        if (calm.matches || ms < 18) return;
        flipper.classList.remove("buzz");
        void flipper.offsetWidth;
        flipper.classList.add("buzz");
      },
    });
    const press = (name) => { buttons[name].classList.add("down"); m.press(name); };
    const release = (name) => { buttons[name].classList.remove("down"); m.release(name); };
    const releaseAll = () => Object.keys(BUTTONS).forEach(release);

    for (const name in buttons) {
      const b = buttons[name];
      b.addEventListener("pointerdown", (e) => {
        if (e.button) return;
        e.preventDefault();
        b.setPointerCapture(e.pointerId);
        flipper.focus({ preventScroll: true });
        press(name);
      });
      for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) b.addEventListener(type, () => release(name));
      b.addEventListener("click", (e) => { if (e.detail === 0) m.tap(name); }); /* assistive technology */
    }
    flipper.addEventListener("contextmenu", (e) => e.preventDefault()); /* holding a button on a touch screen */
    flipper.addEventListener("pointerdown", () => flipper.focus({ preventScroll: true }));
    flipper.addEventListener("focus", () => { m.focused = true; });
    flipper.addEventListener("blur", () => { m.focused = false; releaseAll(); });

    document.addEventListener("keydown", (e) => {
      const name = KEYS[e.key];
      if (!name || e.metaKey || e.ctrlKey || e.altKey) return;
      const focused = document.activeElement === flipper;
      /* With nothing else focused, keys that don't scroll the page go to the Flipper too. */
      const spare = document.activeElement === document.body && m.visible && name !== "up" && name !== "down";
      if (!focused && !spare) return;
      e.preventDefault();
      if (!focused) flipper.focus({ preventScroll: true });
      if (!e.repeat) press(name);
    });
    document.addEventListener("keyup", (e) => { if (KEYS[e.key]) release(KEYS[e.key]); });

    document.getElementById("try").addEventListener("click", (e) => {
      e.preventDefault();
      flipper.scrollIntoView({ block: "center", behavior: calm.matches ? "auto" : "smooth" });
      flipper.focus({ preventScroll: true });
    });
    const sound = document.getElementById("sound");
    sound.hidden = false;
    sound.addEventListener("click", () => {
      if (audio) { audio.close(); audio = null; } else { audio = new AudioContext(); }
      sound.setAttribute("aria-pressed", String(!!audio));
      sound.textContent = audio ? "Sound is on" : "Sound is off";
    });
    m.start(true);
    return m;
  }

  /* ---- the other hens ---- */
  function setUpHens(module) {
    const make = (id, options) => {
      const m = new Machine(module, document.getElementById(id), options);
      m.start(false);
      return m;
    };
    const feed = make("hen-day", { hour: 14, battery: [82, -96] });
    document.getElementById("feed").addEventListener("click", () => feed.tap("down"));
    const night = make("hen-night", { hour: 22, battery: [64, -96] });
    document.getElementById("wake").addEventListener("click", () => night.tap("up"));
    let voice = null; /* this button asks for sound, so it doesn't need the switch above */
    const talk = make("hen-talk", { hour: 14, battery: [82, -96], audio: () => voice });
    document.getElementById("talk").addEventListener("click", () => {
      voice ||= new AudioContext();
      voice.resume();
      talk.tap("up");
    });
    const low = make("hen-low", { hour: 14, battery: [9, -96] });
    const plug = document.getElementById("plug");
    let charging = false;
    plug.addEventListener("click", () => {
      charging = !charging;
      low.awakeUntil = performance.now() + 6000;
      low.wasm.battery(9, charging ? 400 : -96);
      plug.textContent = charging ? "Unplug her" : "Plug her in";
    });
  }

  for (const b of document.querySelectorAll("[data-copy]")) {
    b.hidden = !navigator.clipboard;
    b.addEventListener("click", async () => {
      await navigator.clipboard.writeText(document.getElementById(b.dataset.copy).textContent);
      b.textContent = "Copied";
      setTimeout(() => { b.textContent = "Copy"; }, 1600);
    });
  }

  fetch("bokos.wasm")
    .then((r) => { if (!r.ok) throw new Error(r.status); return r.arrayBuffer(); })
    .then((bytes) => WebAssembly.compile(bytes))
    .then((module) => {
      window.bok = setUpFlipper(module);
      setUpHens(module);
      document.documentElement.classList.add("live");
      requestAnimationFrame(loop);
    })
    .catch(() => { /* the still pictures stay, and the page works without it */
      document.getElementById("status").textContent = "The playable version couldn't load in this browser, so here's a still picture.";
    });
})();
