/*
 * Runs the website's installer in Chrome against a pretend Flipper that behaves like the chip's
 * real bootloader, strictly: storage must be erased before it's written, commands only work in
 * the right state, and touching the Bluetooth chip's area is an error.
 *
 *   npm install playwright-core        (anywhere; needs Chrome)
 *   python3 -m http.server 8750 --bind 127.0.0.1 --directory site &
 *   NODE_PATH=.../node_modules node tools/test/installer.js http://127.0.0.1:8750/ [screenshot folder]
 */
const { chromium } = require("playwright-core");
const fs = require("fs"), path = require("path");
const [url, out] = process.argv.slice(2);
const SIZE = 880640;

function pretendFlipper(options) { /* runs in the page */
  const LIMIT = 880640, flash = new Uint8Array(1 << 20).fill(0xff);
  const bad = (m) => { window.violations.push(m); };
  window.violations = [];
  window.flash = flash;
  const v = new DataView(flash.buffer);
  let seed = 7;
  for (let i = 0; i < 600000; i++) flash[i] = (seed = (seed * 1103515245 + 12345) & 0x7fffffff) >> 16;
  v.setUint32(0, 0x20030000, true);
  v.setUint32(4, 0x08004001, true);
  let state = options.startState ?? 2, address = 0, pending = null, left = false, writes = 0, code = 0;
  const fail = (why) => { if (!options.breakAt) bad(why); state = 10; code = 3; };
  const text = (s) => { const b = new Uint8Array(2 + s.length * 2); b[0] = b.length; b[1] = 3; [...s].forEach((c, i) => { b[2 + i * 2] = c.charCodeAt(0); }); return b; };
  const head = [9, 2, 45, 0, 1, 1, 0, 0xc0, 50];
  const alt = (n, s) => [9, 4, 0, n, 0, 0xfe, 1, 2, s];
  const config = new Uint8Array([...head, ...alt(0, 4), ...alt(1, 5), ...alt(2, 6), 9, 0x21, 11, 255, 0, 0, 4, 0x1a, 1]);
  const names = { 4: options.name ?? "@Internal Flash   /0x08000000/256*04Kg", 5: "@Option Bytes", 6: "@OTP" };
  const ok = (bytes, n) => ({ status: "ok", data: new DataView(Uint8Array.from(bytes.slice(0, n)).buffer) });
  const alive = () => { if (left) throw new DOMException("gone", "NetworkError"); };
  const device = {
    vendorId: 0x0483, productId: 0xdf11, configuration: {},
    async open() { if (options.denied) throw new DOMException("Access denied.", "SecurityError"); },
    async close() {}, async claimInterface() {}, async selectAlternateInterface() {},
    async controlTransferIn(s, n) {
      alive();
      if (s.requestType === "standard") return s.value >> 8 === 2 ? ok(config, n) : ok(text(names[s.value & 255]), n);
      if (s.request === 3) {
        if (state === 3) { /* the command starts now */
          state = 4;
          const run = pending; pending = null;
          device.finish = run;
          return ok([code, 1, 0, 0, 4, 0], n);
        }
        if (state === 4) { state = 5; device.finish(); }
        if (state === 7) { left = true; window.started = true; return ok([0, 0, 0, 0, 7, 0], n); }
        return ok([code, 0, 0, 0, state, 0], n);
      }
      if (s.request === 2) {
        if (state !== 2 && state !== 9) bad("upload in state " + state);
        state = 9;
        const at = address + (s.value - 2) * 1024;
        if (at + n > LIMIT) bad("read past the limit");
        if (window.corrupt && at === window.corrupt) { const b = flash.slice(at, at + n); b[5] ^= 1; return ok(b, n); }
        return ok(flash.slice(at, at + n), n);
      }
      bad("unknown request " + s.request);
    },
    async controlTransferOut(s, data) {
      alive();
      if (s.request === 4) { if (state !== 10) bad("clear without an error"); state = 2; code = 0; }
      else if (s.request === 6) { if (state === 10) bad("abort in the error state"); state = 2; }
      else if (s.request === 1) {
        if (state !== 2 && state !== 5) bad("download in state " + state);
        const bytes = data ? new Uint8Array(data.slice ? data.slice() : data) : new Uint8Array();
        if (!bytes.length) { state = 7; return { status: "ok", bytesWritten: 0 }; }
        if (++writes === options.breakAt) { left = true; throw new DOMException("gone", "NetworkError"); }
        state = 3;
        pending = () => {
          if (s.value === 0) {
            const a = (bytes[1] | bytes[2] << 8 | bytes[3] << 16 | bytes[4] << 24) - 0x08000000;
            if (a < 0 || a >= LIMIT) return fail("address outside the limit");
            if (bytes[0] === 0x21) address = a;
            else if (bytes[0] === 0x41) { if (a % 4096) bad("unaligned erase"); flash.fill(0xff, a, a + 4096); }
            else fail("unknown command");
          } else {
            const at = address + (s.value - 2) * 1024;
            if (bytes.length > 1024 || at + bytes.length > LIMIT) return fail("bad write");
            bytes.forEach((b, i) => { if (flash[at + i] !== 0xff) fail("write without erasing"); flash[at + i] &= b; });
          }
        };
        return { status: "ok", bytesWritten: bytes.length };
      }
      return { status: "ok" };
    },
  };
  window.device = device;
  const usb = new EventTarget();
  usb.requestDevice = async () => { if (options.none) throw new DOMException("none", "NotFoundError"); return device; };
  Object.defineProperty(navigator, "usb", { value: options.unsupported ? undefined : usb });

  /* ...and as a serial port, while it's running */
  const serial = new EventTarget();
  serial.requestPort = async () => {
    let send;
    const answer = (s) => send.enqueue(new TextEncoder().encode(s));
    return {
      async open() {
        this.readable = new ReadableStream({ start(c) { send = c; } });
        this.writable = new WritableStream({ write(b) {
          const s = new TextDecoder().decode(b);
          window.serialSaid = (window.serialSaid || "") + s;
          if (s === "info\r") answer(options.runs === "bok" ? "version x\r\nhen level 2, Pullet\r\n" + (options.locked ? "locked\r\n" : "") + "OK\r\n" : "info\r\nUsage\r\n>: ");
          else send.close();
        } });
        if (options.runs !== "bok") answer("Welcome to Flipper Zero\r\n>: ");
      },
      async close() {},
    };
  };
  Object.defineProperty(navigator, "serial", { value: serial });
}

