/*
 * Installs Bok OS from the browser. The Flipper's chip has a permanent "update mode" (ST's USB
 * bootloader, in ROM) which speaks DfuSe: this file is that protocol over WebUSB, plus the
 * steps on the page. Nothing leaves the computer: the backup goes straight to a file.
 */
(() => {
  const BASE = 0x08000000, PAGE = 4096;
  const LIMIT = 880640; /* the Bluetooth chip's protected area starts here: never read or written */
  const CHIP = /0x08000000\/256\*0?4K/; /* how the Flipper's bootloader describes its storage */
  const $ = (id) => document.getElementById(id);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

  class Problem extends Error {}

  /* ---- ST DfuSe (application note AN3156) ---- */
  const IDLE = 2, BUSY = 4, ERROR = 10;

  class Dfu {
    static async choose() {
      const device = await navigator.usb.requestDevice({ filters: [{ vendorId: 0x0483, productId: 0xdf11 }] });
      const dfu = new Dfu();
      dfu.device = device;
      try {
        await device.open();
        if (!device.configuration) await device.selectConfiguration(1);
        await device.claimInterface(0);
        await device.selectAlternateInterface(0, 0);
      } catch (e) {
        throw new Problem(blocked());
      }
      await dfu.describe();
      await dfu.idle();
      return dfu;
    }

    /* Which chip is it, and how much does it take at once? */
    async describe() {
      const get = async (value, index, length) => {
        const r = await this.device.controlTransferIn({ requestType: "standard", recipient: "device", request: 6, value, index }, length);
        return new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength);
      };
      const head = await get(0x0200, 0, 9), config = await get(0x0200, 0, head[2] | head[3] << 8);
      let name = 0, seen = false;
      this.size = 0;
      for (let at = 0; at + 1 < config.length && config[at]; at += config[at]) {
        if (config[at + 1] === 4 && !seen) { name = config[at + 8]; seen = true; }
        if (config[at + 1] === 0x21) this.size = config[at + 5] | config[at + 6] << 8;
      }
      const text = new TextDecoder("utf-16le").decode((await get(0x0300 | name, 0x0409, 255)).slice(2));
      if (!CHIP.test(text)) throw new Problem("That's a different device, not a Flipper Zero. Nothing was changed.");
      if (this.size < 64 || this.size > PAGE || PAGE % this.size) throw new Problem("The Flipper answered in a way this page doesn't understand. Nothing was changed.");
    }

    out(request, value, data) {
      return this.device.controlTransferOut({ requestType: "class", recipient: "interface", request, value, index: 0 }, data);
    }

    async status() {
      const r = await this.device.controlTransferIn({ requestType: "class", recipient: "interface", request: 3, value: 0, index: 0 }, 6);
      if (r.status !== "ok" || r.data.byteLength < 6) throw new Problem("The Flipper stopped answering.");
      return { code: r.data.getUint8(0), wait: r.data.getUint8(1) | r.data.getUint8(2) << 8 | r.data.getUint8(3) << 16, state: r.data.getUint8(4) };
    }

    async idle() {
      for (let tries = 0; tries < 6; tries++) {
        const s = await this.status();
        if (s.state === IDLE) return;
        await this.out(s.state === ERROR ? 4 : 6, 0);
      }
      throw new Problem("The Flipper is stuck. Restart it in update mode and try again.");
    }

    /* Every command and block runs when its status is first asked for. */
    async send(block, data) {
      const sent = await this.out(1, block, data);
      if (sent.status !== "ok") throw new Problem("The Flipper refused some data.");
      for (;;) {
        const s = await this.status();
        if (s.code !== 0 || s.state === ERROR) throw new Problem(`The Flipper reported a storage error (${s.code}).`);
        if (s.state !== BUSY) return;
        await sleep(Math.min(s.wait, 2000));
      }
    }

    command(code, offset) {
      if (offset < 0 || offset >= LIMIT) throw new Error("outside the allowed area");
      const a = BASE + offset;
      return this.send(0, new Uint8Array([code, a & 255, a >> 8 & 255, a >> 16 & 255, a >>> 24]));
    }

    erase(offset) { return this.command(0x41, offset); }

    async write(offset, bytes) {
      if (offset + bytes.length > LIMIT) throw new Error("outside the allowed area");
      for (let at = 0; at < bytes.length; at += this.size) {
        await this.command(0x21, offset + at);
        await this.send(2, bytes.slice(at, at + this.size));
      }
    }

    async read(length, progress) {
      if (length > LIMIT) throw new Error("outside the allowed area");
      await this.idle();
      await this.command(0x21, 0);
      await this.idle();
      const all = new Uint8Array(length);
      for (let at = 0, block = 2; at < length; block++) {
        const want = Math.min(this.size, length - at);
        const r = await this.device.controlTransferIn({ requestType: "class", recipient: "interface", request: 2, value: block, index: 0 }, want);
        if (r.status !== "ok" || r.data.byteLength !== want) throw new Problem("The Flipper stopped sending.");
        all.set(new Uint8Array(r.data.buffer, r.data.byteOffset, want), at);
        at += want;
        progress(at / length);
      }
      await this.idle();
      return all;
    }

    /* Writes an image and reads it back. The first page goes last, so a half-finished install
     * never looks like something that could start. */
    async install(image, progress) {
      const pages = Math.ceil(image.length / PAGE);
      const padded = new Uint8Array(pages * PAGE).fill(0xff);
      padded.set(image);
      await this.idle();
      await this.erase(0);
      for (let i = 1; i <= pages; i++) {
        const at = (i % pages) * PAGE, page = padded.subarray(at, at + PAGE);
        if (at) await this.erase(at);
        if (page.some((b) => b !== 0xff)) await this.write(at, page);
        progress("Writing", i / pages);
      }
      const back = await this.read(padded.length, (f) => progress("Checking", f));
      if (back.some((b, i) => b !== padded[i])) throw new Problem("The check found a difference.");
    }

    /* Leaves update mode and starts what was installed. It disconnects at once, so errors here
     * are expected. */
    async start() {
      try {
        await this.command(0x21, 0);
        await this.out(1, 2);
        await this.status();
      } catch (e) { /* gone already */ }
      try { await this.device.close(); } catch (e) { /* the same */ }
    }
  }

  /* ---- images ---- */

  /* What's wrong with this firmware, or "". The same rules as tools/check_backup.py. */
  function problemWith(image, size) {
    if (image.length !== size) return `it's ${image.length.toLocaleString("en")} bytes, and should be ${size.toLocaleString("en")}`;
    const v = new DataView(image.buffer, image.byteOffset, image.byteLength);
    const stack = v.getUint32(0, true), entry = v.getUint32(4, true), start = entry - 1 - BASE;
    if (stack <= 0x20000000 || stack > 0x20040000 || stack % 4) return "it doesn't begin like firmware";
    if (!(entry & 1) || start < 0 || start + 16 > size) return "it doesn't begin like firmware";
    const code = image.subarray(start, start + 16);
    if (code.every((b) => b === 0xff) || code.every((b) => b === 0)) return "part of it is missing";
    return "";
  }

  const isBok = (image) => new TextDecoder("latin1").decode(image).includes("Bok OS");

  async function download() {
    const fresh = { cache: "no-store" };
    const about = await (await fetch("firmware/bokos.json", fresh)).json();
    const image = new Uint8Array(await (await fetch("firmware/bokos.bin", fresh)).arrayBuffer());
    const hash = [...new Uint8Array(await crypto.subtle.digest("SHA-256", image))].map((b) => b.toString(16).padStart(2, "0")).join("");
    if (hash !== about.sha256 || problemWith(image, about.size)) throw new Problem("The download arrived damaged. Reload the page and try again.");
    return image;
  }

  /* ---- a Flipper that's running can restart itself into update mode ---- */
  async function restartRunning() {
    const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: 0x0483, usbProductId: 0x5740 }] });
    try {
      await port.open({ baudRate: 115200 });
    } catch (e) {
      throw new Problem("Another program is using the Flipper. Close qFlipper and anything else that talks to it, then try again.");
    }
    const writer = port.writable.getWriter(), reader = port.readable.getReader();
    const say = (s) => writer.write(new TextEncoder().encode(s));
    let heard = "", gone = false;
    (async () => {
      try {
        for (;;) {
          const { value, done } = await reader.read();
          if (done) break;
          heard += new TextDecoder("latin1").decode(value);
        }
      } catch (e) { /* unplugged */ }
      gone = true;
    })();
    const until = async (test, ms) => {
      for (const end = Date.now() + ms; Date.now() < end && !test(); ) await sleep(50);
      return test();
    };
    try {
      await sleep(400); /* the original firmware greets first */
      heard = "";
      await say("info\r");
      await until(() => /hen level|>: /.test(heard), 1500);
      const bok = /hen level/.test(heard);
      if (bok && /locked/.test(heard)) throw new Problem("Your Flipper is locked. Unlock it, then try again.");
      heard = "";
      await say(bok ? "update\r" : "power reboot2dfu\r");
      if (!await until(() => gone, 4000)) throw new Problem("It didn't restart. Use the buttons instead, as described above.");
    } catch (e) {
      if (!gone || e instanceof Problem) throw e;
    } finally {
      try { await reader.cancel(); } catch (e) { /* unplugged */ }
      try { reader.releaseLock(); writer.releaseLock(); await port.close(); } catch (e) { /* unplugged */ }
    }
  }

  /* ---- the page ---- */
  const system = /Windows/.test(navigator.userAgent) ? "windows" : /Linux|CrOS/.test(navigator.userAgent) ? "linux" : "mac";

  function blocked() {
    return {
      windows: "Windows wouldn't let this page use the Flipper. Install qFlipper, which brings the driver, close it, and try again.",
      linux: "Linux wouldn't let this page use the Flipper. Your account needs permission for the USB device: qFlipper's “rules install” command sets that up.",
      mac: "Couldn't open the Flipper. Close qFlipper and other programs that use it, then try again.",
    }[system];
  }

  let dfu = null, busy = false, writing = false, backedUp = false;

  function refresh() {
    $("connect").disabled = busy || !!dfu;
    $("connect").textContent = dfu ? "Connected" : "Connect";
    $("restart").disabled = busy || !!dfu;
    $("save").disabled = busy || !dfu;
    $("flash").disabled = busy || !dfu || !(backedUp || $("skip").checked);
    $("restore").disabled = busy || !dfu || !$("file").files.length;
  }

  function tell(text, kind) {
    const box = $("progress");
    box.hidden = false;
    box.className = kind || "";
    $("doing").textContent = text;
    $("bar").hidden = $("percent").hidden = kind !== "working";
  }

  let said = "";
  function progress(what, fraction) {
    $("bar").value = fraction;
    $("percent").textContent = `${Math.floor(fraction * 100)}%`;
    if (what !== said) { said = what; tell(`${what}. Keep it plugged in.`, "working"); }
  }

  /* Runs one button's work, and turns whatever goes wrong into a sentence. */
  function job(work) {
    return async () => {
      if (busy) return;
      busy = true;
      said = "";
      $("percent").textContent = "";
      refresh();
      try {
        await work();
      } catch (e) {
        if (e.name === "NotFoundError") {
          tell("No Flipper chosen. If the list was empty, it isn't in update mode yet, or the cable only charges. " +
               (system === "windows" ? "On Windows, installing qFlipper once adds the driver it needs." : ""), "bad");
        } else {
          const why = e instanceof Problem ? e.message : dfu ? "The connection was lost." : "Something went wrong.";
          tell(why + (writing ? " The install isn't finished, so the Flipper won't start normally yet. That's fixable: put it in update mode with the buttons, connect, and install again." : ""), "bad");
          if (dfu) { try { await dfu.device.close(); } catch (x) { /* gone */ } }
          dfu = null;
        }
      }
      busy = writing = false;
      refresh();
    };
  }

  const save = (bytes, name) => {
    const a = document.createElement("a");
    a.href = URL.createObjectURL(new Blob([bytes], { type: "application/octet-stream" }));
    a.download = name;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000);
  };

  async function put(image, done) {
    writing = true;
    await dfu.install(image, progress);
    writing = false;
    await dfu.start();
    dfu = null;
    tell(done, "good");
  }

  function setUp() {
    $("connect").addEventListener("click", job(async () => {
      dfu = await Dfu.choose();
      tell("Connected to your Flipper. Next, save a backup.", "good");
    }));
    $("restart").addEventListener("click", job(async () => {
      await restartRunning();
      tell("It's restarting in update mode. Give it a few seconds, then press Connect.", "good");
    }));
    $("save").addEventListener("click", job(async () => {
      const image = await dfu.read(LIMIT, (f) => progress("Saving a backup", f));
      const wrong = problemWith(image, LIMIT);
      if (wrong) throw new Problem(`What's on the Flipper doesn't look like complete firmware: ${wrong}. No backup was saved.`);
      const bok = isBok(image), name = `flipper-${bok ? "bok-os" : "backup"}-${new Date().toLocaleDateString("sv")}.bin`; /* Swedish dates are YYYY-MM-DD */
      save(image, name);
      backedUp = true;
      tell(bok ? `Saved as ${name}. This Flipper already runs Bok OS, so this isn't a copy of the original firmware.`
        : `Saved as ${name}. Check that it's in your downloads, and keep it private.`, "good");
    }));
    $("flash").addEventListener("click", job(async () => {
      tell("Downloading Bok OS.", "");
      const image = await download();
      await put(image, "Bok OS is installed and checked. An egg should be falling. If the screen stays blank, unplug it, hold Back for 30 seconds, and plug it back in.");
    }));
    $("restore").addEventListener("click", job(async () => {
      const image = new Uint8Array(await $("file").files[0].arrayBuffer());
      const wrong = problemWith(image, LIMIT);
      if (wrong) return tell(`That file isn't a complete backup: ${wrong}. Nothing was changed.`, "bad");
      await put(image, "Your backup is back, and every byte was checked. If the screen stays blank, unplug it, hold Back for 30 seconds, and plug it back in.");
    }));
    $("skip").addEventListener("change", refresh);
    $("file").addEventListener("change", refresh);
    navigator.usb.addEventListener("disconnect", (e) => {
      if (!dfu || e.device !== dfu.device || busy) return;
      dfu = null;
      tell("The Flipper was unplugged or restarted.", "bad");
      refresh();
    });
    addEventListener("beforeunload", (e) => { if (writing) e.preventDefault(); });
    if (!navigator.serial) $("restart").hidden = true;
    refresh();
  }

  fetch("firmware/bokos.json").then((r) => r.json()).then((about) => {
    $("version").textContent = `Bok OS ${about.version}, ${Math.round(about.size / 1024)} KB`;
  }).catch(() => { /* the link still works */ });

  if (navigator.usb) {
    $("installer").hidden = false;
    setUp();
  } else {
    $("unsupported").hidden = false;
    if (!isSecureContext) {
      $("why-not").textContent = "Browsers only allow installing from a secure page.";
      const a = $("secure");
      a.href = location.href.replace(/^http:/, "https:").replace(/#.*$/, "") + "#install";
      a.hidden = false;
    }
  }
})();
