// make WASM=1 TRAINING=1 && make WASM=1 LOCAL_MATCH=1
// node --test tests/wasm_movement.cjs
// Run the embedded engine, SDL joystick backend and real Gamepad API bridge.
// Only the browser and the physical pad are simulated. No game data required.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { runInNewContext } = require('node:vm');
const { webcrypto } = require('node:crypto');

for (const page of ['training', 'match']) {
  for (const kind of ['standard RT', 'raw axis 5', 'raw button 7']) {
    test(page + ' ' + kind, { timeout: 15000 }, async () => {
      const standard = kind === 'standard RT';
      const axisRT = kind === 'raw axis 5';
      const html = readFileSync('dist/' + page + '/index.html', 'utf8');
      const script = html.split('<script id=mainScript>')[1].split('</script>')[0];
      const pad = {
        id: 'Movement fixture', index: 0, connected: true, timestamp: 1,
        mapping: standard ? 'standard' : '',
        axes: standard ? [0, 0, 0, 0] : axisRT ? [0, 0, 0, 0, -1, -1] : [0, 0, 0, 0, 0, 3.29],
        buttons: Array.from({ length: axisRT ? 6 : 17 }, () => ({ value: 0, pressed: false })),
      };
      // Also cover two identically named controllers, with P1 idle and
      // the active pad on P2 after a hole in the browser's device list.
      const pads = standard ? [structuredClone(pad), null, pad] : [pad];
      pad.index = pads.length - 1;
      const log = [];
      let samples = 0, commands = 0, defenseSamples = 0;
      const { promise, resolve, reject } = Promise.withResolvers();
      const Module = {
        get arguments() { return ['--realistic-selftest']; }, set arguments(_) {},
        preRun: [],
        testStick(x, y, rt) {
          samples++;
          pad.axes[0] = x / 32767;
          pad.axes[1] = y / 32767;
          if (axisRT) pad.axes[5] = rt / 50 - 1;
          else pad.buttons[7] = { value: rt / 100, pressed: rt >= 50 };
          pad.timestamp++;
        },
        testDefense(button, lt, rx, ry) {
          defenseSamples++;
          for (let i = 0; i < 6; i++)
            pad.buttons[i] = { value: +(button === i), pressed: button === i };
          pad.axes[2] = rx / 32767;
          pad.axes[3] = ry / 32767;
          if (axisRT) pad.axes[4] = lt ? 1 : -1;
          else pad.buttons[6] = { value: lt, pressed: !!lt };
          pad.timestamp++;
        },
        print(line) {
          log.push(line);
          if (/^REALISTIC (PASS|FAIL) \(\d+ failures\)$/.test(line)) resolve(line);
        },
        printErr(line) { log.push(line); },
        onAbort: reject,
      };
      Module.testDisconnect = () => { pad.connected = false; };
      Module.testButtons = (shoulders, pass) => {
        commands++;
        for (const [button, value] of [[0, pass], [4, shoulders & 1], [5, (shoulders >> 1) & 1]]) {
          pad.buttons[button] = { value, pressed: !!value };
        }
        pad.timestamp++;
      };
      // Skip the local folder picker when running the synthetic 11v11 test.
      Module.preRun.push = function(fn) {
        if (!String(fn).includes('match-assets')) Array.prototype.push.call(this, fn);
      };
      const env = {
        Module, navigator: { getGamepads: () => pads },
        document: { getElementById: () => ({}), addEventListener() {} },
        location: { href: 'http://localhost/', protocol: 'http:' },
        addEventListener() {}, removeEventListener() {},
        console, performance, URL, Blob, fetch, atob, crypto: webcrypto, setTimeout, clearTimeout, TextEncoder, TextDecoder,
      };
      env.window = env;
      runInNewContext(script, env, { filename: page + '.js', displayErrors: false });
      const result = await promise;
      assert.ok(samples > 0, 'engine must poll the simulated device');
      assert.ok(commands >= 8, 'engine must poll shoulders and combination');
      assert.ok(defenseSamples > 0, 'defensive controls must reach the simulated device');
      assert.equal(result, 'REALISTIC PASS (0 failures)', log.join('\n'));
    });
  }
}