let checks = 0, failed = 0;
const check = (ok, what) => { checks++; if (!ok) { failed++; console.log("FAILED", what); } };

(async () => {
  const browser = await chromium.launch({ channel: "chrome", headless: true });
  const firmware = fs.readFileSync(path.join(__dirname, "../../site/firmware/bokos.bin"));
  const open = async (options, view) => {
    const c = await browser.newContext({ viewport: { width: 1280, height: 900 }, acceptDownloads: true, ...view });
    const p = await c.newPage();
    p.on("pageerror", (e) => check(false, "page error: " + e.message));
    await p.addInitScript(pretendFlipper, options);
    await p.goto(url + "#install");
    p.shot = async (name) => { if (out) await p.locator("#install").screenshot({ path: path.join(out, name + ".png") }); };
    p.says = async (re, what) => {
      try { await p.waitForFunction(([s]) => new RegExp(s).test(document.getElementById("doing").textContent), [re.source], { timeout: 60000 }); check(true); }
      catch (e) { check(false, `${what}: page says "${await p.textContent("#doing")}"`); }
    };
    p.clean = async (what) => { const v = await p.evaluate(() => window.violations); check(!v.length, what + ": " + v.slice(0, 3)); };
    return p;
  };
  const same = (p, bytes) => p.evaluate((b) => { const a = Uint8Array.from(atob(b), (c) => c.charCodeAt(0)); return a.every((x, i) => x === window.flash[i]); }, Buffer.from(bytes).toString("base64"));

  /* The whole way: back up, install, and then put the backup back. */
  let p = await open({ startState: 9 });
  await p.waitForFunction(() => document.getElementById("version").textContent);
  check(await p.isDisabled("#flash") && await p.isDisabled("#save"), "nothing to press before connecting");
  await p.shot("1-start");
  await p.click("#connect");
  await p.says(/^Connected/, "connect");
  check(await p.isDisabled("#flash"), "no install before a backup");
  const [dl] = await Promise.all([p.waitForEvent("download"), p.click("#save")]);
  await p.says(/^Saved as flipper-backup/, "backup");
  const folder = fs.mkdtempSync(path.join(require("os").tmpdir(), "bok-")), file = path.join(folder, "backup.bin");
  await dl.saveAs(file);
  const backup = fs.readFileSync(file);
  check(backup.length === SIZE && await same(p, backup), "the backup is exact");
  await p.shot("2-backed-up");
  await p.click("#flash");
  await p.waitForFunction(() => document.getElementById("doing").textContent.startsWith("Writing"));
  await p.shot("3-writing");
  await p.says(/^Bok OS is installed/, "install");
  await p.shot("4-done");
  check(await same(p, firmware), "the firmware is exact");
  check(await p.evaluate((n) => window.started && window.flash[n + 4096] !== 0xff, firmware.length), "started, and the rest left alone");
  await p.clean("install");
  await p.context().close();

  p = await open({});
  await p.click("#connect");
  await p.says(/^Connected/, "connect");
  await p.click("summary:has-text('Put a backup back')");
  const wrong = path.join(folder, "wrong.bin");
  fs.writeFileSync(wrong, backup.subarray(0, 5000));
  await p.setInputFiles("#file", wrong);
  await p.click("#restore");
  await p.says(/isn't a complete backup/, "a wrong file is refused");
  await p.evaluate(() => window.flash.fill(0x55, 0, 880640));
  await p.setInputFiles("#file", file);
  await p.shot("5-restore");
  await p.click("#restore");
  await p.says(/^Your backup is back/, "restore");
  check(await same(p, backup), "the restored firmware is exact");
  await p.clean("restore");
  await p.context().close();

  /* Things that go wrong */
  const connectOnly = async (options, re, what) => { const q = await open(options); await q.click("#connect"); await q.says(re, what); await q.clean(what); await q.context().close(); };
  await connectOnly({ name: "@Internal Flash  /0x08000000/04*016Kg,01*064Kg" }, /different device/, "another chip");
  await connectOnly({ denied: true }, /wouldn't let|Couldn't open/, "no permission");
  await connectOnly({ none: true }, /No Flipper chosen/, "nothing chosen");

  p = await open({ breakAt: 60 });
  await p.click("#connect");
  await p.says(/^Connected/, "connect");
  await p.check("#skip");
  await p.click("#flash");
  await p.says(/connection was lost.*fixable/, "unplugged half way");
  check(await p.evaluate(() => window.flash.slice(0, 4096).every((b) => b === 0xff)), "half an install can't look startable");
  check(await p.isEnabled("#connect"), "can connect again");
  await p.shot("6-unplugged");
  await p.context().close();

  p = await open({});
  await p.click("#connect");
  await p.says(/^Connected/, "connect");
  await p.check("#skip");
  await p.evaluate(() => { window.corrupt = 8192; });
  await p.click("#flash");
  await p.says(/found a difference/, "a bad write is noticed");
  await p.context().close();

  p = await open({});
  await p.route("**/bokos.bin", (r) => r.fulfill({ body: Buffer.from(firmware).fill(0, 5000, 5001) }));
  await p.click("#connect");
  await p.says(/^Connected/, "connect");
  await p.check("#skip");
  await p.click("#flash");
  await p.says(/arrived damaged/, "a damaged download is refused");
  check(await p.evaluate(() => window.flash[0] === 0 && window.flash[2] === 3), "and nothing was written");
  await p.context().close();

  /* Restarting a running one */
  for (const [options, command, re] of [[{ runs: "stock" }, "power reboot2dfu\r", /restarting in update mode/], [{ runs: "bok" }, "update\r", /restarting in update mode/], [{ runs: "bok", locked: true }, "", /is locked/]]) {
    p = await open(options);
    await p.click("#restart");
    await p.says(re, "restart " + JSON.stringify(options));
    check(await p.evaluate(() => window.serialSaid) === "info\r" + command, "the right command");
    await p.context().close();
  }

  p = await open({ unsupported: true }, { viewport: { width: 390, height: 844 } });
  check(await p.isVisible("#unsupported") && !await p.isVisible("#installer"), "other browsers get an explanation");
  await p.shot("7-unsupported-phone");
  await p.context().close();
  p = await open({}, { viewport: { width: 390, height: 844 }, deviceScaleFactor: 2 });
  check(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth), "fits a narrow window");
  await p.shot("8-narrow");
  await browser.close();
  console.log(`${checks} installer checks, ${failed} failed`);
  process.exit(failed ? 1 : 0);
})().catch((e) => { console.error(e); process.exit(1); });
