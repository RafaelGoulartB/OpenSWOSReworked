// make WASM=1 LOCAL_MATCH=1 && node --test tests/wasm_local_match.cjs
// Run the actual importer and C asset detection. The launcher test exits
// after detection, before SDL tries to render the synthetic files.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { webcrypto } = require('node:crypto');
const { readFileSync } = require('node:fs');
const { runInNewContext } = require('node:vm');
const { setTimeout: delay } = require('node:timers/promises');

const html = readFileSync('dist/match/index.html', 'utf8');
const script = html.split('<script id=mainScript>')[1].split('</script>')[0];

function file(name, data = 'test') {
  return {
    webkitRelativePath: 'assets/' + name, size: data.length,
    arrayBuffer: async () => new TextEncoder().encode(data).buffer,
  };
}

async function load(files, network) {
  const nodes = {}, log = [];
  class Element {
    querySelector(key) { return nodes[key] ??= new Element(); }
    addEventListener(type, fn) { this[type] = fn; }
    setAttribute() {}
    focus() {}
    showModal() {}
    close() {}
    remove() {}
  }
  const document = {
    currentScript: { src: '' }, body: { appendChild() {} },
    createElement: () => new Element(), getElementById: () => ({ textContent: script, innerHTML: script }),
  };
  const print = line => log.push(line);
  const box = {
    document, navigator: { userAgent: 'test' },
    location: { href: network ? 'http://localhost/index.html' : 'file:///index.html',
      protocol: network ? 'http:' : 'file:', search: '?env=SWOS_LAUNCHER_SETTINGS_TEST=1' },
    console, performance, URL, URLSearchParams, WebAssembly, Blob, TextEncoder, TextDecoder,
    Response, Request, fetch, atob, btoa, crypto: webcrypto, setTimeout, clearTimeout, setInterval, clearInterval,
    Module: { canvas: new Element(), print, printErr: print },
  };
  box.window = box.self = box;
  runInNewContext(script, box, { filename: 'local-match.js' });
  for (let n = 0; !nodes.input && n < 200; n++) await delay(25);
  assert.ok(nodes.input, 'folder picker opened');
  if (network) {
    assert.match(nodes['#matchDownload'].innerHTML, /bloqueou o controle/);
    assert.match(nodes['#matchDownload'].innerHTML, /download="OpenSWOS-Realistic-V2.html"/);
  }
  nodes.input.files = [file('save/ignored.CAR')];
  await nodes.input.change();
  assert.match(nodes['[role=status]'].textContent, /Pasta incompleta/);
  nodes.input.files = files;
  await nodes.input.change();
  assert.ok(log.some(line => line.includes('[gameplay] REALISTIC')), log.join('\n'));
  assert.ok(log.some(line => line.includes('[launcher-settings-test] PASS')));
  return { log: log.join('\n'), fs: box.Module.FS };
}

for (const kind of ['PC', 'SWOS 2020', 'PC with incomplete Amiga audio', 'Amiga']) {
  test(kind, async () => {
    const amiga = kind === 'Amiga';
    const graphics = amiga ? 'grafs/' : 'grafs_aga/';
    const files = ['menus', 'menus2', 'menubg', 'cjcgrafs', 'cjcbench', 'cjcbits',
      'cjcteam1', 'cjcteam2', 'cjcteam3', 'cjcteamg', 'soccer_s'].map(n => file(graphics + n + '.raw'));
    for (let i = 1; i <= 6; i++) files.push(file(graphics + 'swcpich' + i + '.map'));
    files.push(file('data/TEAM.000'), file('data/team.008'), file('data/POOLPLYR.DAT'), file('SWOS.ini'));
    if (kind === 'SWOS 2020') files.push(file('ASSETS.ini', '[sources]\npc_swos2020 = example\n'));
    if (!amiga) files.push(file('sound_dos/FX/KICKX.RAW'), file('grafs_dos/fill.256'), file('grafs_2020/PITCH1.DAT'));
    if (amiga || kind.includes('incomplete')) {
      for (const n of ['SFX.SNG', 'SFX.IN1', 'MENU.SNG', 'MENU.INS']) files.push(file('sound/' + n));
    }
    if (amiga) files.push(file('sound/sfx.in2'), file('grafs/loader1.raw'));
    const { fs, log } = await load(files, kind === 'SWOS 2020');
    const menu = fs.readFile('/data_json/menus/openswos/settingsMenu.json', { encoding: 'utf8' });
    assert.match(menu, /settingsMenu_realistic_OnSelect/);
    assert.equal(log.includes('no Amiga music or effects'), !amiga);
    assert.equal(log.includes('no Amiga loading screens'), !amiga);
    assert.equal(log.includes('PC data was made from SWOS 2020'), kind === 'SWOS 2020');
    assert.equal(fs.analyzePath('/SWOS.ini').exists, false);
    if (!amiga) {
      for (const p of ['/sound_dos/fx/kickx.raw', '/grafs_dos/FILL.256', '/grafs_2020/pitch1.dat'])
        assert.ok(fs.analyzePath(p).exists, p);
    }
  });
}
