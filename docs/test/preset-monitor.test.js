'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const { parsePresetMessage, parsePedalDiagnostic, PresetMonitor, CURRENT_PRESET_QUERY } = require('../preset-monitor.js');

const queryResponse = [0x80, 0x80, 0xf0, 0x02, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, 0x01, 0x02, 0x04, 0x03, 0x00, 0x00, 0x00, 0x00, 0xf7];
const changeResponse = [0x80, 0x80, 0xf0, 0x04, 0x0f, 0x00, 0x01, 0x00, 0x00, 0x00, 0x06, 0x01, 0x02, 0x04, 0x03, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf7];
const commandEcho = [0x80, 0x80, 0x80, 0x80, 0xf0, 0x07, 0x0a, 0x00, 0x01, 0x00, 0x00, 0x00, 0x06, 0x01, 0x01, 0x04, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf7];
const diagnostic = (linked, ready, mtu) => new TextEncoder().encode(
  `phase=ready\nlinked=${linked} ready=${ready} boot_to_ready_ms=20\nsecurity=0 key_size=0 mtu=${mtu}\nfailure_phase=offline range=0x0000-0x0000\n`
);
const flush = async () => { for (let i = 0; i < 8; i++) await Promise.resolve(); };

test('accepts captured responses and distinguishes command echoes', () => {
  assert.deepEqual(parsePresetMessage(queryResponse), { index: 0 });
  assert.deepEqual(parsePresetMessage(changeResponse), { index: 4 });
  assert.deepEqual(parsePresetMessage(changeResponse.slice(2)), { index: 4 });
  assert.deepEqual(parsePresetMessage(commandEcho), { echo: true });
  const corrupt = [...changeResponse]; corrupt[4] ^= 1;
  assert.equal(parsePresetMessage(corrupt), null);
  assert.equal(parsePresetMessage(changeResponse.slice(0, -1)), null);
  corrupt[4] ^= 1; corrupt[16] = 0x10;
  assert.equal(parsePresetMessage(corrupt), null);
  assert.equal(parsePresetMessage([...commandEcho.slice(0, -1), 0]), null);
});

test('requires complete and consistent pedal diagnostics', () => {
  assert.deepEqual(parsePedalDiagnostic(diagnostic(1, 1, 256)), { linked: true, ready: true, mtu: 256 });
  assert.deepEqual(parsePedalDiagnostic(diagnostic(0, 0, 0)), { linked: false, ready: false, mtu: 0 });
  assert.throws(() => parsePedalDiagnostic(diagnostic(0, 1, 0)));
  assert.throws(() => parsePedalDiagnostic(diagnostic(1, 1, 600)));
  assert.throws(() => parsePedalDiagnostic(diagnostic(1, 1, 256).slice(0, -1)));
});

test('monitors confirmed changes, queries echoes and clears state offline', async (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  let report = diagnostic(1, 1, 256);
  const presets = [], statuses = [], writes = [];
  let unavailable = 0;
  const monitor = new PresetMonitor({
    readDiagnostic: async () => report,
    sendQuery: async bytes => { writes.push(bytes); },
    canOperate: () => true,
    onPreset: (index, changed) => presets.push({ index, changed }),
    onStatus: text => statuses.push(text),
    onUnavailable: () => unavailable++
  });
  monitor.start();
  await flush();
  t.mock.timers.tick(1);
  await flush();
  assert.deepEqual(writes, [CURRENT_PRESET_QUERY]);
  monitor.receive(queryResponse);
  monitor.receive(queryResponse);
  monitor.receive(changeResponse);
  assert.deepEqual(presets, [{ index: 0, changed: false }, { index: 0, changed: false }, { index: 4, changed: true }]);
  monitor.receive(commandEcho);
  t.mock.timers.tick(249);
  await flush();
  assert.equal(writes.length, 1);
  t.mock.timers.tick(1);
  await flush();
  assert.equal(writes.length, 2);
  monitor.receive(queryResponse);
  assert.deepEqual(presets.at(-1), { index: 0, changed: true });
  report = diagnostic(0, 0, 0);
  t.mock.timers.tick(1750);
  await flush();
  assert.ok(unavailable > 0);
  monitor.receive(changeResponse);
  assert.equal(presets.length, 4);
  assert.equal(statuses.at(-1), 'GP-5 not ready.');
  monitor.stop();
});

test('retries unanswered queries and ignores a stopped session', async (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  let writes = 0;
  const statuses = [];
  const monitor = new PresetMonitor({
    readDiagnostic: async () => diagnostic(1, 1, 256),
    sendQuery: async () => { writes++; },
    canOperate: () => true,
    onPreset: () => assert.fail('Unexpected preset'),
    onStatus: text => statuses.push(text),
    onUnavailable: () => {}
  });
  monitor.start();
  await flush();
  t.mock.timers.tick(1);
  await flush();
  for (let i = 0; i < 3; i++) { t.mock.timers.tick(500); await flush(); }
  assert.equal(writes, 3);
  assert.match(statuses.at(-1), /did not respond/);
  monitor.stop();
  monitor.receive(changeResponse);
  t.mock.timers.tick(3000);
  await flush();
  assert.equal(writes, 3);
});

test('waits for in-flight diagnostic reads before other operations', async (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  let release;
  const first = new Promise(resolve => { release = resolve; });
  let reads = 0, idle = false;
  const monitor = new PresetMonitor({
    readDiagnostic: () => ++reads === 1 ? first : Promise.resolve(diagnostic(1, 1, 256)),
    sendQuery: async () => {},
    canOperate: () => true,
    onPreset: () => {},
    onStatus: () => {},
    onUnavailable: () => {}
  });
  monitor.start();
  monitor.whenIdle().then(() => { idle = true; });
  await flush();
  assert.equal(idle, false);
  release(diagnostic(1, 1, 256));
  await flush();
  assert.equal(reads, 2);
  assert.equal(idle, true);
  monitor.stop();
});
