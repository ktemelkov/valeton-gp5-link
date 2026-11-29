'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const vm = require('node:vm');

const html = fs.readFileSync(path.join(__dirname, '..', 'tools', 'map-transfer.html'), 'utf8');
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];

function setup() {
  const elements = {};
  for (const id of ['connect', 'disconnect', 'export', 'import', 'file', 'status', 'diagnostics']) {
    elements[id] = {files: [], textContent: '', disabled: false};
  }
  const state = {
    map: Uint8Array.from({length: 128}, (_, i) => 0x80 | (i % 100)),
    requests: [],
    downloaded: null,
    confirm: true,
    corruptReadback: false,
    diagnostics: 'phase=ccc\nlinked=1 ready=0\n',
    diagnosticError: null
  };
  let onNotification;
  const characteristic = {
    addEventListener: (_, callback) => { onNotification = callback; },
    startNotifications: async () => {},
    writeValueWithResponse: async data => {
      state.requests.push(Uint8Array.from(data));
      const command = data[1];
      if (command === 4) state.map = Uint8Array.from(data.slice(3));
      const reply = new Uint8Array(command === 1 ? 132 : 4);
      reply.set([1, command, data[2], 0]);
      if (command === 1) {
        reply.set(state.map, 4);
        if (state.corruptReadback) reply[4] ^= 1;
      }
      onNotification({target: {value: new DataView(reply.buffer)}});
    }
  };
  const device = {
    addEventListener() {},
    gatt: {
      connected: false,
      async connect() {
        this.connected = true;
        return {getPrimaryService: async () => ({
          getCharacteristic: async uuid => {
            if (uuid === '9c7b1002-6e4d-4f42-9a31-2d5e8b0c7f60') {
              if (state.diagnosticError) throw new Error(state.diagnosticError);
              return {readValue: async () => {
                const bytes = new TextEncoder().encode(state.diagnostics);
                return new DataView(bytes.buffer);
              }};
            }
            return characteristic;
          }
        })};
      },
      disconnect() { this.connected = false; }
    }
  };
  const context = {
    document: {
      getElementById: id => elements[id],
      createElement: () => ({click() {}})
    },
    navigator: {bluetooth: {requestDevice: async () => device}},
    window: {isSecureContext: true, confirm: () => state.confirm},
    Blob,
    URL: {
      createObjectURL(blob) { state.downloaded = blob; return 'blob:map'; },
      revokeObjectURL() {}
    },
    setTimeout,
    clearTimeout,
    Uint8Array,
    TextDecoder,
    Error
  };
  vm.runInNewContext(script, context);
  return {elements, state};
}

test('exports the original 128-byte map', async () => {
  const {elements, state} = setup();
  await elements.connect.onclick();
  await elements.export.onclick();
  assert.deepEqual(Array.from(state.requests[0]), [1, 1, 1]);
  assert.deepEqual(Array.from(new Uint8Array(await state.downloaded.arrayBuffer())),
                   Array.from(state.map));
  assert.match(elements.status.textContent, /Read 128 bytes/);
});

test('reads pedal diagnostics without writing the map and reports missing support', async () => {
  const {elements, state} = setup();
  await elements.connect.onclick();
  await elements.diagnostics.onclick();
  assert.equal(elements.status.textContent, state.diagnostics);
  assert.equal(state.requests.length, 0);
  state.diagnosticError = 'Diagnostic characteristic not found';
  await elements.diagnostics.onclick();
  assert.match(elements.status.textContent, /Error: Diagnostic characteristic not found/);
  assert.equal(elements.export.disabled, false);
});

test('validates input, writes only after confirmation, and verifies readback', async () => {
  const {elements, state} = setup();
  await elements.connect.onclick();
  elements.file.files = [{arrayBuffer: async () => new Uint8Array([0]).buffer}];
  await elements.import.onclick();
  assert.match(elements.status.textContent, /exactly 128 bytes/);
  assert.equal(state.requests.length, 0);

  const map = Uint8Array.from({length: 128}, (_, i) => i % 16);
  elements.file.files = [{arrayBuffer: async () => map.buffer}];
  state.confirm = false;
  await elements.import.onclick();
  assert.equal(state.requests.length, 0);
  state.confirm = true;
  await elements.import.onclick();
  assert.deepEqual(Array.from(state.requests[0].slice(0, 3)), [1, 4, 1]);
  assert.deepEqual(Array.from(state.requests[0].slice(3)), Array.from(map));
  assert.deepEqual(Array.from(state.requests[1]), [1, 1, 2]);
  assert.match(elements.status.textContent, /written and verified/);

  state.corruptReadback = true;
  await elements.import.onclick();
  assert.match(elements.status.textContent, /Read-back mismatch/);
});

test('rejects invalid preset entries without writing', async () => {
  const {elements, state} = setup();
  await elements.connect.onclick();
  const map = new Uint8Array(128);
  map[0] = 0xff;
  elements.file.files = [{arrayBuffer: async () => map.buffer}];
  await elements.import.onclick();
  assert.match(elements.status.textContent, /invalid preset number/);
  assert.equal(state.requests.length, 0);
});
